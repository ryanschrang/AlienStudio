// PARITY-43: the real Windows video support (Media Foundation), on a small H.264 file the test makes
// itself: frames come back the right way up and at the right times, and export puts the mix on the
// video as AAC without touching the pictures. Windows only.
#include "VideoMedia.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace alien::video;
namespace fs = std::filesystem;

namespace {
void require(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; std::exit(1); }
}

template <class T> void release(T*& p) { if (p != nullptr) p->Release(); p = nullptr; }

// Not a multiple of 16 high, as 1080 is not: a decoder pads such a picture, and the padding must not show.
constexpr UINT32 width = 320, height = 180, fps = 25, frames = 50;

struct Colour { std::uint8_t b, g, r; };
constexpr Colour red{0, 0, 230}, green{0, 230, 0}, blue{230, 0, 0}, white{230, 230, 230};

// One second of red over green, then one second of blue over white. False when this Windows has no H.264 encoder.
bool writeVideo(const std::wstring& path) {
    IMFSinkWriter* writer = nullptr;
    IMFMediaType *out = nullptr, *in = nullptr;
    if (FAILED(MFCreateSinkWriterFromURL(path.c_str(), nullptr, nullptr, &writer))) return false;
    const auto describe = [](IMFMediaType*& type, const GUID& subtype) {
        require(SUCCEEDED(MFCreateMediaType(&type)), "a media type");
        type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        type->SetGUID(MF_MT_SUBTYPE, subtype);
        type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(type, MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(type, MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    };
    describe(out, MFVideoFormat_H264);
    out->SetUINT32(MF_MT_AVG_BITRATE, 2000000);
    describe(in, MFVideoFormat_RGB32);
    in->SetUINT32(MF_MT_DEFAULT_STRIDE, width * 4);   // the first row is the top one
    DWORD stream = 0;
    bool ok = SUCCEEDED(writer->AddStream(out, &stream)) && SUCCEEDED(writer->SetInputMediaType(stream, in, nullptr))
              && SUCCEEDED(writer->BeginWriting());
    const LONGLONG length = 10000000 / fps;
    for (UINT32 i = 0; ok && i < frames; ++i) {
        IMFMediaBuffer* buffer = nullptr;
        IMFSample* sample = nullptr;
        BYTE* data = nullptr;
        require(SUCCEEDED(MFCreateMemoryBuffer(width * height * 4, &buffer)) && SUCCEEDED(MFCreateSample(&sample))
                && SUCCEEDED(buffer->Lock(&data, nullptr, nullptr)), "a video sample");
        for (UINT32 y = 0; y < height; ++y) {
            const Colour c = i < fps ? (y < height / 2 ? red : green) : (y < height / 2 ? blue : white);
            for (UINT32 x = 0; x < width; ++x) {
                BYTE* pixel = data + (static_cast<std::size_t>(y) * width + x) * 4;
                pixel[0] = c.b; pixel[1] = c.g; pixel[2] = c.r; pixel[3] = 255;
            }
        }
        buffer->Unlock();
        buffer->SetCurrentLength(width * height * 4);
        sample->AddBuffer(buffer);
        sample->SetSampleTime(static_cast<LONGLONG>(i) * length);
        sample->SetSampleDuration(length);
        ok = SUCCEEDED(writer->WriteSample(stream, sample));
        release(sample);
        release(buffer);
    }
    ok = ok && SUCCEEDED(writer->Finalize());
    release(in);
    release(out);
    release(writer);
    return ok;
}

// A stereo 16-bit sine wave.
void writeWav(const fs::path& path, std::uint32_t rate, double seconds) {
    const auto count = static_cast<std::uint32_t>(seconds * rate);
    std::ofstream file(path, std::ios::binary);
    const auto put = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) file.put(static_cast<char>((value >> (8 * i)) & 255));
    };
    file << "RIFF"; put(36 + count * 4, 4); file << "WAVEfmt "; put(16, 4); put(1, 2); put(2, 2);
    put(rate, 4); put(rate * 4, 4); put(4, 2); put(16, 2); file << "data"; put(count * 4, 4);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto value = static_cast<std::uint32_t>(static_cast<std::uint16_t>(
            static_cast<std::int16_t>(8000.0 * std::sin(6.283185307 * 440.0 * i / rate))));
        put(value, 2);
        put(value, 2);
    }
}

// The colour at the middle of row `y` is within what H.264 does to a flat colour.
bool shows(const Frame& frame, int y, Colour c) {
    const auto at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.width) + static_cast<std::size_t>(frame.width / 2)) * 4;
    const auto close = [](int a, int b) { return std::abs(a - b) < 60; };
    const bool ok = close(frame.bgra[at], c.b) && close(frame.bgra[at + 1], c.g) && close(frame.bgra[at + 2], c.r);
    if (!ok) std::cerr << "row " << y << " is b" << int(frame.bgra[at]) << " g" << int(frame.bgra[at + 1])
                       << " r" << int(frame.bgra[at + 2]) << '\n';
    return ok;
}

// Top, bottom, and the rows next to the edges and the middle.
bool picture(const std::shared_ptr<Frame>& frame, Colour top, Colour bottom) {
    if (!frame || frame->bgra.size() != static_cast<std::size_t>(frame->width) * static_cast<std::size_t>(frame->height) * 4) return false;
    const int h = frame->height;
    // The video is 320x180, or half that for the preview: more rows are the decoder's padding.
    if (frame->width * 9 != h * 16) { std::cerr << "frame is " << frame->width << 'x' << h << '\n'; return false; }
    return shows(*frame, 2, top) && shows(*frame, h / 2 - 4, top) && shows(*frame, h / 2 + 4, bottom) && shows(*frame, h - 3, bottom);
}

// The codec of one stream, or GUID_NULL when the file has none.
GUID codec(const std::wstring& path, DWORD stream) {
    IMFSourceReader* reader = nullptr;
    IMFMediaType* type = nullptr;
    GUID subtype = GUID_NULL;
    if (SUCCEEDED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader))
        && SUCCEEDED(reader->GetNativeMediaType(stream, 0, &type)))
        type->GetGUID(MF_MT_SUBTYPE, &subtype);
    release(type);
    release(reader);
    return subtype;
}
}

int main() {
    require(supported(), "Windows has video support");
    require(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) && SUCCEEDED(MFStartup(MF_VERSION)), "Media Foundation starts");
    // A folder name outside ASCII: project folders may have one.
    const auto folder = fs::temp_directory_path() / (L"alien-video-\u00e9\u00fc-" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(folder);
    const auto video = (folder / L"picture.mp4").wstring();
    if (!writeVideo(video)) {
        std::cout << "SKIP: this Windows has no H.264 encoder to make a test video with\n";
        return 77;
    }

    std::atomic<bool> cancel{false};
    {   // decoding
        const auto source = openFile(video);
        require(source != nullptr, "an H.264 MP4 opens");
        const auto info = source->info();
        require(info.width == static_cast<int>(width) && info.height == static_cast<int>(height), "the picture's size, without padding");
        require(std::abs(info.duration - 2.0) < 0.1 && std::abs(info.framesPerSecond - fps) < 0.1, "length and frame rate");
        const auto early = source->read(0.5, cancel);
        require(picture(early, red, green), "the first second is red over green, the right way up");
        require(early->time <= 0.5 && 0.5 < early->time + early->duration, "the frame covers the time asked for");
        require(picture(source->read(1.5, cancel), blue, white), "the second second is blue over white");
        require(picture(source->read(0.2, cancel), red, green), "seeking back");
        require(!source->read(5.0, cancel) && !source->read(-1.0, cancel), "no frame outside the video");

        const auto preview = openFile(video, 160);
        require(preview && preview->info().width == 160 && preview->info().height == 90, "a preview is scaled down");
        require(picture(preview->read(0.5, cancel), red, green), "and shows the same picture");
    }
    require(!openFile((folder / L"missing.mp4").wstring()), "a file that is not there does not open");
    std::ofstream(folder / L"text.mp4") << "not a video";
    require(!openFile((folder / L"text.mp4").wstring()), "a file that is not a video does not open");
    {   // export
        writeWav(folder / L"mix.wav", 48000, 2.0);
        const auto wav = (folder / L"mix.wav").wstring();
        const auto out = (folder / L"with-sound.mp4").wstring();
        std::string error{"old"};
        const bool muxed = mux(video, wav, out, cancel, error);
        if (!muxed) std::cerr << error << '\n';
        require(muxed && error.empty(), "the mix is put on the video");
        require(codec(out, MF_SOURCE_READER_FIRST_AUDIO_STREAM) == MFAudioFormat_AAC, "with AAC sound");
        require(codec(out, MF_SOURCE_READER_FIRST_VIDEO_STREAM) == MFVideoFormat_H264, "and the video's own format");
        const auto result = openFile(out);
        require(result && std::abs(result->info().duration - 2.0) < 0.15, "the result is as long as the video");
        require(picture(result->read(0.5, cancel), red, green) && picture(result->read(1.5, cancel), blue, white),
                "with the same pictures at the same times");

        writeWav(folder / L"odd.wav", 22050, 1.0);
        const auto refused = (folder / L"refused.mp4").wstring();
        require(!mux(video, (folder / L"odd.wav").wstring(), refused, cancel, error) && !error.empty(), "a rate AAC cannot take is refused");
        require(!fs::exists(refused), "and leaves no file");

        cancel.store(true);
        const auto stopped = (folder / L"stopped.mp4").wstring();
        require(!mux(video, wav, stopped, cancel, error) && !fs::exists(stopped), "a cancelled export leaves no file");
    }

    MFShutdown();
    CoUninitialize();
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    std::cout << "PASS: video decode and export\n";
    return 0;
}
