#pragma once
// REQ-20 slice 2: profile denoise. The user names a quiet stretch of a clip (only the noise); the average spectrum of that
// stretch is the noise profile, and the whole clip is rendered offline with that profile subtracted, frame by frame, keeping
// each frame's phase (spectral subtraction with a floor, so a bin is turned down and never silenced). The result is a new clip
// of the same rate, channels and length. No model and no network; offline first, as the plan says.
// Message thread or a worker: it allocates.
#include "SessionAudioClip.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <new>
#include <vector>

namespace alien::denoise {

inline constexpr std::size_t frameSize = 2048, hopSize = frameSize / 4;
inline constexpr std::size_t minProfileFrames = 4;   // the noise stretch must hold at least this many frames
inline constexpr double maxSeconds = 120.0;
inline constexpr double floorGain = 0.1;   // a bin is never turned down by more than 20 dB

// In-place radix-2 FFT of a power-of-two length.
inline void fft(std::vector<std::complex<double>>& x, bool inverse) {
    const std::size_t n = x.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double angle = 2.0 * 3.141592653589793 / static_cast<double>(len) * (inverse ? 1.0 : -1.0);
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto u = x[i + k], v = x[i + k + len / 2] * w;
                x[i + k] = u + v; x[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
    if (inverse) for (auto& v : x) v /= static_cast<double>(n);
}

inline const std::vector<double>& hann() {
    static const std::vector<double> window = [] {
        std::vector<double> w(frameSize);
        for (std::size_t i = 0; i < frameSize; ++i) w[i] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * static_cast<double>(i) / static_cast<double>(frameSize));
        return w;
    }();
    return window;
}

// The average magnitude per bin (0 to frameSize/2) of one channel between two frames of the clip, or empty when the stretch
// is too short to hold minProfileFrames frames.
inline std::vector<double> noiseProfile(const SessionAudioClip& clip, int channel, std::size_t from, std::size_t to) {
    std::vector<double> profile;
    to = std::min(to, clip.frames);
    if (to <= from || to - from < frameSize + (minProfileFrames - 1) * hopSize) return profile;
    profile.assign(frameSize / 2 + 1, 0.0);
    std::vector<std::complex<double>> bins(frameSize);
    std::size_t frames = 0;
    for (std::size_t at = from; at + frameSize <= to; at += hopSize, ++frames) {
        for (std::size_t i = 0; i < frameSize; ++i) bins[i] = {clip.sampleAt(channel, at + i) * hann()[i], 0.0};
        fft(bins, false);
        for (std::size_t k = 0; k <= frameSize / 2; ++k) profile[k] += std::abs(bins[k]);
    }
    for (auto& v : profile) v /= static_cast<double>(frames);
    return profile;
}

// `amount` 0 to 1: how much more than the average noise is taken away (1 to 2.5 times the profile).
inline void denoiseChannel(const SessionAudioClip& clip, int channel, const std::vector<double>& profile, double amount, std::vector<float>& out) {
    const std::size_t n = clip.frames;
    const double over = 1.0 + 1.5 * std::clamp(amount, 0.0, 1.0);
    const auto padded = n + frameSize;   // a frame of silence before and after, so every sample is covered by four frames
    std::vector<double> sum(padded, 0.0), weight(padded, 0.0);
    std::vector<std::complex<double>> bins(frameSize);
    for (std::size_t at = 0; at < padded; at += hopSize) {
        if (at + frameSize > padded) break;
        for (std::size_t i = 0; i < frameSize; ++i) {
            const auto src = at + i;
            const double s = src >= frameSize / 2 && src - frameSize / 2 < n ? clip.sampleAt(channel, src - frameSize / 2) : 0.0;
            bins[i] = {s * hann()[i], 0.0};
        }
        fft(bins, false);
        for (std::size_t k = 0; k <= frameSize / 2; ++k) {
            const double mag = std::abs(bins[k]);
            const double kept = mag > 0.0 ? std::max(mag - over * profile[k], floorGain * mag) / mag : 1.0;
            bins[k] *= kept;
            if (k > 0 && k < frameSize / 2) bins[frameSize - k] = std::conj(bins[k]);
        }
        fft(bins, true);
        for (std::size_t i = 0; i < frameSize; ++i) {
            sum[at + i] += bins[i].real() * hann()[i];
            weight[at + i] += hann()[i] * hann()[i];
        }
    }
    out.assign(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i) {
        const auto p = i + frameSize / 2;
        out[i] = weight[p] > 1e-9 ? static_cast<float>(sum[p] / weight[p]) : 0.0f;
    }
}

// The clip with the noise of frames [noiseFrom, noiseTo) taken out. Empty when the clip cannot be read, is longer than
// maxSeconds, or the stretch is too short (about 75 ms at 48 kHz is the least).
inline std::shared_ptr<SessionAudioClip> renderClip(const SessionAudioClip& input, std::size_t noiseFrom, std::size_t noiseTo, double amount) try {
    if (input.streamed() || input.keyZones || input.frames == 0 || !(input.sampleRate > 0.0)) return {};
    if (static_cast<double>(input.frames) / input.sampleRate > maxSeconds) return {};
    auto out = std::make_shared<SessionAudioClip>();
    out->sampleRate = input.sampleRate; out->channels = input.channels; out->frames = input.frames;
    for (int channel = 0; channel < input.channels; ++channel) {
        const auto profile = noiseProfile(input, channel, noiseFrom, noiseTo);
        if (profile.empty()) return {};
        denoiseChannel(input, channel, profile, amount, channel == 0 ? out->left : out->right);
    }
    out->buildWaveform();
    return out;
} catch (const std::bad_alloc&) { return {}; }

} // namespace alien::denoise
