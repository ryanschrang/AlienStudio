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

// A reader's audio as 44.1 kHz stereo. A mono file is copied to both channels. The whole part is read at once: the
// resampler looks both ways.
class StereoSource {
public:
    StereoSource(juce::AudioFormatReader& r, juce::int64 firstFrame, juce::int64 frameCount)
        : reader(r), first(firstFrame), inputFrames(frameCount) {
        const auto from = static_cast<long long>(std::llround(r.sampleRate));
        resample = from != stem_separation::sampleRate;
        if (resample) resampler = std::make_unique<Resampler>(from, stem_separation::sampleRate, 64, 0.95, 14.77);
        length = resample ? resampler->outputLength(static_cast<std::size_t>(frameCount)) : static_cast<std::size_t>(frameCount);
    }

    std::size_t frames() const noexcept { return length; }

    bool read(std::size_t start, std::size_t count, float* left, float* right) {
        if (!resample) {
            float* channels[]{left, right};
            if (!reader.read(channels, static_cast<int>(reader.numChannels), first + static_cast<juce::int64>(start), static_cast<int>(count)))
                return false;
            if (reader.numChannels == 1) std::copy_n(left, count, right);
            return true;
        }
        if (input[0].empty() && !load()) return false;
        float* outputs[]{left, right};
        for (std::size_t c = 0; c < channelCount; ++c)
            resampler->render([&](std::size_t i) { return input[c][i]; }, input[c].size(), start, count, outputs[c]);
        return true;
    }

private:
    bool load() {
        for (auto& channel : input) channel.assign(static_cast<std::size_t>(inputFrames), 0.0f);
        for (juce::int64 done = 0; done < inputFrames; done += 1 << 16) {
            const auto count = static_cast<int>(std::min<juce::int64>(1 << 16, inputFrames - done));
            float* channels[]{input[0].data() + done, input[1].data() + done};
            if (!reader.read(channels, static_cast<int>(reader.numChannels), first + done, count)) return false;
            if (reader.numChannels == 1) std::copy_n(channels[0], count, channels[1]);
        }
        return true;
    }

    juce::AudioFormatReader& reader;
    juce::int64 first{}, inputFrames{};
    bool resample{};
    std::unique_ptr<Resampler> resampler;
    std::size_t length{};
    std::array<std::vector<float>, channelCount> input;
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
    // The song is held in memory while it is separated.
    if (audio.frames() > static_cast<std::size_t>(stem_separation::sampleRate) * 60 * 30)
        return failure("Stem separation takes up to 30 minutes of audio at a time.");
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

    const auto read = [&](std::size_t start, std::size_t count, float* left, float* right) { return audio.read(start, count, left, right); };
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
