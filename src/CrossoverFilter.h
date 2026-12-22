#pragma once
// PARITY-37: Linkwitz-Riley (4th order) band splitting for a rack's frequency-split parallel chains. Std-only, no
// allocation: a BandSplitter is fixed-size state. It splits a stereo block into 2 to 4 bands whose sum has a flat
// magnitude (the bands differ from the input only by an all-pass phase shift), with no latency.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace alien::crossover {

inline constexpr int maxBands = 4;
inline constexpr float minEdgeHz = 20.0f, maxEdgeHz = 20000.0f;

// One 2nd-order Butterworth section (Q = 1/sqrt 2), two channels.
struct Biquad {
    float b0{1}, b1{}, b2{}, a1{}, a2{};
    float z1[2]{}, z2[2]{};
    void design(bool high, double hz, double sampleRate) noexcept {
        const double nyquist = sampleRate * 0.45;
        hz = std::clamp(hz, 10.0, nyquist > 10.0 ? nyquist : 10.0);
        const double w = 6.283185307179586 * hz / sampleRate, c = std::cos(w), alpha = std::sin(w) / (2.0 * 0.7071067811865476);
        const double a0 = 1.0 + alpha;
        const double lowB0 = (1.0 - c) * 0.5, highB0 = (1.0 + c) * 0.5;
        b0 = static_cast<float>((high ? highB0 : lowB0) / a0);
        b1 = static_cast<float>((high ? -(1.0 + c) : (1.0 - c)) / a0);
        b2 = b0;
        a1 = static_cast<float>(-2.0 * c / a0);
        a2 = static_cast<float>((1.0 - alpha) / a0);
    }
    float tick(int ch, float x) noexcept {
        const float y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return y;
    }
    void clear() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0f; }
};

// One Linkwitz-Riley split: low and high outputs; low + high is an all-pass of the input.
class Crossover {
public:
    void set(double hz, double sampleRate) noexcept {
        if (hz == designedHz && sampleRate == designedRate) return;
        designedHz = hz; designedRate = sampleRate;
        for (auto& f : lp) f.design(false, hz, sampleRate);
        for (auto& f : hp) f.design(true, hz, sampleRate);
    }
    void tick(int ch, float x, float& low, float& high) noexcept {
        low = lp[1].tick(ch, lp[0].tick(ch, x));
        high = hp[1].tick(ch, hp[0].tick(ch, x));
    }
    float allpass(int ch, float x) noexcept { float lo, hi; tick(ch, x, lo, hi); return lo + hi; }
    void clear() noexcept { for (auto& f : lp) f.clear(); for (auto& f : hp) f.clear(); }
private:
    std::array<Biquad, 2> lp, hp;
    double designedHz{-1.0}, designedRate{-1.0};
};

// 2 to 4 bands from bands - 1 ascending edges. Band k, below the highest edge, is run through an all-pass at each
// later edge, so every band has gone through the same phase shift and the bands add back to a flat magnitude.
class BandSplitter {
public:
    void setup(int bandCount, const float* edgesHz, double sampleRate) noexcept {
        bandCount = std::clamp(bandCount, 2, maxBands);
        if (bandCount != bands) { for (auto& x : split) x.clear(); for (auto& row : comp) for (auto& x : row) x.clear(); }
        bands = bandCount;
        for (int j = 0; j < bands - 1; ++j) {
            split[static_cast<std::size_t>(j)].set(edgesHz[j], sampleRate);
            for (int k = 0; k < j; ++k) comp[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)].set(edgesHz[j], sampleRate);
        }
    }
    // inL/inR in; outL[b]/outR[b] out, for b < bands. The outputs must not alias the inputs.
    void process(const float* inL, const float* inR, int samples, float* const* outL, float* const* outR) noexcept {
        const float* in[2]{inL, inR};
        float* const* out[2]{outL, outR};
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < samples; ++i) {
                float band[maxBands]{};
                float rest = in[ch][i];
                for (int j = 0; j < bands - 1; ++j) { float lo, hi; split[static_cast<std::size_t>(j)].tick(ch, rest, lo, hi); band[j] = lo; rest = hi; }
                band[bands - 1] = rest;
                for (int k = 0; k < bands - 2; ++k)
                    for (int j = k + 1; j < bands - 1; ++j) band[k] = comp[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)].allpass(ch, band[k]);
                for (int b = 0; b < bands; ++b) out[ch][b][i] = band[b];
            }
    }
    int bandCount() const noexcept { return bands; }
private:
    int bands{2};
    std::array<Crossover, maxBands - 1> split;
    std::array<std::array<Crossover, maxBands - 1>, maxBands - 2> comp;
};

}  // namespace alien::crossover
