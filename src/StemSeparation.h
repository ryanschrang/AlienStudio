#pragma once
// PARITY-35 / CONV-02: offline four-stem separation around a Spleeter 4stems model (MIT, by Deezer).
//
// The model sees magnitude spectrograms only. For each of the four stems it returns an estimate of that stem's
// magnitude; the ratio of the squared estimates masks the mix's own spectrum, and the masked spectrum is turned back
// into audio. The masks add up to 1, so the four stems add up to the mix.
//
// The spectrogram is 4096-point frames every 1024 samples under a periodic Hann window, at 44.1 kHz. The model
// covers the lowest 1024 of the 2049 bins (up to about 11 kHz) in blocks of 512 frames, each block on its own, so a
// song streams through a block (about 12 s) at a time. Above 11 kHz each stem takes its frame's average mask.
//
// Nothing here runs on the audio callback.
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <vector>

namespace alien::stem_separation {

// The part of a source file to separate, in the file's own sample frames.
struct FrameRange { long long start{}, frames{}; };

enum class Stem : std::size_t { drums, bass, other, vocals };
inline constexpr std::size_t stemCount = 4;

inline constexpr int sampleRate = 44100;
inline constexpr int fftOrder = 12;
inline constexpr std::size_t fftSize = std::size_t{1} << fftOrder;
inline constexpr std::size_t hopSize = 1024;
inline constexpr std::size_t spectrumBins = fftSize / 2 + 1;
inline constexpr std::size_t modelBins = 1024;
inline constexpr std::size_t blockFrames = 512;
inline constexpr std::size_t blockSamples = blockFrames * hopSize;
inline constexpr std::size_t channelCount = 2;
inline constexpr std::size_t modelTensorSize = channelCount * blockFrames * modelBins;
// Silence in front of the first sample, so it sits under as many frames as any other.
inline constexpr std::size_t leadIn = fftSize - hopSize;

// [channel][frame][bin], the layout of the model's [2, 1, 512, 1024] tensors.
using Magnitude = std::vector<float>;
using Estimates = std::array<std::vector<float>, stemCount>;   // in Stem order

enum class Status { complete, invalidInput, cancelled, readFailed, inferenceFailed, writeFailed };
struct Result {
    Status status{Status::invalidInput};
    std::size_t framesWritten{};
    explicit operator bool() const noexcept { return status == Status::complete; }
};

// Called in order, each call following the last: `count` samples of 44.1 kHz stereo from `start`.
using Read = std::function<bool(std::size_t start, std::size_t count, float* left, float* right)>;
using Infer = std::function<bool(const Magnitude& mix, Estimates& estimates)>;
// Each stem's audio arrives in order.
using Write = std::function<bool(Stem stem, const float* left, const float* right, std::size_t count)>;
using Cancel = std::function<bool()>;
using Progress = std::function<void(double fraction)>;

inline Result separate(std::size_t totalFrames, const Read& read, const Infer& infer, const Write& write,
                       const Cancel& cancelled = {}, const Progress& progress = {}) {
    if (totalFrames == 0 || !read || !infer || !write) return {Status::invalidInput, 0};

    const std::size_t frames = (leadIn + totalFrames + hopSize - 1) / hopSize;
    const std::size_t blocks = (frames + blockFrames - 1) / blockFrames;

    std::vector<float> window(fftSize);
    for (std::size_t i = 0; i < fftSize; ++i)
        window[i] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(fftSize));
    const juce::dsp::FFT fft(fftOrder);
    std::vector<float> scratch(2 * fftSize);

    std::array<std::vector<float>, channelCount> input;
    for (auto& channel : input) channel.assign(blockSamples + leadIn, 0.0f);
    std::array<std::vector<float>, channelCount> spectrum;   // interleaved real and imaginary, per frame
    for (auto& channel : spectrum) channel.assign(blockFrames * spectrumBins * 2, 0.0f);
    Magnitude magnitude(modelTensorSize, 0.0f);
    Estimates estimates;
    for (auto& estimate : estimates) estimate.assign(modelTensorSize, 0.0f);
    std::array<std::array<std::vector<float>, channelCount>, stemCount> output;   // overlap-add, plus the tail of the next block
    for (auto& stem : output)
        for (auto& channel : stem) channel.assign(blockSamples + leadIn, 0.0f);
    std::vector<float> squares(blockSamples + leadIn, 0.0f);
    std::vector<float> mask(stemCount * spectrumBins);

    std::size_t written = 0;
    for (std::size_t block = 0; block < blocks; ++block) {
        if (cancelled && cancelled()) return {Status::cancelled, written};

        // Each block reads the next blockSamples of the source, after the last leadIn samples of the block before.
        for (auto& channel : input) {
            if (block > 0) std::copy(channel.begin() + static_cast<std::ptrdiff_t>(blockSamples), channel.end(), channel.begin());
            std::fill(channel.begin() + static_cast<std::ptrdiff_t>(leadIn), channel.end(), 0.0f);
        }
        const std::size_t start = block * blockSamples;
        if (start < totalFrames
            && !read(start, std::min(blockSamples, totalFrames - start), input[0].data() + leadIn, input[1].data() + leadIn))
            return {Status::readFailed, written};

        const std::size_t framesHere = std::min(blockFrames, frames - block * blockFrames);
        std::fill(magnitude.begin(), magnitude.end(), 0.0f);
        for (std::size_t channel = 0; channel < channelCount; ++channel)
            for (std::size_t frame = 0; frame < framesHere; ++frame) {
                std::fill(scratch.begin(), scratch.end(), 0.0f);
                for (std::size_t i = 0; i < fftSize; ++i) scratch[i] = input[channel][frame * hopSize + i] * window[i];
                fft.performRealOnlyForwardTransform(scratch.data(), true);
                std::copy_n(scratch.data(), spectrumBins * 2, spectrum[channel].data() + frame * spectrumBins * 2);
                float* row = magnitude.data() + (channel * blockFrames + frame) * modelBins;
                for (std::size_t bin = 0; bin < modelBins; ++bin)
                    row[bin] = std::hypot(scratch[2 * bin], scratch[2 * bin + 1]);
            }

        if (!infer(magnitude, estimates)) return {cancelled && cancelled() ? Status::cancelled : Status::inferenceFailed, written};
        for (const auto& estimate : estimates)
            if (estimate.size() != modelTensorSize) return {Status::inferenceFailed, written};

        for (std::size_t channel = 0; channel < channelCount; ++channel)
            for (std::size_t frame = 0; frame < framesHere; ++frame) {
                const std::size_t row = (channel * blockFrames + frame) * modelBins;
                std::array<float, stemCount> above{};
                for (std::size_t bin = 0; bin < modelBins; ++bin) {
                    constexpr float floor = 1.0e-10f;
                    float total = floor;
                    for (std::size_t stem = 0; stem < stemCount; ++stem) {
                        const float e = estimates[stem][row + bin];
                        total += e * e;
                    }
                    for (std::size_t stem = 0; stem < stemCount; ++stem) {
                        const float e = estimates[stem][row + bin];
                        const float value = (e * e + floor / stemCount) / total;
                        mask[stem * spectrumBins + bin] = value;
                        above[stem] += value;
                    }
                }
                for (std::size_t stem = 0; stem < stemCount; ++stem)
                    std::fill(mask.begin() + static_cast<std::ptrdiff_t>(stem * spectrumBins + modelBins),
                              mask.begin() + static_cast<std::ptrdiff_t>((stem + 1) * spectrumBins), above[stem] / modelBins);

                const float* mix = spectrum[channel].data() + frame * spectrumBins * 2;
                for (std::size_t stem = 0; stem < stemCount; ++stem) {
                    std::fill(scratch.begin(), scratch.end(), 0.0f);
                    for (std::size_t bin = 0; bin < spectrumBins; ++bin) {
                        scratch[2 * bin] = mix[2 * bin] * mask[stem * spectrumBins + bin];
                        scratch[2 * bin + 1] = mix[2 * bin + 1] * mask[stem * spectrumBins + bin];
                    }
                    fft.performRealOnlyInverseTransform(scratch.data());
                    float* out = output[stem][channel].data() + frame * hopSize;
                    for (std::size_t i = 0; i < fftSize; ++i) out[i] += scratch[i] * window[i];
                }
            }
        for (std::size_t frame = 0; frame < framesHere; ++frame)
            for (std::size_t i = 0; i < fftSize; ++i) squares[frame * hopSize + i] += window[i] * window[i];

        // Positions count from the start of the lead-in. Everything before the next block's first frame is finished.
        const bool last = block + 1 == blocks;
        const std::size_t blockStart = block * blockSamples;
        const std::size_t from = std::max(blockStart, leadIn);
        const std::size_t to = std::min(last ? leadIn + totalFrames : blockStart + blockSamples, leadIn + totalFrames);
        if (to > from) {
            const std::size_t offset = from - blockStart, count = to - from;
            for (std::size_t stem = 0; stem < stemCount; ++stem) {
                for (std::size_t channel = 0; channel < channelCount; ++channel)
                    for (std::size_t i = offset; i < offset + count; ++i)
                        output[stem][channel][i] = squares[i] > 1.0e-8f ? output[stem][channel][i] / squares[i] : 0.0f;
                if (!write(static_cast<Stem>(stem), output[stem][0].data() + offset, output[stem][1].data() + offset, count))
                    return {Status::writeFailed, written};
            }
            written += count;
        }

        const auto keep = [](std::vector<float>& values) {
            std::copy(values.begin() + static_cast<std::ptrdiff_t>(blockSamples), values.end(), values.begin());
            std::fill(values.begin() + static_cast<std::ptrdiff_t>(leadIn), values.end(), 0.0f);
        };
        for (auto& stem : output)
            for (auto& channel : stem) keep(channel);
        keep(squares);
        if (progress) progress(static_cast<double>(block + 1) / static_cast<double>(blocks));
    }
    return {Status::complete, written};
}

} // namespace alien::stem_separation
