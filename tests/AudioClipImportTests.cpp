#include "AudioClipImport.h"
#include "DiskRecording.h"
#include "Sf2TestFont.h"
#include "SoundFontImport.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

static void writeU16(std::ostream& out, std::uint16_t value) {
    out.put(static_cast<char>(value & 0xff));
    out.put(static_cast<char>((value >> 8) & 0xff));
}

static void writeU32(std::ostream& out, std::uint32_t value) {
    writeU16(out, static_cast<std::uint16_t>(value & 0xffff));
    writeU16(out, static_cast<std::uint16_t>(value >> 16));
}

static juce::File createTestWav() {
    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto file = directory.getNonexistentChildFile("AlienStudioAudioClipTest", ".wav", false);
    std::ofstream out(file.getFullPathName().toStdString(), std::ios::binary);
    const std::array<std::int16_t, 4> samples{0, 32767, 0, -32768};
    const auto bytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    out.write("RIFF", 4); writeU32(out, 36 + bytes); out.write("WAVE", 4);
    out.write("fmt ", 4); writeU32(out, 16); writeU16(out, 1); writeU16(out, 1);
    writeU32(out, 8000); writeU32(out, 16000); writeU16(out, 2); writeU16(out, 16);
    out.write("data", 4); writeU32(out, bytes);
    for (const auto sample : samples) writeU16(out, static_cast<std::uint16_t>(sample));
    out.close();
    return file;
}

static bool writeEncodedAudio(const juce::File& file, juce::AudioFormat& format,
                              double rate, int channels, int bitsPerSample,
                              const juce::AudioBuffer<float>& buffer, int quality = 0) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    if (!stream) return false;
    auto options = juce::AudioFormatWriterOptions()
        .withSampleRate(rate)
        .withNumChannels(channels)
        .withBitsPerSample(bitsPerSample)
        .withQualityOptionIndex(quality);
    auto writer = format.createWriterFor(stream, options);
    if (!writer) return false;
    const bool ok = writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
    writer.reset();
    return ok && file.existsAsFile() && file.getSize() > 0;
}

// A take as DiskRecording writes it (24-bit mono WAV), silent but for its last frame.
static juce::File createTake(std::uint64_t frames) {
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioTake", ".wav", false);
    auto out = file.createOutputStream();
    require(out != nullptr, "the take fixture is created");
    const auto header = alien::RecordingFile::makeHeader(48000.0, 1, frames);
    require(out->write(header.data(), header.size())
        && out->setPosition(static_cast<juce::int64>(header.size() + (frames - 1) * 3)), "the take fixture is sized");
    const std::uint8_t last[4]{0, 0, 0x40, 0};   // half scale, then the data chunk's pad byte
    require(out->write(last, (frames * 3 & 1u) != 0 ? 4u : 3u), "the take fixture is written");
    out->flush();
    return file;
}

static void recordedTakesLoadIntoSession() {
    constexpr auto decodedFrames = alien::SessionAudioClip::maxDecodedBytes / sizeof(float);   // mono
    const auto small = createTake(480);
    const auto kept = alien::loadRecordedSessionAudio(small);
    require(kept.clip != nullptr && !kept.clip->streamed() && kept.clip->frames == 480, "a short take is decoded");
    small.deleteFile();

    const auto large = createTake(decodedFrames + 1);
    const auto loaded = alien::loadRecordedSessionAudio(large);
    require(loaded.clip != nullptr, "a take over 128 MiB loads into Session");
    require(loaded.clip->streamed() && loaded.clip->decodedBytes() == 0 && loaded.clip->left.empty(),
        "a take over 128 MiB plays from disk, none of it held in memory");
    require(loaded.clip->valid() && loaded.clip->frames == decodedFrames + 1, "the whole take is there");
    float end{};
    const auto reader = loaded.clip->streamSource->open();
    require(reader && reader->read(static_cast<std::int64_t>(decodedFrames), &end, nullptr, 1) && end > 0.49f,
        "its last frame is read from disk");
    large.deleteFile();
}

int main() {
    recordedTakesLoadIntoSession();
    const auto wav = createTestWav();
    const auto decoded = alien::decodeSessionAudioClip(wav);
    require(decoded.clip != nullptr && decoded.error.isEmpty(), "valid PCM WAV imports successfully");
    require(decoded.clip->valid() && decoded.clip->channels == 1 && decoded.clip->frames == 4
        && decoded.clip->waveformCount == 4, "WAV import publishes validated samples and waveform peaks");
    require(decoded.clip->left[1] > 0.99f && decoded.clip->left[3] < -0.99f,
        "WAV decoder preserves normalized sample values");

    const auto unsupported = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("AlienStudioUnsupportedAudio.xyz");
    require(!alien::decodeSessionAudioClip(unsupported).clip,
        "unsupported file extensions are rejected before decoder lookup");
    // T2-02: a SoundFont is read for the Channel Rack only.
    {
        const auto bytes = sf2_test::makeFont();
        const auto sf = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AlienStudioTestFont.sf2");
        require(sf.replaceWithData(bytes.data(), bytes.size()), "the test SoundFont is written");
        const auto rack = alien::decodeRackAudioClip(sf);
        require(rack.clip != nullptr && rack.clip->soundFont != nullptr && rack.clip->valid() && rack.clip->frames == 0,
            "the rack reads an .sf2 as a clip that carries the SoundFont");
        require(rack.clip->soundFont->presets.size() == 1 && rack.clip->decodedBytes() > 0, "its samples are counted against audio memory");
        require(!alien::decodeSessionAudioClip(sf).clip, "Session audio still refuses an .sf2");
        const auto damaged = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AlienStudioDamagedFont.sf2");
        require(damaged.replaceWithData(bytes.data(), bytes.size() / 2), "a half font is written");
        const auto bad = alien::decodeRackAudioClip(damaged);
        require(bad.clip == nullptr && bad.error.isNotEmpty(), "a damaged .sf2 is refused with a reason");
        require(!alien::decodeRackAudioClip(sf.getSiblingFile("AlienStudioNoSuchFont.sf2")).clip, "a missing .sf2 is refused");
        sf.deleteFile(); damaged.deleteFile();
    }
    wav.deleteFile();

    // Centralized format extension checks (case-insensitive across WAV/MP3/FLAC/AIFF/AIF/OGG)
    namespace ai = alien::audio_import;
    for (const auto* validName : {"Kick.wav", "HIT.WAV", "Snare.MP3", "Sub.flac", "LOOP.FLAC",
                                  "Pad.aiff", "Perc.AIFF", "Vox.aif", "Chord.AIF", "Atmos.ogg", "FX.OGG", "Song.m4a", "Voice.M4A", "Clip.aac",
                                  "Break.rex", "LOOP.REX", "Groove.rx2", "Kit.RX2"}) {
        const auto candidate = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(validName);
        require(ai::isSupportedFile(candidate), "isSupportedFile accepts all supported formats case-insensitively");
        require(ai::isSupportedExtension(candidate.getFileExtension()), "isSupportedExtension accepts leading dot extensions");
    }
    for (const auto* badName : {"notes.txt", "clip.mid", "noext", "fake.flac.txt", "loop.xyz"}) {
        const auto candidate = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(badName);
        require(!ai::isSupportedFile(candidate), "isSupportedFile rejects unsupported extensions");
        require(!ai::isSupportedExtension(candidate.getFileExtension()), "isSupportedExtension rejects unsupported extensions");
    }
    require(!ai::isSupportedFile(juce::File{}) && !ai::isSupportedExtension("") && !ai::isSupportedExtension("."),
        "empty files and blank extensions are rejected");

    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienAudioClipImportFormats", "", false);
    require(root.createDirectory().wasOk(), "create format fixture directory");

    juce::AudioBuffer<float> stereo48(2, 24000);
    for (int i = 0; i < stereo48.getNumSamples(); ++i) {
        const float v = 0.45f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 440.0 * i / 48000.0));
        stereo48.setSample(0, i, v);
        stereo48.setSample(1, i, -v);
    }
    juce::AudioBuffer<float> mono16k(1, 256);
    for (int i = 0; i < mono16k.getNumSamples(); ++i)
        mono16k.setSample(0, i, 0.5f * static_cast<float>(std::cos(2.0 * juce::MathConstants<double>::pi * i / 32.0)));

    juce::FlacAudioFormat flacFormat;
    juce::AiffAudioFormat aiffFormat;
    juce::OggVorbisAudioFormat oggFormat;

    // 1) Mono 16-bit FLAC + Stereo 24-bit FLAC
    const auto flacMono = root.getChildFile("mono16.flac");
    require(writeEncodedAudio(flacMono, flacFormat, 44100.0, 1, 16, mono16k), "write mono 16-bit FLAC");
    const auto resFlacMono = alien::decodeSessionAudioClip(flacMono);
    require(resFlacMono.clip && resFlacMono.error.isEmpty() && resFlacMono.clip->channels == 1
        && resFlacMono.clip->sampleRate == 44100.0 && resFlacMono.clip->frames == 256, "mono FLAC imports cleanly");

    const auto flacStereo = root.getChildFile("stereo24.FLAC");
    require(writeEncodedAudio(flacStereo, flacFormat, 48000.0, 2, 24, stereo48), "write stereo 24-bit FLAC");
    const auto resFlacStereo = alien::importSessionAudioClip(flacStereo);
    require(resFlacStereo.clip && resFlacStereo.error.isEmpty() && resFlacStereo.clip->channels == 2
        && resFlacStereo.clip->sampleRate == 48000.0 && resFlacStereo.clip->frames == 24000
        && resFlacStereo.clip->waveformCount > 0, "stereo FLAC imports and analyses");
    for (int i = 0; i < 1000; ++i)
        require(std::abs(resFlacStereo.clip->left[static_cast<std::size_t>(i)] - stereo48.getSample(0, i)) < 1e-4f
            && std::abs(resFlacStereo.clip->right[static_cast<std::size_t>(i)] - stereo48.getSample(1, i)) < 1e-4f,
            "FLAC decode preserves PCM values cleanly");

    // 2) Stereo 24-bit AIFF and uppercase mono 16-bit AIF
    const auto aiffFile = root.getChildFile("loop.aiff");
    require(writeEncodedAudio(aiffFile, aiffFormat, 48000.0, 2, 24, stereo48), "write stereo 24-bit AIFF");
    const auto resAiff = alien::importSessionAudioClip(aiffFile);
    require(resAiff.clip && resAiff.error.isEmpty() && resAiff.clip->channels == 2
        && resAiff.clip->sampleRate == 48000.0 && resAiff.clip->frames == 24000, "AIFF imports cleanly");
    for (int i = 0; i < 1000; ++i)
        require(std::abs(resAiff.clip->left[static_cast<std::size_t>(i)] - stereo48.getSample(0, i)) < 1e-4f
            && std::abs(resAiff.clip->right[static_cast<std::size_t>(i)] - stereo48.getSample(1, i)) < 1e-4f,
            "AIFF decode preserves PCM values cleanly");

    const auto aifFile = root.getChildFile("HIT.AIF");
    require(writeEncodedAudio(aifFile, aiffFormat, 44100.0, 1, 16, mono16k), "write mono 16-bit AIF");
    const auto resAif = alien::decodeSessionAudioClip(aifFile);
    require(resAif.clip && resAif.error.isEmpty() && resAif.clip->channels == 1
        && resAif.clip->sampleRate == 44100.0 && resAif.clip->frames == 256, ".AIF imports cleanly");

    // 3) Lossy Stereo Ogg Vorbis (.ogg): verify duration, channels, anti-phase relationship, and 440 Hz tone
    const auto oggFile = root.getChildFile("pad.ogg");
    require(writeEncodedAudio(oggFile, oggFormat, 48000.0, 2, 32, stereo48, 6), "write stereo OGG");
    const auto resOgg = alien::importSessionAudioClip(oggFile);
    require(resOgg.clip && resOgg.error.isEmpty() && resOgg.clip->channels == 2
        && resOgg.clip->sampleRate == 48000.0 && resOgg.clip->frames == 24000
        && resOgg.clip->waveformCount > 0, "OGG imports and analyses");
    {
        int crosses = 0;
        const std::size_t begin = 2400, end = resOgg.clip->frames - 2400;
        for (std::size_t i = begin; i < end; ++i) {
            if (resOgg.clip->left[i - 1] <= 0.0f && resOgg.clip->left[i] > 0.0f) ++crosses;
            require(std::abs(resOgg.clip->left[i] + resOgg.clip->right[i]) < 0.05f,
                "OGG keeps stereo phase relationship within lossy tolerance");
        }
        const double hz = crosses * 48000.0 / static_cast<double>(end - begin);
        require(std::abs(hz - 440.0) < 5.0, "OGG decode preserves 440 Hz pitch");
    }

    // 4) Damaged/corrupt files for every supported extension fail with clear non-empty error
    for (const auto* corruptName : {"bad.wav", "bad.mp3", "bad.flac", "bad.aiff", "bad.aif", "bad.ogg", "bad.m4a", "bad.aac", "bad.rex", "bad.rx2"}) {
        const auto bad = root.getChildFile(corruptName);
        require(bad.replaceWithText("corrupt audio bytes"), "create corrupt audio fixture");
        const auto fail = alien::decodeSessionAudioClip(bad);
        require(!fail.clip && fail.error.isNotEmpty(), "corrupt supported file fails with non-empty error");
    }

    // 5) M4A / AAC: the manager offers a reader for the extension where Windows Media Foundation is built in, and the
    // failure message names the AAC codec rather than WAV.
    {
        juce::AudioFormatManager formats;
        ai::registerFormats(formats);
        require((formats.findFormatForFileExtension(".m4a") != nullptr) == alien::m4aSupported, "M4A is offered exactly where it can be decoded");
        require((formats.findFormatForFileExtension("aac") != nullptr) == alien::m4aSupported, "AAC is offered exactly where it can be decoded");
        require(ai::decodeFailureMessage(juce::File("x.m4a")).contains("AAC"), "the M4A failure message names the AAC codec");
        require(juce::String(ai::formatList).contains("M4A"), "the format list names M4A");
        require((formats.findFormatForFileExtension(".rex") != nullptr) == alien::rexImportSupported, "REX is offered for import");
        require((formats.findFormatForFileExtension(".rx2") != nullptr) == alien::rexImportSupported, "REX2 is offered for import");
        require(juce::String(ai::formatList).contains("REX"), "the format list names REX");
    }

    root.deleteRecursively();
    std::cout << "Background-import WAV, FLAC, AIFF, AIF, OGG and REX format validation passed\n";
}
