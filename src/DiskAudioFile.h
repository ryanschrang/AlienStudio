#pragma once
#include "AudioImportFormats.h"
#include "DiskAudioStream.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <array>

namespace alien {
// Header-only metadata inspection happens on an import worker, never audio.
// Opening a source again produces a fresh decoder with an independent cursor.
class JuceDiskAudioFile final : public DiskAudioFile {
public:
    JuceDiskAudioFile(juce::File file, double rate, int channels, std::int64_t frames)
        : DiskAudioFile(rate, channels, frames), path(std::move(file)) {}
    static std::shared_ptr<JuceDiskAudioFile> inspect(const juce::File& path, juce::String& error) {
        if (!audio_import::isSupportedFile(path)) { error = audio_import::chooseSourceMessage(); return {}; }
        juce::AudioFormatManager formats;
        audio_import::registerFormats(formats);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(path));
        if (!reader) { error = "Cannot read audio source: " + path.getFullPathName(); return {}; }
        auto source = std::make_shared<JuceDiskAudioFile>(path, reader->sampleRate,
            static_cast<int>(reader->numChannels), reader->lengthInSamples);
        if (!source->valid()) { error = "Use non-empty mono/stereo audio at 8-192 kHz."; return {}; }
        error.clear();
        return source;
    }
    std::unique_ptr<DiskAudioReader> open() const override {
        auto reader = openReader(path, sampleRate, channels, frames);
        if (!reader) return {};
        return std::make_unique<Reader>(path, std::move(reader), sampleRate, channels, frames);
    }
    const juce::File path;
private:
    static std::unique_ptr<juce::AudioFormatReader> openReader(const juce::File& file,
                                                               double expectedRate,
                                                               int expectedChannels,
                                                               std::int64_t expectedFrames) {
        juce::AudioFormatManager formats;
        audio_import::registerFormats(formats);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (!reader || reader->sampleRate != expectedRate
            || reader->numChannels != static_cast<unsigned>(expectedChannels)
            || reader->lengthInSamples != expectedFrames)
            return {};
        return reader;
    }

    class Reader final : public DiskAudioReader {
    public:
        Reader(juce::File sourcePath, std::unique_ptr<juce::AudioFormatReader> reader,
               double rate, int channels, std::int64_t frames)
            : sourcePath(std::move(sourcePath)),
              decoder(std::move(reader)),
              sampleRate(rate),
              channels(channels),
              frames(frames),
              isOgg(decoder != nullptr && decoder->getFormatName().containsIgnoreCase("Ogg")) {}

        bool read(std::int64_t start, float* left, float* right, int count) override {
            if (start < 0 || count < 0 || start > frames || count > frames - start
                || !left || (channels == 2 && !right)) return false;
            if (count == 0) return true;
            if (isOgg && !ensureOggReady(start)) return false;
            float* data[]{left, right};
            if (!decoder || !decoder->read(data, channels, start, count)) return false;
            if (isOgg) oggCursor = std::max(oggCursor, start + count);
            return true;
        }
    private:
        bool ensureOggReady(std::int64_t start) {
            if (!decoder) return false;
            constexpr std::int64_t oggSafeSeekThreshold = 65536;
            // Work around two JUCE OggReader / vorbisfile quirks:
            // 1) Initial seek into page 0 leaves ov_file in OPENED (< STREAMSET), causing OV_EFAULT.
            // 2) Seeking backwards into [0, dataoffsets[0]) fails JUCE's (pos < begin) check.
            if (oggCursor >= 0 && start < oggCursor && start < oggSafeSeekThreshold) {
                auto reopened = openReader(sourcePath, sampleRate, channels, frames);
                if (!reopened) {
                    decoder.reset();
                    return false;
                }
                decoder = std::move(reopened);
                oggCursor = -1;
            }
            if (oggCursor < 0) {
                std::array<float, 4096> scratchLeft{}, scratchRight{};
                float* scratch[]{scratchLeft.data(), channels == 2 ? scratchRight.data() : nullptr};
                if (start < oggSafeSeekThreshold) {
                    if (start == 0) {
                        const int prime = static_cast<int>(std::min<std::int64_t>(1, frames));
                        if (prime > 0 && !decoder->read(scratch, channels, 0, prime)) return false;
                    } else {
                        for (std::int64_t pos = 0; pos < start;) {
                            const int step = static_cast<int>(std::min<std::int64_t>(4096, start - pos));
                            if (!decoder->read(scratch, channels, pos, step)) return false;
                            pos += step;
                        }
                    }
                } else {
                    const int prime = static_cast<int>(std::min<std::int64_t>(1, frames));
                    if (prime > 0 && !decoder->read(scratch, channels, 0, prime)) return false;
                }
                oggCursor = start;
            }
            return true;
        }

        juce::File sourcePath;
        std::unique_ptr<juce::AudioFormatReader> decoder;
        double sampleRate{};
        int channels;
        std::int64_t frames;
        bool isOgg{false};
        std::int64_t oggCursor{-1};
    };
};
} // namespace alien
