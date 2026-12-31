#include "VideoMedia.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <objbase.h>
 #include <mfapi.h>
 #include <mferror.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <propvarutil.h>
 #include <cstring>
 #ifdef _MSC_VER
  #pragma comment(lib, "mfplat.lib")
  #pragma comment(lib, "mfreadwrite.lib")
  #pragma comment(lib, "mfuuid.lib")
  #pragma comment(lib, "ole32.lib")
 #endif
#endif

namespace alien::video {

#ifndef _WIN32

bool supported() noexcept { return false; }
std::unique_ptr<FrameSource> openFile(const std::wstring&, int) { return nullptr; }
bool mux(const std::wstring&, const std::wstring&, const std::wstring&, const std::atomic<bool>&, std::string& error) {
    error = "Video export needs Windows.";
    return false;
}

#else

namespace {

template <class T> struct Com {
    T* p{};
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { reset(); }
    void reset() { if (p != nullptr) p->Release(); p = nullptr; }
    T* operator->() const { return p; }
    T** put() { reset(); return &p; }
    explicit operator bool() const { return p != nullptr; }
};

// COM and Media Foundation for the current thread, for as long as this lives.
struct Session {
    bool com{}, mf{};
    Session() {
        const auto hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        com = SUCCEEDED(hr);
        mf = (com || hr == RPC_E_CHANGED_MODE) && SUCCEEDED(MFStartup(MF_VERSION));
    }
    ~Session() {
        if (mf) MFShutdown();
        if (com) CoUninitialize();
    }
};

constexpr double ticks = 1.0e7;   // Media Foundation time is in 100 ns
constexpr DWORD videoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD audioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

double durationOf(IMFSourceReader* reader) {
    PROPVARIANT value;
    PropVariantInit(&value);
    double seconds = 0.0;
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &value))
        && value.vt == VT_UI8)
        seconds = static_cast<double>(value.uhVal.QuadPart) / ticks;
    PropVariantClear(&value);
    return seconds;
}

bool seek(IMFSourceReader* reader, double seconds) {
    PROPVARIANT position;
    PropVariantInit(&position);
    position.vt = VT_I8;
    position.hVal.QuadPart = static_cast<LONGLONG>(seconds * ticks);
    const bool ok = SUCCEEDED(reader->SetCurrentPosition(GUID_NULL, position));
    PropVariantClear(&position);
    return ok;
}

class MfSource final : public FrameSource {
public:
    MfSource(const std::wstring& path, int maxWidth) {
        if (!session.mf) return;
        Com<IMFAttributes> attributes;
        if (FAILED(MFCreateAttributes(attributes.put(), 1))) return;
        attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), attributes.p, reader.put()))) return;
        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader->SetStreamSelection(videoStream, TRUE);
        Com<IMFMediaType> wanted;
        if (FAILED(MFCreateMediaType(wanted.put()))) return;
        wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (FAILED(reader->SetCurrentMediaType(videoStream, nullptr, wanted.p))) return;
        if (!readFormat()) return;
        step = 1;
        while (maxWidth > 0 && static_cast<int>(shownWidth) / step > maxWidth) ++step;
        length = durationOf(reader.p);
        opened = true;
    }

    bool ok() const noexcept { return opened; }
    Info info() const override {
        return {static_cast<int>(shownWidth) / step, static_cast<int>(shownHeight) / step, length, rate};
    }

    std::shared_ptr<Frame> read(double seconds, const std::atomic<bool>& cancel) override {
        if (!opened || seconds < 0.0 || (length > 0.0 && seconds >= length)) return nullptr;
        // Seek back, or far ahead; otherwise just read on.
        if (seconds < position || seconds > position + 1.0) {
            if (!seek(reader.p, seconds)) return nullptr;
            position = seconds;
        }
        const double frameLength = rate > 0.0 ? 1.0 / rate : 1.0 / 25.0;
        while (!cancel.load()) {
            DWORD flags = 0;
            LONGLONG stamp = 0;
            Com<IMFSample> sample;
            if (FAILED(reader->ReadSample(videoStream, 0, nullptr, &flags, &stamp, sample.put()))) return nullptr;
            if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0 && !readFormat()) return nullptr;
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) { position = -1.0e9; return nullptr; }
            if (!sample) continue;
            const double time = static_cast<double>(stamp) / ticks;
            LONGLONG held = 0;
            const double duration = SUCCEEDED(sample->GetSampleDuration(&held)) && held > 0 ? static_cast<double>(held) / ticks : frameLength;
            position = time + duration;
            if (time + duration <= seconds) continue;   // still before the wanted time
            return copy(sample.p, (std::min)(time, seconds), time + duration - (std::min)(time, seconds));
        }
        return nullptr;
    }

private:
    bool readFormat() {
        Com<IMFMediaType> type;
        if (FAILED(reader->GetCurrentMediaType(videoStream, type.put()))) return false;
        if (FAILED(MFGetAttributeSize(type.p, MF_MT_FRAME_SIZE, &width, &height)) || width == 0 || height == 0
            || width > 8192 || height > 8192) return false;
        UINT32 numerator = 0, denominator = 0;
        if (SUCCEEDED(MFGetAttributeRatio(type.p, MF_MT_FRAME_RATE, &numerator, &denominator)) && denominator != 0)
            rate = static_cast<double>(numerator) / denominator;
        UINT32 stored = 0;
        stride = SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stored)) ? static_cast<LONG>(stored) : static_cast<LONG>(width * 4);
        readShownArea(type.p);
        return true;
    }

    // A decoder may pad the picture to whole blocks (180 rows become 192) and say so part way
    // through. Only the display aperture is the picture.
    void readShownArea(IMFMediaType* type) {
        MFVideoArea area{};
        if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area), nullptr))
            && area.OffsetX.value >= 0 && area.OffsetY.value >= 0 && area.Area.cx > 0 && area.Area.cy > 0
            && static_cast<UINT32>(area.OffsetX.value + area.Area.cx) <= width
            && static_cast<UINT32>(area.OffsetY.value + area.Area.cy) <= height) {
            left = static_cast<UINT32>(area.OffsetX.value);
            top = static_cast<UINT32>(area.OffsetY.value);
            shownWidth = static_cast<UINT32>(area.Area.cx);
            shownHeight = static_cast<UINT32>(area.Area.cy);
            return;
        }
        left = top = 0;
        // No aperture: a size that only grew by padding keeps the picture's earlier size.
        const bool padded = shownWidth > 0 && width >= shownWidth && width - shownWidth < 32
                            && height >= shownHeight && height - shownHeight < 32;
        if (!padded) { shownWidth = width; shownHeight = height; }
    }

    std::shared_ptr<Frame> copy(IMFSample* sample, double time, double duration) const {
        Com<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(buffer.put()))) return nullptr;
        BYTE* data = nullptr;
        DWORD size = 0;
        if (FAILED(buffer->Lock(&data, nullptr, &size))) return nullptr;
        std::shared_ptr<Frame> frame;
        const auto pitch = static_cast<std::size_t>(stride < 0 ? -stride : stride);
        if (pitch >= static_cast<std::size_t>(width) * 4 && static_cast<std::size_t>(size) >= pitch * height) {
            frame = std::make_shared<Frame>();
            frame->width = static_cast<int>(shownWidth) / step;
            frame->height = static_cast<int>(shownHeight) / step;
            frame->time = time;
            frame->duration = duration;
            frame->bgra.resize(static_cast<std::size_t>(frame->width) * static_cast<std::size_t>(frame->height) * 4);
            for (int y = 0; y < frame->height; ++y) {
                // A negative stride means the bottom row comes first.
                const auto row = static_cast<std::size_t>(top) + static_cast<std::size_t>(y * step);
                const BYTE* from = data + pitch * (stride < 0 ? height - 1 - row : row) + static_cast<std::size_t>(left) * 4;
                auto* to = frame->bgra.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(frame->width) * 4;
                for (int x = 0; x < frame->width; ++x, to += 4) {
                    std::memcpy(to, from + static_cast<std::size_t>(x * step) * 4, 3);
                    to[3] = 255;
                }
            }
        }
        buffer->Unlock();
        return frame;
    }

    Session session;   // first: outlives the reader
    Com<IMFSourceReader> reader;
    UINT32 width{}, height{};   // the decoder's buffer
    UINT32 left{}, top{}, shownWidth{}, shownHeight{};   // the picture inside it
    LONG stride{};
    int step{1};
    double rate{}, length{}, position{-1.0e9};
    bool opened{};
};

// Copies every sample of one stream from `reader` into `writer`.
struct Pipe {
    IMFSourceReader* reader{};
    DWORD from{}, to{};
    LONGLONG next{};   // the time of the next sample to write
    bool done{};

    bool step(IMFSinkWriter* writer) {
        DWORD flags = 0;
        LONGLONG stamp = 0;
        Com<IMFSample> sample;
        if (FAILED(reader->ReadSample(from, 0, nullptr, &flags, &stamp, sample.put()))) return false;
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) { done = true; return SUCCEEDED(writer->NotifyEndOfSegment(to)); }
        if (!sample) return true;
        next = stamp;
        return SUCCEEDED(writer->WriteSample(to, sample.p));
    }
};

bool muxInto(const std::wstring& video, const std::wstring& audioWav, const std::wstring& output,
             const std::atomic<bool>& cancel, std::string& error) {
    const auto fail = [&](const char* why) { error = why; return false; };
    Com<IMFSourceReader> pictures, sound;
    if (FAILED(MFCreateSourceReaderFromURL(video.c_str(), nullptr, pictures.put()))) return fail("Could not open the video.");
    if (FAILED(MFCreateSourceReaderFromURL(audioWav.c_str(), nullptr, sound.put()))) return fail("Could not open the rendered mix.");

    // The video's own compressed format goes straight through.
    pictures->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    pictures->SetStreamSelection(videoStream, TRUE);
    Com<IMFMediaType> compressed;
    if (FAILED(pictures->GetNativeMediaType(videoStream, 0, compressed.put()))) return fail("The file has no video.");

    Com<IMFMediaType> pcm;
    if (FAILED(MFCreateMediaType(pcm.put()))) return fail("Could not set up the audio.");
    pcm->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (FAILED(sound->SetCurrentMediaType(audioStream, nullptr, pcm.p))) return fail("Could not read the rendered mix.");
    Com<IMFMediaType> pcmFull;
    if (FAILED(sound->GetCurrentMediaType(audioStream, pcmFull.put()))) return fail("Could not read the rendered mix.");
    UINT32 channels = 0, sampleRate = 0;
    pcmFull->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
    pcmFull->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sampleRate);
    if ((channels != 1 && channels != 2) || (sampleRate != 44100 && sampleRate != 48000))
        return fail("The AAC encoder takes a mono or stereo mix at 44.1 or 48 kHz.");

    Com<IMFMediaType> aac;
    if (FAILED(MFCreateMediaType(aac.put()))) return fail("Could not set up the audio.");
    aac->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    aac->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
    aac->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    aac->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate);
    aac->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, channels);
    aac->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);   // 192 kbit/s

    Com<IMFAttributes> attributes;
    if (FAILED(MFCreateAttributes(attributes.put(), 1))) return fail("Could not set up the export.");
    attributes->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    Com<IMFSinkWriter> writer;
    if (FAILED(MFCreateSinkWriterFromURL(output.c_str(), nullptr, attributes.p, writer.put()))) return fail("Could not create the video file.");
    DWORD videoTo = 0, audioTo = 0;
    if (FAILED(writer->AddStream(compressed.p, &videoTo)) || FAILED(writer->SetInputMediaType(videoTo, compressed.p, nullptr)))
        return fail("This video's format cannot be copied into an MP4. Use H.264 or H.265 video.");
    if (FAILED(writer->AddStream(aac.p, &audioTo)) || FAILED(writer->SetInputMediaType(audioTo, pcmFull.p, nullptr)))
        return fail("Could not set up the AAC encoder.");
    if (FAILED(writer->BeginWriting())) return fail("Could not start writing the video.");

    Pipe v{pictures.p, videoStream, videoTo}, a{sound.p, audioStream, audioTo};
    while (!v.done || !a.done) {
        if (cancel.load()) return fail("Video export cancelled.");
        // Feed whichever stream is behind, so the file stays interleaved.
        auto& pipe = v.done || (!a.done && a.next <= v.next) ? a : v;
        if (!pipe.step(writer.p)) return fail("Writing the video failed.");
    }
    if (FAILED(writer->Finalize())) return fail("Could not finish the video file.");
    return true;
}

} // namespace

bool supported() noexcept { return true; }

std::unique_ptr<FrameSource> openFile(const std::wstring& path, int maxWidth) {
    auto source = std::make_unique<MfSource>(path, maxWidth);
    if (!source->ok()) return nullptr;
    return source;
}

bool mux(const std::wstring& video, const std::wstring& audioWav, const std::wstring& output,
         const std::atomic<bool>& cancel, std::string& error) {
    const Session session;
    if (!session.mf) { error = "Windows media support is not available."; return false; }
    const bool ok = muxInto(video, audioWav, output, cancel, error);
    if (!ok) DeleteFileW(output.c_str());
    else error.clear();
    return ok;
}

#endif
} // namespace alien::video
