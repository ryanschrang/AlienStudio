#pragma once
// DJ-04: one channel strip's tone controls: a 3-band EQ with kill switches and a one-knob filter. Plain C++ (no JUCE).
// process() allocates nothing and takes no lock, so it can run on the audio thread.
//
// The EQ splits the signal at 200 Hz and 2.2 kHz with Linkwitz-Riley (LR8, two cascaded 4th-order Butterworth filters: steep enough for the kills to mean it) crossovers. The low band also passes an
// all-pass copy of the upper crossover, so the three bands line up in phase and add back to a flat response. With
// every band at 0 dB the strip is bypassed outright, so the audio is bit for bit what went in. The filter is a resonant low-pass for negative
// settings and high-pass for positive ones, with a dead zone around the middle where it is off.
#include <algorithm>
#include <array>
#include <cmath>

namespace alien::dj {

class Biquad {
public:
    // RBJ low-pass or high-pass. Q 0.7071 is Butterworth.
    void design(bool highPass, double sampleRate, double frequency, double q) noexcept {
        const double w = 2.0 * 3.14159265358979323846 * std::min(frequency, sampleRate * 0.45) / sampleRate;
        const double cw = std::cos(w), alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
        const double b = highPass ? (1.0 + cw) / 2.0 : (1.0 - cw) / 2.0;
        b0 = static_cast<float>(b / a0);
        b1 = static_cast<float>((highPass ? -(1.0 + cw) : (1.0 - cw)) / a0);
        b2 = b0;
        a1 = static_cast<float>(-2.0 * cw / a0);
        a2 = static_cast<float>((1.0 - alpha) / a0);
    }
    void reset() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0f; }
    float process(int channel, float x) noexcept {
        const float y = b0 * x + z1[channel];
        z1[channel] = b1 * x - a1 * y + z2[channel];
        z2[channel] = b2 * x - a2 * y;
        return y;
    }
    void flushDenormals() noexcept {
        for (auto* z : {&z1[0], &z1[1], &z2[0], &z2[1]}) if (std::abs(*z) < 1.0e-20f) *z = 0.0f;
    }
private:
    float b0{1.0f}, b1{}, b2{}, a1{}, a2{};
    float z1[2]{}, z2[2]{};
};

class ChannelStrip {
public:
    static constexpr double lowCrossover = 200.0, highCrossover = 2200.0;
    static constexpr float minDb = -26.0f, maxDb = 6.0f;

    void prepare(double sampleRate) {
        rate = sampleRate;
        // A 4th-order Butterworth is two sections with these Q; doing it twice gives an 8th-order Linkwitz-Riley.
        static constexpr double q[sections] = {0.54119610, 1.30656296, 0.54119610, 1.30656296};
        for (std::size_t i = 0; i < sections; ++i) {
            lowLp[i].design(false, rate, lowCrossover, q[i]);  lowHp[i].design(true, rate, lowCrossover, q[i]);
            highLp[i].design(false, rate, highCrossover, q[i]); highHp[i].design(true, rate, highCrossover, q[i]);
            alignLp[i].design(false, rate, highCrossover, q[i]); alignHp[i].design(true, rate, highCrossover, q[i]);
        }
        for (auto* group : {&lowLp, &lowHp, &highLp, &highHp, &alignLp, &alignHp}) for (auto& b : *group) b.reset();
        filter.reset();
        filterActive = false;
        std::fill(std::begin(current), std::end(current), 1.0f);
    }

    void setBandDb(int band, double db) noexcept { if (band >= 0 && band < 3) dB[band] = static_cast<float>(std::clamp(db, static_cast<double>(minDb), static_cast<double>(maxDb))); }
    void setKill(int band, bool on) noexcept { if (band >= 0 && band < 3) kill[band] = on; }
    // -1 is a low-pass at its lowest, 0 off, +1 a high-pass at its highest.
    void setFilter(double v) noexcept { filterValue = static_cast<float>(std::clamp(v, -1.0, 1.0)); }
    float bandDb(int band) const noexcept { return dB[band]; }
    bool killed(int band) const noexcept { return kill[band]; }
    float filterAmount() const noexcept { return filterValue; }

    // Processes n frames in place.
    void process(float* l, float* r, int n) noexcept {
        float target[3];
        bool flat = true;
        for (int b = 0; b < 3; ++b) {
            target[b] = kill[b] ? 0.0f : std::pow(10.0f, dB[b] / 20.0f);
            if (target[b] != 1.0f || current[b] != 1.0f) flat = false;
        }
        const bool wantFilter = std::abs(filterValue) >= deadZone;
        if (wantFilter) {
            if (filterValue != designedFor) {
                const bool high = filterValue > 0.0f;
                const double amount = std::abs(filterValue);
                // Low-pass from 20 kHz down to 80 Hz, high-pass from 20 Hz up to 6 kHz, both on a log scale.
                const double hz = high ? 20.0 * std::pow(300.0, amount) : 20000.0 * std::pow(0.004, amount);
                if (!filterActive || high != designedHigh) filter.reset();
                filter.design(high, rate, hz, 0.9);
                designedFor = filterValue; designedHigh = high;
            }
            filterActive = true;
        } else if (filterActive) {
            filterActive = false; filter.reset(); designedFor = 2.0f;
        }
        const float step[3] = {(target[0] - current[0]) / static_cast<float>(n), (target[1] - current[1]) / static_cast<float>(n),
                               (target[2] - current[2]) / static_cast<float>(n)};
        float gain[3] = {current[0], current[1], current[2]};
        for (int i = 0; i < n; ++i) {
            for (int c = 0; c < 2; ++c) {
                float* p = c == 0 ? l : r;
                const float x = p[i];
                const float low0 = run(lowLp, c, x);
                const float rest = run(lowHp, c, x);
                const float mid = run(highLp, c, rest);
                const float high = run(highHp, c, rest);
                const float low = run(alignLp, c, low0) + run(alignHp, c, low0);
                if (!flat) {
                    const float g0 = gain[0] + step[0] * static_cast<float>(i + 1), g1 = gain[1] + step[1] * static_cast<float>(i + 1),
                                g2 = gain[2] + step[2] * static_cast<float>(i + 1);
                    p[i] = low * g0 + mid * g1 + high * g2;
                }
                if (filterActive) p[i] = filter.process(c, p[i]);
            }
        }
        for (int b = 0; b < 3; ++b) current[b] = target[b];
        for (auto* group : {&lowLp, &lowHp, &highLp, &highHp, &alignLp, &alignHp}) for (auto& b : *group) b.flushDenormals();
        filter.flushDenormals();
    }

private:
    static constexpr float deadZone = 0.02f;
    double rate{48000.0};
    static constexpr std::size_t sections = 4;
    using Chain = std::array<Biquad, sections>;
    static float run(Chain& chain, int channel, float x) noexcept {
        for (auto& b : chain) x = b.process(channel, x);
        return x;
    }
    Chain lowLp, lowHp, highLp, highHp, alignLp, alignHp;
    Biquad filter;
    float dB[3]{0.0f, 0.0f, 0.0f};
    bool kill[3]{false, false, false};
    float current[3]{1.0f, 1.0f, 1.0f};
    float filterValue{}, designedFor{2.0f};
    bool filterActive{}, designedHigh{};
};

}  // namespace alien::dj
