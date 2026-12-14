#pragma once

#include <algorithm>
#include <cmath>

namespace alien::dsp {

enum class SaturationCurve { soft, warm, hard };

// The three curves, each with a small-signal gain of exactly 1 so Drive alone sets how hard
// the signal is pushed. Soft: tanh. Warm: tanh with a bias (even harmonics, like a tube
// stage), re-centred so silence stays silent. Hard: a clip at +/-1.
inline double saturate(SaturationCurve curve, double x) noexcept {
    switch (curve) {
        case SaturationCurve::soft: return std::tanh(x);
        case SaturationCurve::warm: {
            // tanh(bias) and its slope there, written out so nothing is initialised on the audio thread.
            constexpr double bias = 0.3, offset = 0.2913126124515909, slope = 0.9151369618266292;
            return (std::tanh(x + bias) - offset) / slope;
        }
        default: return std::clamp(x, -1.0, 1.0);
    }
}

inline double quantizeBipolar(double sample, double scale) noexcept {
    return std::clamp(std::round(sample * scale), -scale, scale - 1) / scale;
}

} // namespace alien::dsp
