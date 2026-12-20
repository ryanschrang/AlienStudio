#pragma once
#include "AudioImportFormats.h"
#include "StemSeparation.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <filesystem>
#include <memory>
#include <optional>

namespace alien::stem_separation {

struct FileResult {
    juce::File directory;
    juce::String error;
};

inline FileResult exportFiles(const juce::File& source, const juce::File& parent, int rate,
                              std::size_t window, std::size_t overlap, const Infer& infer, const Cancel& cancel,
                              std::optional<FrameRange> range = {}) {
    const auto failure = [](const juce::String& message) { return FileResult{{}, message}; };
    juce::AudioFormatManager formats;
    audio_import::registerFormats(formats);
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
    if (!reader || reader->lengthInSamples <= 0 || reader->numChannels < 1 || reader->numChannels > 2)
        return failure("Choose a readable mono or stereo audio file.");
    if (reader->sampleRate != rate)
        return failure("The audio file must be at the model's sample rate (" + juce::String(rate) + " Hz).");
    // Four-byte float samples, two channels, and room for the RIFF header.
    constexpr juce::int64 maxWavFrames = (0xffffffffLL - 4096) / 8;
    // PARITY-35: only a selected part of the file is separated; the stems are that long and start at its first frame.
    juce::int64 first = 0, length = reader->lengthInSamples;
    if (range) {
        if (range->start < 0 || range->frames <= 0 || range->start + range->frames > reader->lengthInSamples)
            return failure("The selected range is outside the audio file.");
        first = range->start;
        length = range->frames;
    }
    if (length > maxWavFrames) return failure("The audio exceeds the stereo WAV size limit.");
    if (!parent.isDirectory()) return failure("Choose an existing output folder.");

    constexpr std::array<const char*, stemCount> filenames{"Drums.wav", "Bass.wav", "Other.wav", "Vocals.wav"};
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
    const auto options = juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2)
        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    for (std::size_t index = 0; index < stemCount; ++index) {
        staging.files[index] = staging.directory.getChildFile(filenames[index]);
        std::unique_ptr<juce::OutputStream> stream = staging.files[index].createOutputStream();
        if (stream) writers[index] = juce::WavAudioFormat().createWriterFor(stream, options);
        if (!writers[index]) return failure("Could not open all four WAV outputs.");
    }

    const auto read = [&](std::size_t start, std::size_t count, StereoBuffer& audio) {
        float* channels[]{audio[0].data(), audio[1].data()};
        const auto length = static_cast<int>(count);
        if (!reader->read(channels, static_cast<int>(reader->numChannels), first + static_cast<juce::int64>(start), length)) return false;
        if (reader->numChannels == 1) std::copy_n(channels[0], length, channels[1]);
        return true;
    };
    const auto write = [&](Stem stem, std::size_t, StereoView audio) {
        const float* channels[]{audio.left, audio.right};
        return writers[static_cast<std::size_t>(stem)]->writeFromFloatArrays(channels, 2, static_cast<int>(audio.frames));
    };
    const auto result = process(static_cast<std::size_t>(length), window, overlap, read, infer, write, cancel);
    switch (result.status) {
        case Status::complete: break;
        case Status::cancelled: return failure("Stem separation cancelled.");
        case Status::readFailed: return failure("Could not read the source audio.");
        case Status::inferenceFailed: return failure("The model could not separate this audio.");
        case Status::writeFailed: return failure("Could not write the stem WAV files.");
        case Status::invalidInput: return failure("The stem model has invalid processing settings.");
    }
    for (auto& writer : writers) {
        if (!writer->flush()) return failure("Could not finish the stem WAV files.");
        writer.reset();
    }
    if (cancel && cancel()) return failure("Stem separation cancelled.");
    const auto output = parent.getNonexistentChildFile(source.getFileNameWithoutExtension() + " stems", "", false);
    std::error_code renameError;
    std::filesystem::rename(staging.directory.getFullPathName().toWideCharPointer(),
                            output.getFullPathName().toWideCharPointer(), renameError);
    if (renameError) return failure("Could not publish the stem output folder.");
    staging.directory = juce::File{};
    return {output, {}};
}

} // namespace alien::stem_separation
