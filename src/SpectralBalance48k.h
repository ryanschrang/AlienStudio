#pragma once

#include "StockDsp.h"
#include <array>
#include <cmath>
#include <optional>

namespace alien {
// Offline tonal balance of a stereo render (T2-03, FINISH-02): how much energy the mix has in four broad bands, each
// per octave, so a band that is wider does not look louder. The mid band (500 Hz to 4 kHz) is the reference, at 0 dB.
// The bands are split by fourth-order Linkwitz-Riley filters (two cascaded second-order Butterworth sections) on the
// mid (L+R)/2 signal; the low band also starts at 20 Hz. Such a crossover passes, on a spectrum flat per octave, as
// much energy as a brick wall about 0.36 octave inside each edge, so each band's width is counted that much narrower.
// A tone reads as the band it is in; pink noise reads as about 0 dB in every band.
class SpectralBalance48k {
public:
    enum Band { low, lowMid, mid, high, count };
    static constexpr std::array<double, count> edgesBelow{20, 120, 500, 4000}, edgesAbove{120, 500, 4000, 24000};

    // P0-04: also at the rate of a Song exported at 44.1, 88.2 or 96 kHz; the bands stay the same.
    explicit SpectralBalance48k(double rate = 48000.0) {
        constexpr double q = 0.7071067811865476;
        using dsp::FilterMode;
        for (int b = 0; b < count; ++b) {
            auto& f = filters[static_cast<std::size_t>(b)];
            f.highPass = dsp::designFilter(FilterMode::highPass, edgesBelow[static_cast<std::size_t>(b)], q, rate);
            if (b < high) f.lowPass = dsp::designFilter(FilterMode::lowPass, edgesAbove[static_cast<std::size_t>(b)], q, rate);
            f.hasHighPass = true; f.hasLowPass = b < high;
        }
    }
    void push(double left, double right) noexcept {
        const double x = 0.5 * (left + right);
        for (auto& f : filters) {
            double y = x;
            if (f.hasHighPass) y = f.state[1].process(f.highPass, f.state[0].process(f.highPass, y));
            if (f.hasLowPass) y = f.state[3].process(f.lowPass, f.state[2].process(f.lowPass, y));
            f.energy += y * y;
        }
        ++frames;
    }
    // Each band's energy per octave in dB, relative to the mid band. Nothing for a silent render.
    std::optional<std::array<double, count>> levels() const noexcept {
        const double reference = perOctave(mid);
        if (frames == 0 || !(reference > 1e-20)) return std::nullopt;
        std::array<double, count> result{};
        for (int b = 0; b < count; ++b) result[static_cast<std::size_t>(b)] = 10.0 * std::log10(std::max(perOctave(static_cast<Band>(b)), 1e-20) / reference);
        return result;
    }

private:
    struct Filter {
        dsp::BiquadCoefficients highPass, lowPass;
        bool hasHighPass{}, hasLowPass{};
        std::array<dsp::BiquadState, 4> state{};
        double energy{};
    };
    double perOctave(Band b) const noexcept {
        const auto i = static_cast<std::size_t>(b);
        // A Linkwitz-Riley pair loses 1/(2 ln 2) = 0.72 octave of a flat-per-octave spectrum at
        // its crossover, half on each side.
        constexpr double perEdge = 0.5 / (2.0 * 0.6931471805599453);
        const double edges = b == high ? 1.0 : 2.0;
        return filters[i].energy / (std::log2(edgesAbove[i] / edgesBelow[i]) - perEdge * edges);
    }
    std::array<Filter, count> filters{};
    std::int64_t frames{};
};
} // namespace alien
