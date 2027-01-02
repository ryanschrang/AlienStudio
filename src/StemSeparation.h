#pragma once
// PARITY-35 / CONV-02: offline four-stem separation around Meta's Stem Fission v1-Small (MIT).
//
// The steps follow the reference inference code (github.com/facebookresearch/stem-fission: pipeline.py, encoder.py,
// separator.py). A song at 44.1 kHz is cut into overlapping 8 s chunks. For each chunk the model takes a log-mel
// spectrogram of the mono mix at 24 kHz (for its encoder) and the chunk's complex spectrogram, and returns one complex
// mask per stem and channel. The masked spectrograms are turned back into audio and the chunks are cross-faded.
//
// Nothing here runs on the audio callback.
#include "StemResampler.h"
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

// The order of the model's outputs.
enum class Stem : std::size_t { drums, bass, other, vocals };
inline constexpr std::size_t stemCount = 4;
inline constexpr std::size_t channelCount = 2;

inline constexpr int sampleRate = 44100;
inline constexpr std::size_t chunkSamples = 8 * sampleRate;
inline constexpr std::size_t chunkStep = chunkSamples / 2;
inline constexpr std::size_t fadeSamples = chunkSamples / 10;

// The separator's spectrogram.
inline constexpr int fftOrder = 11;
inline constexpr std::size_t fftSize = std::size_t{1} << fftOrder;
inline constexpr std::size_t hopSize = 441;
inline constexpr std::size_t spectrumBins = fftSize / 2 + 1;
inline constexpr std::size_t chunkFrames = chunkSamples / hopSize + 1;   // 801

// The encoder's spectrogram.
inline constexpr int encoderRate = 24000;
inline constexpr int melFftOrder = 10;
inline constexpr std::size_t melFftSize = std::size_t{1} << melFftOrder;
inline constexpr std::size_t melHop = 240;
inline constexpr std::size_t melBands = 128;
inline constexpr std::size_t melFrames = 800;
inline constexpr float melMean = -4.089994845986366f;
inline constexpr float melDeviation = 2.0242277159094813f;

// [frame][band]
inline constexpr std::size_t melValues = melFrames * melBands;
// [left real, left imaginary, right real, right imaginary][frame][bin], the order Meta's model takes (the converted
// model's card gives another order, which does not reproduce Meta's output)
inline constexpr std::size_t spectrumValues = 2 * channelCount * chunkFrames * spectrumBins;
// [real, imaginary][stem][channel][frame][bin]
inline constexpr std::size_t maskValues = 2 * stemCount * channelCount * chunkFrames * spectrumBins;

enum class Status { complete, invalidInput, cancelled, readFailed, inferenceFailed, writeFailed };
struct Result {
    Status status{Status::invalidInput};
    std::size_t framesWritten{};
    explicit operator bool() const noexcept { return status == Status::complete; }
};

// Called in order, each call following the last: `count` samples of 44.1 kHz stereo from `start`.
using Read = std::function<bool(std::size_t start, std::size_t count, float* left, float* right)>;
using Infer = std::function<bool(const std::vector<float>& mel, const std::vector<float>& spectrum, std::vector<float>& masks)>;
// Each stem's audio arrives in order.
using Write = std::function<bool(Stem stem, const float* left, const float* right, std::size_t count)>;
using Cancel = std::function<bool()>;
using Progress = std::function<void(double fraction)>;

inline std::vector<float> hannWindow(std::size_t size) {
    std::vector<float> window(size);
    for (std::size_t i = 0; i < size; ++i)
        window[i] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(size));
    return window;
}

// Index i of a signal of `length` samples mirrored about its first and last sample (the edge is not repeated).
inline std::size_t reflect(std::ptrdiff_t i, std::size_t length) noexcept {
    if (length < 2) return 0;
    const auto period = static_cast<std::ptrdiff_t>(2 * (length - 1));
    i %= period;
    if (i < 0) i += period;
    return static_cast<std::size_t>(i < static_cast<std::ptrdiff_t>(length) ? i : period - i);
}

// The encoder's input: Slaney mel bands of the magnitude spectrogram, log, then normalised.
class MelSpectrogram {
public:
    MelSpectrogram() : fft(melFftOrder), window(hannWindow(melFftSize)) {
        const auto toMel = [](double hz) {
            constexpr double step = 200.0 / 3.0, knee = 1000.0;
            return hz < knee ? hz / step : knee / step + std::log(hz / knee) / (std::log(6.4) / 27.0);
        };
        const auto toHz = [](double mel) {
            constexpr double step = 200.0 / 3.0, knee = 1000.0, kneeMel = knee / step;
            return mel < kneeMel ? step * mel : knee * std::exp((std::log(6.4) / 27.0) * (mel - kneeMel));
        };
        std::array<double, melBands + 2> points{};
        const double top = toMel(encoderRate / 2.0);
        for (std::size_t i = 0; i < points.size(); ++i) points[i] = toHz(top * static_cast<double>(i) / (melBands + 1));
        for (std::size_t band = 0; band < melBands; ++band) {
            const double low = points[band], centre = points[band + 1], high = points[band + 2];
            const double scale = 2.0 / (high - low);   // equal energy per band
            auto& filter = filters[band];
            for (std::size_t bin = 0; bin <= melFftSize / 2; ++bin) {
                const double hz = static_cast<double>(bin) * encoderRate / melFftSize;
                const double value = std::min((hz - low) / (centre - low), (high - hz) / (high - centre));
                if (value <= 0.0) continue;
                if (filter.weights.empty()) filter.first = bin;
                filter.weights.push_back(static_cast<float>(value * scale));
            }
        }
    }

    // `mono` is 8 s at 24 kHz.
    void apply(const std::vector<float>& mono, std::vector<float>& mel) const {
        constexpr auto padding = static_cast<std::ptrdiff_t>((melFftSize - melHop) / 2);
        mel.resize(melValues);
        std::vector<float> scratch(2 * melFftSize), magnitude(melFftSize / 2 + 1);
        for (std::size_t frame = 0; frame < melFrames; ++frame) {
            std::fill(scratch.begin(), scratch.end(), 0.0f);
            for (std::size_t i = 0; i < melFftSize; ++i)
                scratch[i] = mono[reflect(static_cast<std::ptrdiff_t>(frame * melHop + i) - padding, mono.size())] * window[i];
            fft.performRealOnlyForwardTransform(scratch.data(), true);
            for (std::size_t bin = 0; bin < magnitude.size(); ++bin)
                magnitude[bin] = std::sqrt(scratch[2 * bin] * scratch[2 * bin] + scratch[2 * bin + 1] * scratch[2 * bin + 1] + 1.0e-9f);
            for (std::size_t band = 0; band < melBands; ++band) {
                float sum = 0.0f;
                for (std::size_t i = 0; i < filters[band].weights.size(); ++i) sum += magnitude[filters[band].first + i] * filters[band].weights[i];
                mel[frame * melBands + band] = (std::log(std::max(sum, 1.0e-5f)) - melMean) / melDeviation;
            }
        }
    }

private:
    struct Filter { std::size_t first{}; std::vector<float> weights; };
    juce::dsp::FFT fft;
    std::vector<float> window;
    std::array<Filter, melBands> filters;
};

// The separator's spectrogram of one chunk, and back again. Frames are centred on multiples of the hop, with the
// chunk mirrored beyond its ends.
class ChunkSpectrum {
public:
    ChunkSpectrum() : fft(fftOrder), window(hannWindow(fftSize)), weight(chunkSamples + fftSize, 0.0f), scratch(2 * fftSize) {
        for (std::size_t frame = 0; frame < chunkFrames; ++frame)
            for (std::size_t i = 0; i < fftSize; ++i) weight[frame * hopSize + i] += window[i] * window[i];
    }

    // Writes one channel into its real and imaginary planes of `spectrum`.
    void forward(const std::vector<float>& chunk, std::size_t channel, std::vector<float>& spectrum) {
        constexpr auto half = static_cast<std::ptrdiff_t>(fftSize / 2);
        float* real = spectrum.data() + 2 * channel * chunkFrames * spectrumBins;
        float* imaginary = real + chunkFrames * spectrumBins;
        for (std::size_t frame = 0; frame < chunkFrames; ++frame) {
            std::fill(scratch.begin(), scratch.end(), 0.0f);
            for (std::size_t i = 0; i < fftSize; ++i)
                scratch[i] = chunk[reflect(static_cast<std::ptrdiff_t>(frame * hopSize + i) - half, chunk.size())] * window[i];
            fft.performRealOnlyForwardTransform(scratch.data(), true);
            for (std::size_t bin = 0; bin < spectrumBins; ++bin) {
                real[frame * spectrumBins + bin] = scratch[2 * bin];
                imaginary[frame * spectrumBins + bin] = scratch[2 * bin + 1];
            }
        }
    }

    // The audio of one stem and channel: its mask times the mix's spectrum, overlap-added.
    void masked(const std::vector<float>& spectrum, const std::vector<float>& masks, std::size_t stem, std::size_t channel,
                std::vector<float>& audio) {
        constexpr std::size_t plane = chunkFrames * spectrumBins;
        const float* real = spectrum.data() + 2 * channel * plane;
        const float* imaginary = real + plane;
        const float* maskReal = masks.data() + (stem * channelCount + channel) * plane;
        const float* maskImaginary = masks.data() + (stemCount * channelCount + stem * channelCount + channel) * plane;
        std::vector<float> sum(chunkSamples + fftSize, 0.0f);
        for (std::size_t frame = 0; frame < chunkFrames; ++frame) {
            std::fill(scratch.begin(), scratch.end(), 0.0f);
            for (std::size_t bin = 0; bin < spectrumBins; ++bin) {
                const std::size_t at = frame * spectrumBins + bin;
                scratch[2 * bin] = maskReal[at] * real[at] - maskImaginary[at] * imaginary[at];
                scratch[2 * bin + 1] = maskReal[at] * imaginary[at] + maskImaginary[at] * real[at];
            }
            fft.performRealOnlyInverseTransform(scratch.data());
            for (std::size_t i = 0; i < fftSize; ++i) sum[frame * hopSize + i] += scratch[i] * window[i];
        }
        audio.resize(chunkSamples);
        for (std::size_t i = 0; i < chunkSamples; ++i) {
            const float w = weight[i + fftSize / 2];
            audio[i] = w > 1.0e-8f ? sum[i + fftSize / 2] / w : 0.0f;
        }
    }

private:
    juce::dsp::FFT fft;
    std::vector<float> window, weight, scratch;
};

// The chunks a song of `frames` samples is cut into, in samples of the mix extended by `padding` at both ends.
struct Layout { std::size_t padding{}, length{}, chunks{}; };
inline Layout layoutFor(std::size_t frames) noexcept {
    Layout layout;
    layout.padding = frames > 2 * chunkStep ? chunkStep : 0;
    layout.length = frames + 2 * layout.padding;
    layout.chunks = (layout.padding + frames + chunkStep - 1) / chunkStep;
    return layout;
}

inline Result separate(std::size_t totalFrames, const Read& read, const Infer& infer, const Write& write,
                       const Cancel& cancelled = {}, const Progress& progress = {}) {
    if (totalFrames == 0 || !read || !infer || !write) return {Status::invalidInput, 0};

    std::array<std::vector<float>, channelCount> mix;
    for (auto& channel : mix) channel.assign(totalFrames, 0.0f);
    constexpr std::size_t readBlock = 1u << 16;
    for (std::size_t start = 0; start < totalFrames; start += readBlock) {
        if (cancelled && cancelled()) return {Status::cancelled, 0};
        const auto count = std::min(readBlock, totalFrames - start);
        if (!read(start, count, mix[0].data() + start, mix[1].data() + start)) return {Status::readFailed, 0};
    }

    const auto layout = layoutFor(totalFrames);
    const MelSpectrogram melSpectrogram;
    ChunkSpectrum chunkSpectrum;
    const Resampler toEncoder(sampleRate, encoderRate, 6, 0.99);

    std::vector<float> mel, spectrum(spectrumValues), masks, audio, mono, mono24;
    std::array<std::vector<float>, channelCount> chunk;
    std::array<std::array<std::vector<float>, channelCount>, stemCount> sum;
    for (auto& stem : sum)
        for (auto& channel : stem) channel.assign(chunkSamples, 0.0f);
    std::vector<float> weight(chunkSamples, 0.0f), fade(chunkSamples);

    std::size_t written = 0;
    for (std::size_t index = 0; index < layout.chunks; ++index) {
        if (cancelled && cancelled()) return {Status::cancelled, written};
        const std::size_t start = index * chunkStep;
        const std::size_t end = std::min(start + chunkSamples, layout.length);
        const std::size_t samples = end - start;
        const bool mirrored = samples > chunkSamples / 2;
        for (std::size_t c = 0; c < channelCount; ++c) {
            chunk[c].assign(chunkSamples, 0.0f);
            for (std::size_t i = 0; i < samples; ++i)
                chunk[c][i] = mix[c][reflect(static_cast<std::ptrdiff_t>(start + i) - static_cast<std::ptrdiff_t>(layout.padding), totalFrames)];
            // A short last chunk is filled to 8 s: mirrored when more than half is audio, otherwise with silence.
            if (mirrored)
                for (std::size_t i = samples; i < chunkSamples; ++i) chunk[c][i] = chunk[c][reflect(static_cast<std::ptrdiff_t>(i), samples)];
        }
        mono.resize(chunkSamples);
        for (std::size_t i = 0; i < chunkSamples; ++i) mono[i] = 0.5f * (chunk[0][i] + chunk[1][i]);
        toEncoder.process(mono, mono24);
        melSpectrogram.apply(mono24, mel);
        for (std::size_t c = 0; c < channelCount; ++c) chunkSpectrum.forward(chunk[c], c, spectrum);

        if (!infer(mel, spectrum, masks) || masks.size() != maskValues)
            return {cancelled && cancelled() ? Status::cancelled : Status::inferenceFailed, written};

        const bool first = start == 0, last = end == layout.length;
        std::fill(fade.begin(), fade.end(), 1.0f);
        for (std::size_t i = 0; i < std::min(fadeSamples, samples); ++i)
            if (!first) fade[i] = static_cast<float>(i) / static_cast<float>(fadeSamples - 1);
        if (!last)   // a chunk that is not the last is a whole one
            for (std::size_t i = 0; i < fadeSamples; ++i)
                fade[samples - fadeSamples + i] = 1.0f - static_cast<float>(i) / static_cast<float>(fadeSamples - 1);

        for (std::size_t s = 0; s < stemCount; ++s)
            for (std::size_t c = 0; c < channelCount; ++c) {
                if (cancelled && cancelled()) return {Status::cancelled, written};
                chunkSpectrum.masked(spectrum, masks, s, c, audio);
                for (std::size_t i = 0; i < samples; ++i) sum[s][c][i] += audio[i] * fade[i];
            }
        for (std::size_t i = 0; i < samples; ++i) weight[i] += fade[i];

        // Everything before the next chunk's start is finished; only the part inside the song is written.
        const bool final = index + 1 == layout.chunks;
        const std::size_t done = final ? layout.length : start + chunkStep;
        const std::size_t from = std::max(start, layout.padding);
        const std::size_t to = std::min(done, layout.padding + totalFrames);
        if (to > from) {
            const std::size_t offset = from - start, count = to - from;
            for (std::size_t s = 0; s < stemCount; ++s) {
                for (std::size_t c = 0; c < channelCount; ++c)
                    for (std::size_t i = offset; i < offset + count; ++i)
                        sum[s][c][i] = weight[i] > 1.0e-8f ? sum[s][c][i] / weight[i] : 0.0f;
                if (!write(static_cast<Stem>(s), sum[s][0].data() + offset, sum[s][1].data() + offset, count))
                    return {Status::writeFailed, written};
            }
            written += count;
        }

        const auto shift = [](std::vector<float>& values) {
            std::copy(values.begin() + static_cast<std::ptrdiff_t>(chunkStep), values.end(), values.begin());
            std::fill(values.end() - static_cast<std::ptrdiff_t>(chunkStep), values.end(), 0.0f);
        };
        for (auto& stem : sum)
            for (auto& channel : stem) shift(channel);
        shift(weight);
        if (progress) progress(static_cast<double>(index + 1) / static_cast<double>(layout.chunks));
    }
    return {Status::complete, written};
}

} // namespace alien::stem_separation
