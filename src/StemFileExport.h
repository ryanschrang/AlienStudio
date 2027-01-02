#pragma once
// PARITY-35: one audio file to four stem WAVs. Any readable mono or stereo file at any sample rate goes in; the
// stems come out as 44.1 kHz stereo (the model's rate), lined up with the source from its first sample.
#include "AudioImportFormats.h"
#include "StemSeparation.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <filesystem>
#include <memory>
#include <optional>

namespace alien::stem_separation {

// A reader's audio as 44.1 kHz stereo, read front to back. A mono file is copied to both channels.
class StereoSource {
public:
    StereoSource(juce::AudioFormatReader& r, juce::int64 firstFrame, juce::int64 frameCount)
        : reader(r), next(firstFrame), end(firstFrame + frameCount),
          ratio(r.sampleRate / static_cast<double>(stem_separation::sampleRate)) {
        length = resampled() ? static_cast<std::size_t>(std::llround(static_cast<double>(frameCount) / ratio))
                             : static_cast<std::size_t>(frameCount);
        // The interpolator answers a few samples late; that much output is thrown away so the stems stay in time.
        if (resampled()) skip = static_cast<std::size_t>(std::llround(juce::WindowedSincInterpolator::getBaseLatency() / ratio));
    }

    std::size_t frames() const noexcept { return length; }

    bool read(float* left, float* right, std::size_t count) {
        while (skip > 0) {
            std::array<std::array<float, 256>, channelCount> unused{};
            const auto n = std::min<std::size_t>(skip, 256);
            if (!produce(unused[0].data(), unused[1].data(), n)) return false;
            skip -= n;
        }
        return produce(left, right, count);
    }

private:
    bool resampled() const noexcept { return std::abs(reader.sampleRate - stem_separation::sampleRate) > 1.0e-6; }

    // The next `count` frames of the file; silence past its end.
    bool take(float* left, float* right, int count) {
        std::fill_n(left, count, 0.0f);
        std::fill_n(right, count, 0.0f);
        const auto available = static_cast<int>(std::min<juce::int64>(count, std::max<juce::int64>(0, end - next)));
        if (available > 0) {
            float* channels[]{left, right};
            if (!reader.read(channels, static_cast<int>(reader.numChannels), next, available)) return false;
            if (reader.numChannels == 1) std::copy_n(left, available, right);
        }
        next += count;
        return true;
    }

    bool produce(float* left, float* right, std::size_t count) {
        if (!resampled()) return take(left, right, static_cast<int>(count));
        std::size_t done = 0;
        while (done < count) {
            const int chunk = static_cast<int>(std::min<std::size_t>(count - done, 4096));
            const auto needed = static_cast<std::size_t>(std::ceil(chunk * ratio)) + 8;
            const auto have = held[0].size();
            if (have < needed) {
                for (auto& channel : held) channel.resize(needed);
                if (!take(held[0].data() + have, held[1].data() + have, static_cast<int>(needed - have))) return false;
            }
            const int used = interpolators[0].process(ratio, held[0].data(), left + done, chunk);
            interpolators[1].process(ratio, held[1].data(), right + done, chunk);
            for (auto& channel : held) channel.erase(channel.begin(), channel.begin() + used);
            done += static_cast<std::size_t>(chunk);
        }
        return true;
    }

    juce::AudioFormatReader& reader;
    juce::int64 next{}, end{};
    double ratio{1.0};
    std::size_t length{}, skip{};
    std::array<std::vector<float>, channelCount> held;
    std::array<juce::WindowedSincInterpolator, channelCount> interpolators;
};

struct FileResult {
    juce::File directory;
    juce::String error;
    bool cancelled{};
};

inline constexpr std::array<const char*, stemCount> stemFileNames{"Drums.wav", "Bass.wav", "Other.wav", "Vocals.wav"};

// `range` separates only that part of the source file, in the file's own frames.
inline FileResult exportFiles(const juce::File& source, const juce::File& parent, const Infer& infer, const Cancel& cancel,
                              std::optional<FrameRange> range = {}, const Progress& progress = {}) {
    const auto failure = [](const juce::String& message) { return FileResult{{}, message}; };
    const auto cancelledResult = [] { return FileResult{{}, "Stem separation cancelled.", true}; };
    juce::AudioFormatManager formats;
    audio_import::registerFormats(formats);
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (!reader || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels < 1 || reader->numChannels > 2)
        return failure("Choose a readable mono or stereo audio file.");
    juce::int64 first = 0, length = reader->lengthInSamples;
    if (range) {
        if (range->start < 0 || range->frames <= 0 || range->start + range->frames > reader->lengthInSamples)
            return failure("The selected range is outside the audio file.");
        first = range->start;
        length = range->frames;
    }
    StereoSource audio(*reader, first, length);
    // Four-byte float samples, two channels, and room for the RIFF header.
    constexpr juce::int64 maxWavFrames = (0xffffffffLL - 4096) / 8;
    if (static_cast<juce::int64>(audio.frames()) > maxWavFrames) return failure("The audio exceeds the stereo WAV size limit.");
    if (audio.frames() == 0) return failure("The audio is too short to separate.");
    if (!parent.isDirectory()) return failure("Choose an existing output folder.");

    struct Staging {
        juce::File directory;
        std::array<juce::File, stemCount> files;
        ~Staging() {
            if (directory == juce::File{}) return;
            for (const auto& file : files) if (file != juce::File{}) file.deleteFile();
            directory.deleteFile();
        }
    } staging;
    const auto temporary = parent.getChildFile("Alien Studio stems in progress " + juce::Uuid().toString());
    if (temporary.exists() || temporary.createDirectory().failed())
        return failure("Could not create the stem output folder.");
    staging.directory = temporary;
    std::array<std::unique_ptr<juce::AudioFormatWriter>, stemCount> writers;
    const auto options = juce::AudioFormatWriterOptions{}.withSampleRate(stem_separation::sampleRate).withNumChannels(2)
        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    for (std::size_t index = 0; index < stemCount; ++index) {
        staging.files[index] = staging.directory.getChildFile(stemFileNames[index]);
        std::unique_ptr<juce::OutputStream> stream = staging.files[index].createOutputStream();
        if (stream) writers[index] = juce::WavAudioFormat().createWriterFor(stream, options);
        if (!writers[index]) return failure("Could not open all four WAV outputs.");
    }

    const auto read = [&](std::size_t, std::size_t count, float* left, float* right) { return audio.read(left, right, count); };
    const auto write = [&](Stem stem, const float* left, const float* right, std::size_t count) {
        const float* channels[]{left, right};
        return writers[static_cast<std::size_t>(stem)]->writeFromFloatArrays(channels, 2, static_cast<int>(count));
    };
    const auto result = separate(audio.frames(), read, infer, write, cancel, progress);
    switch (result.status) {
        case Status::complete: break;
        case Status::cancelled: return cancelledResult();
        case Status::readFailed: return failure("Could not read the source audio.");
        case Status::inferenceFailed: return failure("The model could not separate this audio.");
        case Status::writeFailed: return failure("Could not write the stem WAV files.");
        case Status::invalidInput: return failure("There is no audio to separate.");
    }
    for (auto& writer : writers) {
        if (!writer->flush()) return failure("Could not finish the stem WAV files.");
        writer.reset();
    }
    if (cancel && cancel()) return cancelledResult();
    const auto output = parent.getNonexistentChildFile(source.getFileNameWithoutExtension() + " stems", "", false);
    std::error_code renameError;
    std::filesystem::rename(std::filesystem::path(staging.directory.getFullPathName().toWideCharPointer()),
                            std::filesystem::path(output.getFullPathName().toWideCharPointer()), renameError);
    if (renameError) return failure("Could not publish the stem output folder.");
    staging.directory = juce::File{};
    return {output, {}};
}

} // namespace alien::stem_separation
