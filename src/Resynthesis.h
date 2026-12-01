#pragma once
// Additive resynthesis analysis (T2-01): finds the pitch of a sample around a position, then measures how loud each
// harmonic of that pitch is, so the Channel Rack can play the sound back as a sum of sine waves at any note. Runs
// off the audio thread (a worker), allocating as it likes; the audio thread only plays the result.
#include "SessionAudioClip.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace alien::resynthesis {

inline constexpr int maxPartials = 32;
// The pitches looked for: a low bass string to a high whistle.
inline constexpr double lowestPitch = 40.0, highestPitch = 2000.0;

struct Analysis {
    double fundamental{};                       // Hz; 0 when no clear pitch was found
    std::array<float, maxPartials> partials{};  // the amplitude of harmonic k + 1 (1 is full scale)
    bool found() const noexcept { return fundamental > 0.0; }
};

// The period of `x` (frames `start` onwards) by the cumulative mean normalised difference of YIN (de Cheveigne and
// Kawahara): the first dip below a threshold, refined between frames. 0 when nothing periodic is there.
inline double findPeriod(const float* x, std::size_t frames, std::size_t start, int minLag, int maxLag, int span) {
    if (minLag < 2 || maxLag <= minLag || span <= 0 || start + static_cast<std::size_t>(span + maxLag) + 1 > frames) return 0.0;
    std::vector<double> d(static_cast<std::size_t>(maxLag) + 2, 0.0);
    double energy = 0.0;
    for (int j = 0; j < span; ++j) energy += static_cast<double>(x[start + static_cast<std::size_t>(j)]) * x[start + static_cast<std::size_t>(j)];
    if (energy / span < 1e-8) return 0.0;   // silence (below -80 dBFS) has no pitch
    double running = 0.0;
    std::vector<double> cmnd(d.size(), 1.0);
    for (int tau = 1; tau <= maxLag + 1; ++tau) {
        double sum = 0.0;
        const float* a = x + start;
        const float* b = a + tau;
        for (int j = 0; j < span; ++j) { const double e = static_cast<double>(a[j]) - b[j]; sum += e * e; }
        d[static_cast<std::size_t>(tau)] = sum;
        running += sum;
        cmnd[static_cast<std::size_t>(tau)] = running > 0.0 ? sum * tau / running : 1.0;
    }
    int best = -1;
    for (int tau = minLag; tau <= maxLag; ++tau) {
        if (cmnd[static_cast<std::size_t>(tau)] < 0.15) {
            while (tau + 1 <= maxLag && cmnd[static_cast<std::size_t>(tau + 1)] < cmnd[static_cast<std::size_t>(tau)]) ++tau;
            best = tau; break;
        }
    }
    if (best < 0) {   // no clear dip: the deepest one, if it is deep enough
        int deepest = minLag;
        for (int tau = minLag; tau <= maxLag; ++tau) if (cmnd[static_cast<std::size_t>(tau)] < cmnd[static_cast<std::size_t>(deepest)]) deepest = tau;
        if (cmnd[static_cast<std::size_t>(deepest)] > 0.3) return 0.0;
        best = deepest;
    }
    // A parabola through the dip and its neighbours places it between frames.
    const double y0 = cmnd[static_cast<std::size_t>(best - 1)], y1 = cmnd[static_cast<std::size_t>(best)], y2 = cmnd[static_cast<std::size_t>(best + 1)];
    const double bend = y0 - 2.0 * y1 + y2;
    const double shift = bend > 0.0 ? std::clamp(0.5 * (y0 - y2) / bend, -0.5, 0.5) : 0.0;
    return best + shift;
}

// Analyses `frames` frames of mono audio at `sampleRate` around frame `centre`.
inline Analysis analyse(const float* x, std::size_t frames, double sampleRate, std::size_t centre) {
    Analysis result;
    if (x == nullptr || !(sampleRate > 0.0) || frames < 1024) return result;
    const int minLag = std::max(2, static_cast<int>(std::floor(sampleRate / highestPitch)));
    int maxLag = static_cast<int>(std::ceil(sampleRate / lowestPitch));
    int span = std::max(1024, maxLag);
    // A short sample searches what fits: half of it for the lag, half to compare.
    if (static_cast<std::size_t>(span + maxLag) + 2 > frames) { maxLag = static_cast<int>(frames / 2) - 2; span = maxLag; }
    if (maxLag <= minLag) return result;
    centre = std::min(centre, frames - 1);
    const auto pitchWindow = static_cast<std::size_t>(span + maxLag) + 2;
    const auto pitchStart = std::min(frames - pitchWindow, centre > pitchWindow / 2 ? centre - pitchWindow / 2 : std::size_t{});
    const double period = findPeriod(x, frames, pitchStart, minLag, maxLag, span);
    if (!(period > 0.0)) return result;
    const double f0 = sampleRate / period;

    // Each harmonic's amplitude from a Hann-windowed projection onto it, over about eight periods (so neighbouring
    // harmonics leak little into each other), centred on the position.
    const auto length = std::min(frames, static_cast<std::size_t>(std::clamp(8.0 * period, 2048.0, 16384.0)));
    const auto start = std::min(frames - length, centre > length / 2 ? centre - length / 2 : std::size_t{});
    std::vector<double> window(length);
    double windowSum = 0.0;
    for (std::size_t n = 0; n < length; ++n) {
        window[n] = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * static_cast<double>(n) / static_cast<double>(length - 1));
        windowSum += window[n];
    }
    float loudest = 0.0f;
    for (int k = 0; k < maxPartials; ++k) {
        const double frequency = f0 * (k + 1);
        if (frequency >= 0.45 * sampleRate) break;
        const double step = 2.0 * 3.14159265358979323846 * frequency / sampleRate;
        double re = 0.0, im = 0.0;
        for (std::size_t n = 0; n < length; ++n) {
            const double v = window[n] * x[start + n];
            re += v * std::cos(step * static_cast<double>(n));
            im -= v * std::sin(step * static_cast<double>(n));
        }
        const auto amplitude = static_cast<float>(std::min(1.0, 2.0 * std::sqrt(re * re + im * im) / windowSum));
        result.partials[static_cast<std::size_t>(k)] = amplitude;
        loudest = std::max(loudest, amplitude);
    }
    if (loudest < 1e-4f) return {};   // nothing to play
    for (auto& a : result.partials) if (a < loudest * 1e-3f) a = 0.0f;   // below -60 dB of the loudest: dropped
    result.fundamental = f0;
    return result;
}

// A decoded sample (or slice), both sides mixed, analysed at `position` (0 its start, 1 its end).
inline Analysis analyse(const SessionAudioClip& clip, double position) {
    if (clip.streamed() || clip.frames == 0 || !std::isfinite(position)) return {};
    std::vector<float> mono(clip.frames);
    for (std::size_t i = 0; i < clip.frames; ++i)
        mono[i] = clip.channels == 2 ? 0.5f * (clip.sampleAt(0, i) + clip.sampleAt(1, i)) : clip.sampleAt(0, i);
    const auto centre = static_cast<std::size_t>(std::clamp(position, 0.0, 1.0) * static_cast<double>(clip.frames - 1));
    return analyse(mono.data(), mono.size(), clip.sampleRate, centre);
}

} // namespace alien::resynthesis
