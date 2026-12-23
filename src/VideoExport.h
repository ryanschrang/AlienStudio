#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>

// PARITY-43: fits a rendered Song mix to the video it will be muxed with.
namespace alien::video {

inline bool isVideoFile(const juce::File& file) { return file.hasFileExtension("mp4;mov;m4v"); }

// Writes `mix` (the Song from its start) as 16-bit audio that lines up with a video
// whose first frame plays at `videoStart` seconds of the Song: the Song before that
// is left out (or, when the video starts first, silence is put in front), and the
// result is `seconds` long, padded with silence past the end of the mix.
inline bool alignMix(const juce::File& mix, const juce::File& out, double videoStart, double seconds, juce::String& error) {
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(mix.createInputStream().release(), true));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->numChannels == 0) { error = "Could not read the rendered mix."; return false; }
    if (!std::isfinite(videoStart) || !std::isfinite(seconds) || seconds <= 0) { error = "The video's length is unknown."; return false; }
    out.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = out.createOutputStream();
    if (stream == nullptr) { error = "Could not write the audio for the video."; return false; }
    const auto channels = static_cast<int>(std::min(reader->numChannels, 2u));
    auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}
        .withSampleRate(reader->sampleRate).withNumChannels(channels).withBitsPerSample(16));
    if (writer == nullptr) { error = "Could not write the audio for the video."; return false; }
    auto position = static_cast<juce::int64>(std::llround(videoStart * reader->sampleRate));
    auto left = static_cast<juce::int64>(std::llround(seconds * reader->sampleRate));
    juce::AudioBuffer<float> block(channels, 8192);
    while (left > 0) {
        const auto count = static_cast<int>(std::min<juce::int64>(left, block.getNumSamples()));
        // The reader gives silence before the start and past the end.
        if (!reader->read(&block, 0, count, position, true, channels > 1) || !writer->writeFromAudioSampleBuffer(block, 0, count)) {
            error = "Could not write the audio for the video.";
            return false;
        }
        position += count;
        left -= count;
    }
    return true;
}

} // namespace alien::video
