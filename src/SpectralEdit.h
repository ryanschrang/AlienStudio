#pragma once
// PARITY-39: spectral editing for the audio clip editor, in the manner of Edison's spectral tools. apply() lowers or
// removes one time and frequency box of one channel; analyse() is the spectrogram the box is drawn on.
//
// - Short-time Fourier transform: 2048-sample periodic Hann frames every 512 samples (juce::dsp::FFT).
// - Only the change is resynthesised and added to the input, so audio that no frame of the box reaches is left exactly
//   as it was, bit for bit, and a gain of 1 changes nothing.
// - A frame belongs to the box when its centre does; the overlap of the frames eases the box in and out over about a
//   quarter of a frame. A box that reaches the start or end of the audio takes the frames hanging over it too. In
//   frequency the box eases out over one bin beyond each edge.
//
// Message thread or a worker: it allocates.
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace alien::spectral {

inline constexpr int order = 11, size = 1 << order, hop = size / 4, bins = size / 2 + 1;

namespace detail {
inline std::vector<float> window() {
    std::vector<float> w(size);
    for (int i = 0; i < size; ++i) w[static_cast<std::size_t>(i)] = 0.5f - 0.5f * static_cast<float>(std::cos(2.0 * 3.14159265358979323846 * i / size));
    return w;
}
} // namespace detail

// Scales the box [start, end) samples by [lowHz, highHz] by `gain` (0 removes it, at most 1). False, with x unchanged,
// for a box that is empty or outside the audio.
inline bool apply(std::vector<float>& x, double sampleRate, std::size_t start, std::size_t end, double lowHz, double highHz, double gain) {
    if (start >= end || end > x.size() || !(sampleRate > 0.0) || !(lowHz >= 0.0) || !(highHz > lowHz) || !(gain >= 0.0 && gain <= 1.0)) return false;
    if (gain == 1.0) return true;
    const double binHz = sampleRate / size;
    std::vector<float> weight(static_cast<std::size_t>(bins));
    for (int k = 0; k < bins; ++k) {
        const double hz = k * binHz, outside = std::max(lowHz - hz, hz - highHz) / binHz;
        weight[static_cast<std::size_t>(k)] = static_cast<float>((gain - 1.0) * std::clamp(1.0 - outside, 0.0, 1.0));
    }
    const auto w = detail::window();
    const juce::dsp::FFT fft(order);
    std::vector<float> frame(2 * size), delta(x.size(), 0.0f);
    const auto length = static_cast<long long>(x.size()), from = static_cast<long long>(start), to = static_cast<long long>(end);
    float squares = 0.0f;   // what the squared windows add to at every sample
    for (int i = 0; i < size; i += hop) squares += w[static_cast<std::size_t>(i)] * w[static_cast<std::size_t>(i)];
    for (long long at = hop - size; at < length; at += hop) {
        const auto centre = at + size / 2;
        if ((centre < from && start > 0) || (centre >= to && end < x.size())) continue;
        std::fill(frame.begin(), frame.end(), 0.0f);
        for (int i = 0; i < size; ++i)
            if (at + i >= 0 && at + i < length) frame[static_cast<std::size_t>(i)] = w[static_cast<std::size_t>(i)] * x[static_cast<std::size_t>(at + i)];
        fft.performRealOnlyForwardTransform(frame.data());
        // The change only: each bin times (gain - 1) inside the box, its mirror the same.
        for (int k = 0; k < size; ++k) {
            const float by = weight[static_cast<std::size_t>(k < bins ? k : size - k)];
            frame[static_cast<std::size_t>(2 * k)] *= by; frame[static_cast<std::size_t>(2 * k + 1)] *= by;
        }
        fft.performRealOnlyInverseTransform(frame.data());
        for (int i = 0; i < size; ++i)
            if (at + i >= 0 && at + i < length) delta[static_cast<std::size_t>(at + i)] += w[static_cast<std::size_t>(i)] * frame[static_cast<std::size_t>(i)] / squares;
    }
    for (std::size_t i = 0; i < x.size(); ++i) if (delta[i] != 0.0f) x[i] += delta[i];
    return true;
}

// `db` holds `columns` columns of `bins` values each, lowest frequency first; 0 dB is a full-scale sine.
struct Picture { int columns{}; std::vector<float> db; };

// The spectrum of the mid signal at the middle of each of `columns` equal slices of [from, to). `right` is empty for mono.
inline Picture analyse(const std::vector<float>& left, const std::vector<float>& right, std::size_t from, std::size_t to, int columns) {
    if (columns <= 0 || from >= to || to > left.size() || (!right.empty() && right.size() != left.size())) return {};
    Picture out;
    out.columns = columns;
    out.db.resize(static_cast<std::size_t>(columns) * bins);
    const auto w = detail::window();
    const juce::dsp::FFT fft(order);
    std::vector<float> frame(2 * size);
    const auto length = static_cast<long long>(left.size());
    for (int c = 0; c < columns; ++c) {
        const auto centre = static_cast<long long>(static_cast<double>(from) + (c + 0.5) * static_cast<double>(to - from) / columns);
        std::fill(frame.begin(), frame.end(), 0.0f);
        for (int i = 0; i < size; ++i) {
            const auto at = centre - size / 2 + i;
            if (at < 0 || at >= length) continue;
            const auto n = static_cast<std::size_t>(at);
            frame[static_cast<std::size_t>(i)] = w[static_cast<std::size_t>(i)] * (right.empty() ? left[n] : 0.5f * (left[n] + right[n]));
        }
        fft.performRealOnlyForwardTransform(frame.data());
        for (int k = 0; k < bins; ++k) {
            const float re = frame[static_cast<std::size_t>(2 * k)], im = frame[static_cast<std::size_t>(2 * k + 1)];
            out.db[static_cast<std::size_t>(c) * bins + static_cast<std::size_t>(k)] = 20.0f * std::log10(std::sqrt(re * re + im * im) / (size / 4) + 1.0e-7f);
        }
    }
    return out;
}

} // namespace alien::spectral
