#include "DiskAudioFile.h"
#include "DiskRecording.h"
#include <iostream>
#include <stdexcept>
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
int main() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienDiskReaderTests", "");
    require(root.createDirectory().wasOk(), "create test directory");
    const auto file = root.getChildFile("Stereo.wav");
    juce::String error;
    auto writer = alien::RecordingFile::create(file, 48000, 2, error, root.getChildFile("Recovery"));
    require(bool(writer), "prepare real WAV");
    std::array<float, 4096> left{}, right{};
    for (int n = 0; n < 4096; ++n) { left[n] = .2f * std::sin(n*.07f); right[n] = -left[n]; }
    const float* inputs[]{left.data(), right.data()};
    require(writer->write(inputs, 2, 4096) && writer->write(inputs, 2, 4096), "write stereo source");
    require(writer->finish(false).file.existsAsFile(), "publish WAV");
    writer.reset();
    auto source = alien::JuceDiskAudioFile::inspect(file, error);
    require(source && error.isEmpty() && source->frames == 8192 && source->channels == 2, "inspect metadata without whole-file decode");
    auto first = source->open(), second = source->open();
    require(first && second, "independent real decoders");
    std::array<float, 16> a{}, b{}, c{}, d{};
    require(first->read(123, a.data(), b.data(), 16)
        && second->read(4106, c.data(), d.data(), 16), "independent source positions");
    for (int n = 0; n < 16; ++n) {
        require(std::abs(a[n]-left[123+n]) < .00001f && std::abs(b[n]+a[n]) < .00001f, "PCM stereo read");
        require(std::abs(c[n]-left[10+n]) < .00001f && std::abs(d[n]+c[n]) < .00001f, "second reader starts elsewhere");
    }
    require(!first->read(8190, a.data(), b.data(), 16)
        && !first->read(-1, a.data(), b.data(), 1)
        && !first->read(0, a.data(), nullptr, 1), "invalid reads rejected");
    first.reset(); second.reset();
    require(file.deleteFile(), "remove test source after decoder close");
    require(!source->open(), "removed source fails reopening");
    require(!alien::JuceDiskAudioFile::inspect(file, error) && error.isNotEmpty(), "missing source has useful error");
    const auto fake = root.getChildFile("damaged.mp3");
    require(fake.replaceWithText("not an mp3"), "make malformed source");
    require(!alien::JuceDiskAudioFile::inspect(fake, error) && error.isNotEmpty(), "malformed MP3 rejected");

    // Multi-format disk-stream inspection and random-offset reads (FLAC, AIFF, AIF, OGG)
    juce::AudioBuffer<float> streamStereo(2, 8192);
    for (int n = 0; n < 4096; ++n) {
        streamStereo.setSample(0, n, left[static_cast<std::size_t>(n)]);
        streamStereo.setSample(1, n, right[static_cast<std::size_t>(n)]);
        streamStereo.setSample(0, 4096 + n, left[static_cast<std::size_t>(n)]);
        streamStereo.setSample(1, 4096 + n, right[static_cast<std::size_t>(n)]);
    }
    auto writeFormat = [&](const juce::File& target, juce::AudioFormat& fmt, int bits, int quality = 0) {
        target.deleteFile();
        std::unique_ptr<juce::OutputStream> stream(target.createOutputStream());
        if (!stream) return false;
        auto opts = juce::AudioFormatWriterOptions().withSampleRate(48000.0).withNumChannels(2)
            .withBitsPerSample(bits).withQualityOptionIndex(quality);
        auto w = fmt.createWriterFor(stream, opts);
        const bool ok = w && w->writeFromAudioSampleBuffer(streamStereo, 0, streamStereo.getNumSamples());
        w.reset();
        return ok;
    };
    struct FormatCase { const char* name; juce::AudioFormat& format; int bits; int quality; float tolerance; };
    juce::FlacAudioFormat flacFmt;
    juce::AiffAudioFormat aiffFmt;
    juce::OggVorbisAudioFormat oggFmt;
    for (const auto& tc : std::array<FormatCase, 4>{
            FormatCase{"Stereo.flac", flacFmt, 24, 0, 1e-4f},
            FormatCase{"Stereo.aiff", aiffFmt, 24, 0, 1e-4f},
            FormatCase{"Stereo.aif", aiffFmt, 16, 0, 1e-4f},
            FormatCase{"Stereo.ogg", oggFmt, 32, 6, 0.05f}}) {
        const auto media = root.getChildFile(tc.name);
        require(writeFormat(media, tc.format, tc.bits, tc.quality), "write multi-format streaming test file");
        auto s = alien::JuceDiskAudioFile::inspect(media, error);
        require(s && error.isEmpty() && s->frames == 8192 && s->channels == 2 && s->sampleRate == 48000.0,
            "inspect multi-format metadata cleanly");
        auto r1 = s->open(), r2 = s->open();
        require(r1 && r2, "open independent multi-format readers");
        require(r1->read(123, a.data(), b.data(), 16) && r2->read(4106, c.data(), d.data(), 16),
            "independent multi-format offset reads succeed");
        for (int n = 0; n < 16; ++n) {
            require(std::abs(a[n] - left[123 + n]) < tc.tolerance && std::abs(b[n] - right[123 + n]) < tc.tolerance,
                "first reader offset matches source within tolerance");
            require(std::abs(c[n] - left[10 + n]) < tc.tolerance && std::abs(d[n] - right[10 + n]) < tc.tolerance,
                "second reader offset matches source within tolerance");
        }
        // Backward loop-wrap read checks (seek back near start after reading past midpoint).
        for (const int wrapStart : {0, 50, 123}) {
            require(r2->read(wrapStart, c.data(), d.data(), 16), "backward loop-wrap read succeeds");
            for (int n = 0; n < 16; ++n)
                require(std::abs(c[n] - left[wrapStart + n]) < tc.tolerance
                    && std::abs(d[n] - right[wrapStart + n]) < tc.tolerance,
                    "backward loop-wrap audio matches source within tolerance");
        }
        r1.reset(); r2.reset(); s.reset();
        const auto corrupt = root.getChildFile(juce::String("corrupt-") + tc.name);
        require(corrupt.replaceWithText("corrupt"), "write corrupt multi-format file");
        require(!alien::JuceDiskAudioFile::inspect(corrupt, error) && error.isNotEmpty(), "corrupt file rejected");
    }

    source.reset();
    require(root.deleteRecursively(), "clean test directory");
    std::cout << "Real WAV, FLAC, AIFF, AIF and OGG metadata, independent readers, stereo, bounds and missing media passed\n";
}
