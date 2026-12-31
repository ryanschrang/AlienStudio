#pragma once
// DSP kernels for Alien Studio's stock effects. Header-only and free of JUCE so
// the maths can be tested exactly. Nothing here allocates after prepare(); every
// process() call is real-time safe (no locks, no I/O, no heap use).
#include "StockSampleDsp.h"
#include "TruePeak48k.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace alien::dsp {

inline constexpr double pi = 3.14159265358979323846;

inline double dbToGain(double db) noexcept { return std::pow(10.0, db / 20.0); }
inline double gainToDb(double gain) noexcept { return 20.0 * std::log10(std::max(gain, 1.0e-9)); }
inline bool finite(float x) noexcept { return x - x == 0.0f; } // false for NaN and +/-infinity

// One-pole smoother for control values, advanced a block at a time. After a
// block it snaps to the target when it is closer than any audible step, so a
// settled control is exactly its target (no denormal tail, exact pass-through).
class Smoother {
public:
    void configure(double sampleRate, double milliseconds) noexcept {
        perSample = 1.0 - std::exp(-1.0 / (std::max(milliseconds, 0.01) * 0.001 * sampleRate));
    }
    void reset(double v) noexcept { current = target = v; }
    void setTarget(double v) noexcept { target = v; }
    double advance(int samples) noexcept {
        current = target + (current - target) * std::pow(1.0 - perSample, samples);
        if (std::abs(current - target) < 1.0e-9 * (1.0 + std::abs(target))) current = target;
        return current;
    }
    double value() const noexcept { return current; }
    bool settled() const noexcept { return current == target; }
private:
    double perSample{0.01}, current{}, target{};
};

// ---- Equaliser --------------------------------------------------------------

enum class BiquadKind { lowShelf, peak, highShelf, bandpass };

struct BiquadCoefficients {
    double b0{1}, b1{}, b2{}, a1{}, a2{}; // normalised so a0 == 1
    bool operator==(const BiquadCoefficients&) const = default;
};

// RBJ audio-EQ-cookbook filters. A band with no gain is an exact identity.
inline BiquadCoefficients designBiquad(BiquadKind kind, double frequency, double gainDb, double q, double sampleRate) noexcept {
    if (kind == BiquadKind::bandpass) {
        const double f = std::clamp(frequency, 10.0, sampleRate * 0.45);
        const double w = 2.0 * pi * f / sampleRate, cw = std::cos(w), sw = std::sin(w);
        const double alpha = sw / (2.0 * std::max(q, 0.05));
        const double a0 = 1.0 + alpha;
        return {alpha / a0, 0.0, -alpha / a0, -2.0 * cw / a0, (1.0 - alpha) / a0};
    }
    if (gainDb == 0.0) return {};
    const double f = std::clamp(frequency, 10.0, sampleRate * 0.45);
    const double A = std::pow(10.0, gainDb / 40.0);
    const double w = 2.0 * pi * f / sampleRate, cw = std::cos(w), sw = std::sin(w);
    const double alpha = sw / (2.0 * std::max(q, 0.05));
    double b0, b1, b2, a0, a1, a2;
    switch (kind) {
        case BiquadKind::peak:
            b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
            break;
        case BiquadKind::lowShelf: {
            const double r = 2 * std::sqrt(A) * alpha;
            b0 = A * ((A + 1) - (A - 1) * cw + r); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - r);
            a0 = (A + 1) + (A - 1) * cw + r; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - r;
            break;
        }
        default: {
            const double r = 2 * std::sqrt(A) * alpha;
            b0 = A * ((A + 1) + (A - 1) * cw + r); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - r);
            a0 = (A + 1) - (A - 1) * cw + r; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - r;
            break;
        }
    }
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

// Magnitude of the filter at one frequency, in dB. Used by the editor's curve.
inline double biquadMagnitudeDb(const BiquadCoefficients& c, double frequency, double sampleRate) noexcept {
    const double w = 2.0 * pi * frequency / sampleRate;
    const double cw = std::cos(w), sw = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
    const double nr = c.b0 + c.b1 * cw + c.b2 * c2, ni = -(c.b1 * sw + c.b2 * s2);
    const double dr = 1 + c.a1 * cw + c.a2 * c2, di = -(c.a1 * sw + c.a2 * s2);
    const double num = nr * nr + ni * ni, den = dr * dr + di * di;
    return 10.0 * std::log10(std::max(num, 1.0e-30) / std::max(den, 1.0e-30));
}

struct BiquadState {
    double z1{}, z2{};
    double process(const BiquadCoefficients& c, double x) noexcept { // transposed direct form II
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return y;
    }
};

// Four bands (low shelf, two peaking bells, high shelf) plus an output trim.
class ParametricEq {
public:
    static constexpr int bandCount = 4, chunk = 32;
    static constexpr double shelfQ = 0.7071067811865476;
    static constexpr std::array<BiquadKind, 4> kinds{BiquadKind::lowShelf, BiquadKind::peak, BiquadKind::peak, BiquadKind::highShelf};
    struct Band { double frequency{1000}, gainDb{0}, q{1}; };
    struct Settings { std::array<Band, 4> band{}; double outputDb{0}; };

    void prepare(double sampleRate) noexcept {
        rate = sampleRate;
        for (auto& s : frequency) s.configure(rate, 25.0);
        for (auto& s : gain) s.configure(rate, 25.0);
        for (auto& s : quality) s.configure(rate, 25.0);
        output.configure(rate, 25.0);
        reset();
    }
    void reset() noexcept { for (auto& c : channels) for (auto& s : c) s = {}; snapNext = true; }

    // Where the response currently stands (smoothed), for drawing and tests.
    BiquadCoefficients coefficients(int band, const Settings& s) const noexcept {
        const auto& b = s.band[static_cast<std::size_t>(band)];
        return designBiquad(kinds[static_cast<std::size_t>(band)], b.frequency, b.gainDb, q(band, b), rate);
    }

    void process(float* left, float* right, int count, const Settings& settings) noexcept {
        if (snapNext) {
            for (int b = 0; b < bandCount; ++b) {
                const auto& band = settings.band[static_cast<std::size_t>(b)];
                frequency[b].reset(std::log(band.frequency)); gain[b].reset(band.gainDb); quality[b].reset(q(b, band));
            }
            output.reset(settings.outputDb);
            redesign(); snapNext = false;
        }
        for (int b = 0; b < bandCount; ++b) {
            const auto& band = settings.band[static_cast<std::size_t>(b)];
            frequency[b].setTarget(std::log(band.frequency)); gain[b].setTarget(band.gainDb); quality[b].setTarget(q(b, band));
        }
        output.setTarget(settings.outputDb);
        for (int done = 0; done < count;) {
            const int length = std::min(chunk, count - done);
            bool moved = false;
            for (int b = 0; b < bandCount; ++b) {
                moved = moved || !frequency[b].settled() || !gain[b].settled() || !quality[b].settled();
                frequency[b].advance(length); gain[b].advance(length); quality[b].advance(length);
            }
            if (moved) redesign();
            const double from = dbToGain(output.value());
            output.advance(length);
            const double to = dbToGain(output.value());
            for (int i = 0; i < length; ++i) {
                const double g = length > 1 ? from + (to - from) * (i + 1) / length : to;
                double x0 = left[done + i], x1 = right[done + i];
                for (int b = 0; b < bandCount; ++b) {
                    if (coeffs[b] == BiquadCoefficients{}) { // flat band: leave the signal untouched, keep no stale state
                        channels[0][static_cast<std::size_t>(b)] = {}; channels[1][static_cast<std::size_t>(b)] = {};
                        continue;
                    }
                    x0 = channels[0][static_cast<std::size_t>(b)].process(coeffs[b], x0);
                    x1 = channels[1][static_cast<std::size_t>(b)].process(coeffs[b], x1);
                }
                left[done + i] = static_cast<float>(x0 * g);
                right[done + i] = static_cast<float>(x1 * g);
            }
            done += length;
        }
    }

private:
    static double q(int band, const Band& b) noexcept { return kinds[static_cast<std::size_t>(band)] == BiquadKind::peak ? b.q : shelfQ; }
    void redesign() noexcept {
        for (int b = 0; b < bandCount; ++b)
            coeffs[b] = designBiquad(kinds[static_cast<std::size_t>(b)], std::exp(frequency[b].value()), gain[b].value(), quality[b].value(), rate);
    }
    double rate{44100};
    std::array<Smoother, 4> frequency, gain, quality;
    Smoother output;
    std::array<BiquadCoefficients, 4> coeffs{};
    std::array<std::array<BiquadState, 4>, 2> channels{};
    bool snapNext{true};
};

// ---- Filter -----------------------------------------------------------------

enum class FilterMode { lowPass, highPass, bandPass, notch };

// RBJ audio-EQ-cookbook low-pass, high-pass, band-pass (0 dB at the centre) and notch.
inline BiquadCoefficients designFilter(FilterMode mode, double frequency, double q, double sampleRate) noexcept {
    const double f = std::clamp(frequency, 10.0, sampleRate * 0.45);
    const double w = 2.0 * pi * f / sampleRate, cw = std::cos(w), sw = std::sin(w);
    const double alpha = sw / (2.0 * std::max(q, 0.05));
    double b0, b1, b2;
    switch (mode) {
        case FilterMode::lowPass: b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = b0; break;
        case FilterMode::highPass: b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = b0; break;
        case FilterMode::bandPass: b0 = alpha; b1 = 0; b2 = -alpha; break;
        default: b0 = 1; b1 = -2 * cw; b2 = 1; break;
    }
    const double a0 = 1 + alpha;
    return {b0 / a0, b1 / a0, b2 / a0, -2 * cw / a0, (1 - alpha) / a0};
}

// Resonant multimode filter: 12 dB/oct (one biquad) or 24 dB/oct (two in series), with a
// dry/wet mix and an output trim. At 24 dB/oct the first stage keeps the fourth-order
// Butterworth Q and the second carries the resonance, so the default resonance (0.707)
// is an exact Butterworth response at either slope. Cutoff and resonance glide; a mode
// or slope change fades the filtered signal out over 3 ms, switches with cleared state
// and fades back in, so switching never clicks.
class MultimodeFilter {
public:
    static constexpr int chunk = 32;
    static constexpr double butterworthQ = 0.7071067811865476, switchMs = 3.0;
    static constexpr std::array<double, 2> fourthOrderQ{0.5411961001461970, 1.3065629648763766};
    struct Settings {
        FilterMode mode{FilterMode::lowPass};
        bool steep{false};
        double frequency{1000}, resonance{butterworthQ}, mix{1}, outputDb{0};
    };

    // The Q of each stage for a resonance setting.
    static std::array<double, 2> stageQ(bool steep, double resonance) noexcept {
        const double r = std::max(resonance, 0.05);
        if (!steep) return {r, r};
        return {fourthOrderQ[0], fourthOrderQ[1] * r / butterworthQ};
    }
    // Response of the filtered path (before mix and output) at one frequency, in dB.
    static double responseDb(const Settings& s, double hz, double sampleRate) noexcept {
        const auto q = stageQ(s.steep, s.resonance);
        double db = biquadMagnitudeDb(designFilter(s.mode, s.frequency, q[0], sampleRate), hz, sampleRate);
        if (s.steep) db += biquadMagnitudeDb(designFilter(s.mode, s.frequency, q[1], sampleRate), hz, sampleRate);
        return db;
    }

    void prepare(double sampleRate) noexcept {
        rate = sampleRate;
        frequency.configure(rate, 25.0); resonance.configure(rate, 25.0); mix.configure(rate, 25.0); output.configure(rate, 25.0);
        fadeStep = 1.0 / std::max(1.0, switchMs * 0.001 * rate);
        reset();
    }
    void reset() noexcept { clearState(); snapNext = true; }
    // The mode and slope currently heard (they change only after the switching fade).
    FilterMode activeMode() const noexcept { return mode; }
    bool activeSteep() const noexcept { return steep; }

    void process(float* left, float* right, int count, const Settings& settings) noexcept {
        if (snapNext) {
            frequency.reset(std::log(clampedFrequency(settings.frequency))); resonance.reset(clampedResonance(settings.resonance));
            mix.reset(std::clamp(settings.mix, 0.0, 1.0)); output.reset(settings.outputDb);
            mode = settings.mode; steep = settings.steep; fade = 1.0;
            redesign(); snapNext = false;
        }
        frequency.setTarget(std::log(clampedFrequency(settings.frequency))); resonance.setTarget(clampedResonance(settings.resonance));
        mix.setTarget(std::clamp(settings.mix, 0.0, 1.0)); output.setTarget(settings.outputDb);
        for (int done = 0; done < count;) {
            const int length = std::min(chunk, count - done);
            const bool moved = !frequency.settled() || !resonance.settled();
            frequency.advance(length); resonance.advance(length);
            if (moved) redesign();
            const double mixFrom = mix.value(), gainFrom = dbToGain(output.value());
            mix.advance(length); output.advance(length);
            const double mixTo = mix.value(), gainTo = dbToGain(output.value());
            for (int i = 0; i < length; ++i) {
                if (mode != settings.mode || steep != settings.steep) {
                    fade -= fadeStep;
                    if (fade <= 0.0) { fade = 0.0; mode = settings.mode; steep = settings.steep; clearState(); redesign(); }
                } else if (fade < 1.0) {
                    fade = std::min(1.0, fade + fadeStep);
                }
                const double t = length > 1 ? static_cast<double>(i + 1) / length : 1.0;
                const double m = mixFrom + (mixTo - mixFrom) * t, g = gainFrom + (gainTo - gainFrom) * t;
                const double dryLeft = left[done + i], dryRight = right[done + i];
                double wetLeft = state[0][0].process(coeffs[0], dryLeft), wetRight = state[1][0].process(coeffs[0], dryRight);
                if (steep) { wetLeft = state[0][1].process(coeffs[1], wetLeft); wetRight = state[1][1].process(coeffs[1], wetRight); }
                left[done + i] = static_cast<float>((dryLeft * (1.0 - m) + wetLeft * m * fade) * g);
                right[done + i] = static_cast<float>((dryRight * (1.0 - m) + wetRight * m * fade) * g);
            }
            done += length;
        }
    }

private:
    double clampedFrequency(double hz) const noexcept { return std::clamp(hz, 10.0, rate * 0.45); }
    static double clampedResonance(double q) noexcept { return std::clamp(q, 0.1, 20.0); }
    void clearState() noexcept { for (auto& c : state) for (auto& s : c) s = {}; }
    void redesign() noexcept {
        const auto q = stageQ(steep, resonance.value());
        const double hz = std::exp(frequency.value());
        coeffs[0] = designFilter(mode, hz, q[0], rate);
        coeffs[1] = designFilter(mode, hz, q[1], rate);
    }
    double rate{44100}, fadeStep{0.01}, fade{1.0};
    Smoother frequency, resonance, mix, output;
    FilterMode mode{FilterMode::lowPass};
    bool steep{false}, snapNext{true};
    std::array<BiquadCoefficients, 2> coeffs{};
    std::array<std::array<BiquadState, 2>, 2> state{};
};

// How long a resonant filter keeps ringing after its input stops: the envelope of a
// two-pole resonance decays with time constant 2Q / w0, and falls 60 dB in ln(1000) of them.
inline double filterTailSeconds(double frequency, double resonance, bool steep) noexcept {
    const auto q = MultimodeFilter::stageQ(steep, resonance);
    const double w0 = 2.0 * pi * std::max(frequency, 10.0);
    return std::clamp(std::log(1000.0) * 2.0 * std::max(q[0], q[1]) / w0, 0.05, 5.0);
}

// ---- Compressor -------------------------------------------------------------

// Static curve (Giannoulis et al.): how many dB the level is pulled down.
inline double compressorReductionDb(double levelDb, double thresholdDb, double ratio, double kneeDb) noexcept {
    const double over = levelDb - thresholdDb, slope = 1.0 - 1.0 / std::max(ratio, 1.0);
    if (2.0 * over < -kneeDb) return 0.0;                                   // below the knee
    if (kneeDb > 0.0 && 2.0 * std::abs(over) <= kneeDb) {                    // inside the knee
        const double x = over + kneeDb * 0.5;
        return slope * x * x / (2.0 * kneeDb);
    }
    return over * slope;                                                     // above the knee
}

// Feed-forward, stereo-linked compressor. Level detection is a peak follower
// (instant attack, 10 ms fall) so steady tones read as their peak; attack and
// release then act on the gain reduction itself, in dB.
class Compressor {
public:
    struct Settings { double thresholdDb{-18}, ratio{4}, attackMs{10}, releaseMs{120}, kneeDb{6}, makeupDb{0}, mix{1}; };
    static constexpr double detectorFallMs = 10.0;

    void prepare(double sampleRate) noexcept {
        rate = sampleRate;
        fall = std::exp(-1.0 / (detectorFallMs * 0.001 * rate));
        reset();
    }
    void reset() noexcept { envelope = 0; reductionDb = 0; lastReduction = 0; }
    // Largest gain reduction applied during the last block, in dB (>= 0).
    double lastBlockReductionDb() const noexcept { return lastReduction; }

    // `keyLeft`/`keyRight`, when given, are what the detector listens to (a sidechain); the gain
    // reduction is still applied to left/right.
    void process(float* left, float* right, int count, const Settings& s,
                 const float* keyLeft = nullptr, const float* keyRight = nullptr) noexcept {
        const double attack = std::exp(-1.0 / (std::max(s.attackMs, 0.05) * 0.001 * rate));
        const double release = std::exp(-1.0 / (std::max(s.releaseMs, 0.5) * 0.001 * rate));
        const double mix = std::clamp(s.mix, 0.0, 1.0);
        double worst = 0;
        for (int i = 0; i < count; ++i) {
            const double l = left[i], r = right[i];
            double kl = keyLeft != nullptr ? static_cast<double>(keyLeft[i]) : l;
            double kr = keyRight != nullptr ? static_cast<double>(keyRight[i]) : r;
            if (!std::isfinite(kl)) kl = 0;   // a broken key must not poison the detector for good
            if (!std::isfinite(kr)) kr = 0;
            envelope = std::max(std::max(std::abs(kl), std::abs(kr)), envelope * fall);
            const double levelDb = envelope > 1.0e-6 ? gainToDb(envelope) : -120.0;
            const double wanted = compressorReductionDb(levelDb, s.thresholdDb, s.ratio, s.kneeDb);
            const double coefficient = wanted > reductionDb ? attack : release;
            reductionDb = coefficient * reductionDb + (1.0 - coefficient) * wanted;
            if (reductionDb < 1.0e-9) reductionDb = 0;
            worst = std::max(worst, reductionDb);
            const double gain = dbToGain(s.makeupDb - reductionDb);
            left[i] = static_cast<float>(l * (1.0 - mix) + l * gain * mix);
            right[i] = static_cast<float>(r * (1.0 - mix) + r * gain * mix);
        }
        lastReduction = worst;
    }

private:
    double rate{44100}, fall{0.99}, envelope{}, reductionDb{}, lastReduction{};
};

// Stereo-linked noise gate. It opens when its detector (a sidechain key, when given, otherwise its own
// input) rises to the threshold, stays open for the hold time once the level drops, and closes when the
// level is a few dB below the threshold, so a level hovering at the threshold does not chatter. Closed, it
// turns the sound down by `rangeDb` (-80 dB is as good as silent; a smaller range lets some through).
// Attack and release are how fast it opens and closes.
class Gate {
public:
    struct Settings { double thresholdDb{-40}, rangeDb{-80}, attackMs{1}, holdMs{50}, releaseMs{150}; };
    static constexpr double hysteresisDb = 4.0, detectorFallMs = 5.0;

    void prepare(double sampleRate) noexcept {
        rate = sampleRate;
        fall = std::exp(-1.0 / (detectorFallMs * 0.001 * rate));
        reset();
    }
    // Closed, as when nothing has played yet.
    void reset() noexcept { envelope = 0; gain = -1; open = false; holding = 0; lastAttenuation = 0; }
    // Most the gate turned the sound down during the last block, in dB (>= 0).
    double lastBlockAttenuationDb() const noexcept { return lastAttenuation; }
    bool isOpen() const noexcept { return open; }

    void process(float* left, float* right, int count, const Settings& s,
                 const float* keyLeft = nullptr, const float* keyRight = nullptr) noexcept {
        const double closed = dbToGain(std::clamp(s.rangeDb, -120.0, 0.0));
        const double attack = std::exp(-1.0 / (std::max(s.attackMs, 0.05) * 0.001 * rate));
        const double release = std::exp(-1.0 / (std::max(s.releaseMs, 0.5) * 0.001 * rate));
        const auto hold = static_cast<long>(std::max(s.holdMs, 0.0) * 0.001 * rate);
        if (gain < 0) gain = closed;
        double worst = 0;
        for (int i = 0; i < count; ++i) {
            double kl = keyLeft != nullptr ? static_cast<double>(keyLeft[i]) : static_cast<double>(left[i]);
            double kr = keyRight != nullptr ? static_cast<double>(keyRight[i]) : static_cast<double>(right[i]);
            if (!std::isfinite(kl)) kl = 0;   // a broken key reads as silence
            if (!std::isfinite(kr)) kr = 0;
            envelope = std::max(std::max(std::abs(kl), std::abs(kr)), envelope * fall);
            const double levelDb = envelope > 1.0e-6 ? gainToDb(envelope) : -120.0;
            if (levelDb >= s.thresholdDb) { open = true; holding = hold; }
            else if (open && levelDb < s.thresholdDb - hysteresisDb) {
                if (holding > 0) --holding;
                else open = false;
            }
            const double target = open ? 1.0 : closed;
            const double coefficient = target > gain ? attack : release;
            gain = coefficient * gain + (1.0 - coefficient) * target;
            worst = std::max(worst, -gainToDb(gain));
            left[i] = static_cast<float>(left[i] * gain);
            right[i] = static_cast<float>(right[i] * gain);
        }
        lastAttenuation = worst;
    }

private:
    double rate{44100}, fall{0.99}, envelope{}, gain{-1}, lastAttenuation{};
    bool open{};
    long holding{};
};

// ---- Delay ------------------------------------------------------------------

// Circular buffer with a four-point (Catmull-Rom) fractional read.
class FractionalDelayLine {
public:
    void prepare(int maxSamples) { data.assign(static_cast<std::size_t>(maxSamples) + 4, 0.0f); write = 0; }
    void clear() noexcept { std::fill(data.begin(), data.end(), 0.0f); write = 0; }
    int capacity() const noexcept { return static_cast<int>(data.size()) - 4; }
    void push(float x) noexcept { data[static_cast<std::size_t>(write)] = x; write = write + 1 == size() ? 0 : write + 1; }
    // The signal `delay` samples before the sample about to be pushed: read(1)
    // is the most recent push. Valid for 2 <= delay <= capacity().
    float read(double delay) const noexcept {
        delay = std::clamp(delay, 2.0, static_cast<double>(capacity()));
        const int i = static_cast<int>(delay);
        const double t = delay - i;
        const double p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
        const double c1 = 0.5 * (p2 - p0), c2 = p0 - 2.5 * p1 + 2.0 * p2 - 0.5 * p3, c3 = 0.5 * (p3 - p0) + 1.5 * (p1 - p2);
        return static_cast<float>(((c3 * t + c2) * t + c1) * t + p1);
    }
    // Convex interpolation for feedback loops: unlike cubic interpolation, it
    // cannot overshoot the stored samples and amplify the loop gain.
    float readLinear(double delay) const noexcept {
        delay = std::clamp(delay, 2.0, static_cast<double>(capacity()));
        const int i = static_cast<int>(delay);
        const double fraction = delay - i;
        return static_cast<float>(at(i) * (1 - fraction) + at(i + 1) * fraction);
    }
private:
    int size() const noexcept { return static_cast<int>(data.size()); }
    double at(int k) const noexcept { int index = write - k; if (index < 0) index += size(); return data[static_cast<std::size_t>(index)]; }
    std::vector<float> data;
    int write{};
};

// Note divisions for tempo sync, as fractions of a beat (quarter note).
inline constexpr std::array<double, 8> delayBeats{0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 1.5, 2.0, 4.0};
inline double syncedDelayMs(int division, double bpm) noexcept {
    const double beats = delayBeats[static_cast<std::size_t>(std::clamp(division, 0, static_cast<int>(delayBeats.size()) - 1))];
    return 60000.0 / std::clamp(bpm, 20.0, 400.0) * beats;
}
// Time until the echoes fall 60 dB below the first, capped like the host's tail limit.
inline double delayTailSeconds(double timeMs, double feedback) noexcept {
    const double fb = std::clamp(feedback, 0.0, 0.95), t = std::max(timeMs, 0.0) * 0.001;
    if (fb < 0.01) return t;
    return std::min(30.0, t * (std::ceil(std::log(0.001) / std::log(fb)) + 1.0));
}

// Stereo chorus: independent fractional-delay lines with quadrature LFOs.
// No feedback or crossfeed: the dry path has zero added latency; the wet tail
// is bounded by the longest modulation delay. All storage is prepared up front.
class StereoChorus {
public:
    struct Settings { double rateHz{.8}, depth{.5}, mix{.35}; };
    static constexpr double tailSeconds = .032;
    // How late each voice is: `centreSeconds`, and at full depth up to `swingSeconds` more or less than that.
    static constexpr double centreSeconds = .020, swingSeconds = .008;
    // How far through its sweep the chorus is, 0 to 1. The left voice is at its latest a quarter of the way
    // through, and the right voice is a quarter of a sweep ahead of the left.
    double position() const noexcept { return phase / (2 * pi); }
    void prepare(double sampleRate) {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100;
        leftLine.prepare(static_cast<int>(std::ceil(rate * tailSeconds)) + 8);
        rightLine.prepare(static_cast<int>(std::ceil(rate * tailSeconds)) + 8);
        coefficient = 1 - std::exp(-1 / (.02 * rate)); ready = true; reset();
    }
    void reset() noexcept { leftLine.clear(); rightLine.clear(); phase = 0; initialised = false; }
    void process(float* left, float* right, int count, const Settings& settings) noexcept {
        if (!ready) return;
        const auto bounded = [](double v, double lo, double hi, double fallback) { return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback; };
        const double targetRate = bounded(settings.rateHz, .05, 5, .8), targetDepth = bounded(settings.depth, 0, 1, .5), targetMix = bounded(settings.mix, 0, 1, .35);
        if (!initialised) { speed = targetRate; depth = targetDepth; mix = targetMix; initialised = true; }
        const auto smooth = [&](double& value, double target) { value += coefficient * (target - value); if (std::abs(value - target) < 1e-9) value = target; };
        for (int i = 0; i < count; ++i) {
            smooth(speed, targetRate); smooth(depth, targetDepth); smooth(mix, targetMix);
            const float dryLeft = finite(left[i]) ? left[i] : 0, dryRight = finite(right[i]) ? right[i] : 0;
            const float wetLeft = leftLine.read(rate * (centreSeconds + swingSeconds * depth * std::sin(phase)));
            const float wetRight = rightLine.read(rate * (centreSeconds + swingSeconds * depth * std::cos(phase)));
            leftLine.push(dryLeft); rightLine.push(dryRight);
            left[i] = static_cast<float>(dryLeft + mix * (wetLeft - dryLeft));
            right[i] = static_cast<float>(dryRight + mix * (wetRight - dryRight));
            phase += 2 * pi * speed / rate; if (phase >= 2 * pi) phase -= 2 * pi;
        }
    }
private:
    FractionalDelayLine leftLine, rightLine;
    double rate{44100}, coefficient{}, phase{}, speed{}, depth{}, mix{};
    bool ready{}, initialised{};
};

// Six-stage stereo all-pass phaser. A sample-counted control clock keeps
// coefficient updates independent of host block boundaries. Feedback is
// soft-limited, and channel state is separate (no stereo crossfeed).
class StereoPhaser {
public:
    struct Settings { double rateHz{.5}, depth{.7}, feedback{.3}, mix{.5}; };
    static constexpr double tailSeconds = 2;
    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100;
        smoothing = 1 - std::exp(-1 / (.02 * rate)); ready = true; reset();
    }
    void reset() noexcept { channels = {}; phase = 0; clock = 0; initialised = false; }
    void process(float* left, float* right, int count, const Settings& settings) noexcept {
        if (!ready) return;
        const auto bound = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        const double targetSpeed = bound(settings.rateHz, .05, 5, .5), targetDepth = bound(settings.depth, 0, 1, .7),
            targetFeedback = bound(settings.feedback, 0, .85, .3), targetMix = bound(settings.mix, 0, 1, .5);
        const bool first = !initialised;
        if (first) { speed = targetSpeed; depth = targetDepth; feedback = targetFeedback; mix = targetMix; }
        const auto smooth = [&](double& value, double target) { value += smoothing * (target - value); if (std::abs(value - target) < 1e-9) value = target; };
        for (int i = 0; i < count; ++i) {
            smooth(speed, targetSpeed); smooth(depth, targetDepth); smooth(feedback, targetFeedback); smooth(mix, targetMix);
            if (clock == 0) {
                constexpr std::array<double, 6> spread{.5, .75, 1, 1.5, 2, 3};
                for (int c = 0; c < 2; ++c) {
                    auto& channel = channels[static_cast<std::size_t>(c)];
                    const double centre = 600 * std::pow(4.0, depth * (c == 0 ? std::sin(phase) : std::cos(phase)));
                    for (std::size_t stage = 0; stage < spread.size(); ++stage) {
                        const double hz = std::clamp(centre * spread[stage], 20.0, rate * .45);
                        const double tangent = std::tan(pi * hz / rate), target = (1 - tangent) / (1 + tangent);
                        if (!initialised) channel.coefficient[stage] = target;
                        channel.step[stage] = (target - channel.coefficient[stage]) / 8;
                    }
                }
                initialised = true; clock = 8;
            }
            for (int c = 0; c < 2; ++c) {
                auto& channel = channels[static_cast<std::size_t>(c)]; float& output = c == 0 ? left[i] : right[i];
                const double dry = finite(output) ? output : 0;
                double wet = dry + feedback * std::tanh(channel.last);
                for (std::size_t stage = 0; stage < channel.state.size(); ++stage) {
                    const double a = channel.coefficient[stage] += channel.step[stage];
                    const double y = channel.state[stage] - a * wet;
                    channel.state[stage] = wet + a * y;
                    if (std::abs(channel.state[stage]) < 1e-30) channel.state[stage] = 0;
                    wet = y;
                }
                if (!std::isfinite(wet)) { channel.state = {}; wet = 0; }
                channel.last = wet;
                output = static_cast<float>(dry + mix * (wet - dry)); if (!finite(output)) output = 0;
            }
            --clock; phase += 2 * pi * speed / rate; if (phase >= 2 * pi) phase -= 2 * pi;
        }
    }
private:
    struct Channel { std::array<double, 6> state{}, coefficient{}, step{}; double last{}; };
    std::array<Channel, 2> channels{};
    double rate{44100}, smoothing{}, phase{}, speed{}, depth{}, feedback{}, mix{};
    int clock{}; bool ready{}, initialised{};
};

class StereoDelay {
public:
    struct Settings { double timeMs{350}, feedback{0.4}, toneHz{12000}, mix{0.3}; bool pingPong{false}; };
    static constexpr double maxSeconds = 4.0, openToneHz = 19999.0;

    void prepare(double sampleRate) {
        rate = sampleRate;
        const int capacity = static_cast<int>(std::ceil(maxSeconds * rate)) + 8;
        lineLeft.prepare(capacity); lineRight.prepare(capacity);
        timeStep = 1.0 - std::exp(-1.0 / (0.04 * rate));
        reset();
    }
    void reset() noexcept { lineLeft.clear(); lineRight.clear(); toneLeft = toneRight = 0; samples = -1; }

    void process(float* left, float* right, int count, const Settings& s) noexcept {
        const double target = std::clamp(s.timeMs * 0.001 * rate, 2.0, static_cast<double>(lineLeft.capacity()));
        if (samples < 0) samples = target;
        const double feedback = std::clamp(s.feedback, 0.0, 0.95), mix = std::clamp(s.mix, 0.0, 1.0);
        const bool open = s.toneHz >= openToneHz;
        const double tone = open ? 1.0 : std::min(1.0, 1.0 - std::exp(-2.0 * pi * s.toneHz / rate));
        for (int i = 0; i < count; ++i) {
            samples += (target - samples) * timeStep;
            if (std::abs(target - samples) < 1.0e-4) samples = target;
            const double wetLeft = lineLeft.read(samples), wetRight = lineRight.read(samples);
            if (open) { toneLeft = wetLeft; toneRight = wetRight; }
            else { toneLeft += tone * (wetLeft - toneLeft); toneRight += tone * (wetRight - toneRight); }
            const double inLeft = left[i], inRight = right[i];
            if (s.pingPong) {
                // The mono sum enters the left line; each line feeds the other.
                lineLeft.push(static_cast<float>(0.5 * (inLeft + inRight) + feedback * toneRight));
                lineRight.push(static_cast<float>(feedback * toneLeft));
            } else {
                lineLeft.push(static_cast<float>(inLeft + feedback * toneLeft));
                lineRight.push(static_cast<float>(inRight + feedback * toneRight));
            }
            left[i] = static_cast<float>(inLeft * (1.0 - mix) + wetLeft * mix);
            right[i] = static_cast<float>(inRight * (1.0 - mix) + wetRight * mix);
        }
    }

private:
    double rate{44100}, samples{-1}, timeStep{0.001}, toneLeft{}, toneRight{};
    FractionalDelayLine lineLeft, lineRight;
};

// ---- Limiter ----------------------------------------------------------------

// Minimum of the most recent `window` values in O(1) amortised time (monotonic
// queue in a preallocated ring).
class SlidingMinimum {
public:
    void prepare(int windowLength) {
        window = std::max(1, windowLength); capacity = window + 1;
        value.assign(static_cast<std::size_t>(capacity), 1.0); index.assign(static_cast<std::size_t>(capacity), 0);
        reset();
    }
    void reset() noexcept { head = tail = count = 0; counter = 0; }
    double push(double v) noexcept {
        while (count > 0) {
            const int last = tail == 0 ? capacity - 1 : tail - 1;
            if (value[static_cast<std::size_t>(last)] < v) break;
            tail = last; --count;
        }
        value[static_cast<std::size_t>(tail)] = v; index[static_cast<std::size_t>(tail)] = counter;
        tail = tail + 1 == capacity ? 0 : tail + 1; ++count;
        while (index[static_cast<std::size_t>(head)] <= counter - window) { head = head + 1 == capacity ? 0 : head + 1; --count; }
        ++counter;
        return value[static_cast<std::size_t>(head)];
    }
private:
    std::vector<double> value;
    std::vector<std::int64_t> index;
    int window{1}, capacity{2}, head{}, tail{}, count{};
    std::int64_t counter{};
};

// Look-ahead peak limiter. The gain needed for each upcoming sample is held at
// its minimum over the look-ahead window and then smoothed by a window-long
// average, so the gain is already low when a peak reaches the output: the
// output never exceeds the ceiling. With `truePeak` the level it holds is the one the
// export's meter reports (ITU-R BS.1770-5 Annex 2, four interpolated points between
// samples), so a master limited to -1 reads -1 dBTP, not just -1 dBFS at the samples.
// Release is applied afterwards and can only raise the gain slowly.
class Limiter {
public:
    struct Settings { double inputGainDb{0}, ceilingDb{-0.3}, releaseMs{100}; bool truePeak{false}; };
    static constexpr double lookaheadMs = 2.0;
    // The interpolation filter places its points 5 to 6 samples behind the newest input, so every
    // level is read from there and the hold and averaging windows are that much shorter: each needed
    // gain still lands exactly where the audio reaches the output, and the latency does not change.
    static constexpr int detectorLag = 6;

    void prepare(double sampleRate) {
        rate = sampleRate;
        window = std::max(2, static_cast<int>(std::lround(lookaheadMs * 0.001 * rate)));
        hold = std::max(2, window - detectorLag);
        delayLeft.assign(static_cast<std::size_t>(window), 0.0); delayRight.assign(static_cast<std::size_t>(window), 0.0);
        box.assign(static_cast<std::size_t>(hold), 1.0);
        minimum.prepare(hold);
        reset();
    }
    int latencySamples() const noexcept { return window - 1; }
    void reset() noexcept {
        std::fill(delayLeft.begin(), delayLeft.end(), 0.0); std::fill(delayRight.begin(), delayRight.end(), 0.0);
        std::fill(box.begin(), box.end(), 1.0);
        boxSum = hold; boxPosition = 0; delayPosition = 0; gain = 1.0; lastReduction = 0;
        minimum.reset();
        for (auto& probe : probes) probe.reset();
    }
    // Largest gain reduction applied during the last block, in dB (>= 0).
    double lastBlockReductionDb() const noexcept { return lastReduction; }

    void process(float* left, float* right, int count, const Settings& s) noexcept {
        const double drive = dbToGain(s.inputGainDb);
        const double ceiling = dbToGain(std::min(s.ceilingDb, 0.0)) * 0.999999;
        const double release = std::exp(-1.0 / (std::max(s.releaseMs, 1.0) * 0.001 * rate));
        double lowest = 1.0;
        for (int i = 0; i < count; ++i) {
            const double xl = left[i] * drive, xr = right[i] * drive;
            probes[0].push(xl); probes[1].push(xr);
            const double peak = std::max(probes[0].level(s.truePeak), probes[1].level(s.truePeak));
            const double needed = peak > ceiling ? ceiling / peak : 1.0;
            const double held = minimum.push(needed);
            boxSum += held - box[static_cast<std::size_t>(boxPosition)];
            box[static_cast<std::size_t>(boxPosition)] = held;
            if (++boxPosition == hold) { // recompute exactly once per window so rounding never accumulates
                boxPosition = 0; boxSum = 0; for (double v : box) boxSum += v;
            }
            const double target = std::min(1.0, boxSum / hold);
            gain = target < gain ? target : gain + (target - gain) * (1.0 - release);
            delayLeft[static_cast<std::size_t>(delayPosition)] = xl; delayRight[static_cast<std::size_t>(delayPosition)] = xr;
            delayPosition = delayPosition + 1 == window ? 0 : delayPosition + 1; // the oldest entry is `window - 1` samples old
            left[i] = static_cast<float>(delayLeft[static_cast<std::size_t>(delayPosition)] * gain);
            right[i] = static_cast<float>(delayRight[static_cast<std::size_t>(delayPosition)] * gain);
            lowest = std::min(lowest, gain);
        }
        lastReduction = -gainToDb(lowest);
    }

private:
    // The newest samples of one channel. `level` is the largest magnitude among the sample detectorLag back
    // and, with true peak on, the four BS.1770 interpolated points between it and the next sample.
    class Probe {
    public:
        static constexpr int taps = TruePeak48k::taps;
        void reset() noexcept { history = {}; newest = 0; }
        void push(double x) noexcept {
            newest = newest == 0 ? taps - 1 : newest - 1;
            history[static_cast<std::size_t>(newest)] = history[static_cast<std::size_t>(newest + taps)] = x;
        }
        double level(bool truePeak) const noexcept {
            double peak = std::abs(history[static_cast<std::size_t>(newest + detectorLag)]);
            if (truePeak)
                for (const auto& phase : TruePeak48k::coefficients) {
                    double v = 0;
                    for (int tap = 0; tap < taps; ++tap) v += phase[tap] * history[static_cast<std::size_t>(newest + tap)];
                    peak = std::max(peak, std::abs(v) / 8192.0);
                }
            return peak;
        }
    private:
        std::array<double, static_cast<std::size_t>(taps) * 2> history{};
        int newest{};
    };

    double rate{44100}, boxSum{}, gain{1}, lastReduction{};
    int window{2}, hold{2}, boxPosition{}, delayPosition{};
    std::vector<double> delayLeft, delayRight, box;
    SlidingMinimum minimum;
    std::array<Probe, 2> probes;
};

// ---- Saturator ---------------------------------------------------------------

// Linear-phase 4x oversampling. A 161-tap Kaiser-windowed sinc (cutoff at 0.45 of the
// base rate, about 80 dB stopband) is used to interpolate up and again to filter before
// decimating, so the harmonics a curve creates above the base Nyquist are removed instead
// of folding back as inharmonic aliases. Up plus down is exactly `latency` base samples.
class Oversampler4x {
public:
    static constexpr int factor = 4, taps = 161, latency = (taps - 1) / factor;
    static constexpr int phaseTaps = (taps + factor - 1) / factor;
    static constexpr double cutoff = 0.45 / factor, beta = 8.0; // cutoff in cycles per oversampled sample

    Oversampler4x() noexcept { design(); }
    // Magnitude of the anti-aliasing filter at a frequency given as a fraction of the base rate, in dB.
    double responseDb(double baseFraction) const noexcept {
        const double w = 2.0 * pi * baseFraction / factor;
        double re = 0, im = 0;
        for (int i = 0; i < taps; ++i) { re += h[static_cast<std::size_t>(i)] * std::cos(w * i); im -= h[static_cast<std::size_t>(i)] * std::sin(w * i); }
        return 10.0 * std::log10(std::max(re * re + im * im, 1.0e-30));
    }
    void reset() noexcept { input = {}; oversampled = {}; inputPos = 0; overPos = 0; }

    // Runs one base-rate sample through up-sampling, `curve` at the oversampled rate and
    // decimation. The result is the input from `latency` samples ago, shaped by the curve.
    template <typename Curve>
    double process(double x, Curve&& curve) noexcept {
        inputPos = (inputPos + phaseTaps - 1) % phaseTaps;
        input[static_cast<std::size_t>(inputPos)] = input[static_cast<std::size_t>(inputPos + phaseTaps)] = x;
        double out = 0;
        for (int phase = 0; phase < factor; ++phase) {
            double u = 0;
            for (int k = 0, t = phase; t < taps; ++k, t += factor) u += h[static_cast<std::size_t>(t)] * input[static_cast<std::size_t>(inputPos + k)];
            overPos = (overPos + taps - 1) % taps;
            oversampled[static_cast<std::size_t>(overPos)] = oversampled[static_cast<std::size_t>(overPos + taps)] = curve(u * factor);
            if (phase == 0) // decimate at phase 0, so the delay is a whole number of base samples
                for (int j = 0; j < taps; ++j) out += h[static_cast<std::size_t>(j)] * oversampled[static_cast<std::size_t>(overPos + j)];
        }
        return out;
    }

private:
    static double besselI0(double x) noexcept {
        double sum = 1, term = 1;
        for (int k = 1; k < 50; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; if (term < 1e-17 * sum) break; }
        return sum;
    }
    void design() noexcept {
        const double centre = (taps - 1) / 2.0, norm = besselI0(beta);
        double sum = 0;
        for (int i = 0; i < taps; ++i) {
            const double n = i - centre;
            const double sinc = n == 0 ? 2.0 * cutoff : std::sin(2.0 * pi * cutoff * n) / (pi * n);
            const double r = n / centre;
            h[static_cast<std::size_t>(i)] = sinc * besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / norm;
            sum += h[static_cast<std::size_t>(i)];
        }
        for (auto& v : h) v /= sum; // exactly unity at DC
    }
    std::array<double, taps> h{};
    std::array<double, phaseTaps * 2> input{};   // each sample stored twice, so a window never wraps
    std::array<double, taps * 2> oversampled{};
    int inputPos{0}, overPos{0};
};

// Drive -> curve (oversampled) -> DC blocker -> tone low-pass, mixed with the dry signal
// delayed by the same latency so the mix never comb-filters. Changing the curve crossfades
// between the old and new curve over 3 ms; drive, tone, mix and output glide.
class Saturator {
public:
    static constexpr int latency = Oversampler4x::latency, chunk = 32;
    static constexpr double switchMs = 3.0, openTone = 19999.0, dcHz = 5.0;
    struct Settings { SaturationCurve curve{SaturationCurve::soft}; double driveDb{6}, toneHz{20000}, mix{1}, outputDb{0}; };

    void prepare(double sampleRate) noexcept {
        rate = sampleRate;
        drive.configure(rate, 25.0); tone.configure(rate, 25.0); mix.configure(rate, 25.0); output.configure(rate, 25.0);
        fadeStep = 1.0 / std::max(1.0, switchMs * 0.001 * rate * Oversampler4x::factor);
        dcCoefficient = std::exp(-2.0 * pi * dcHz / rate);
        reset();
    }
    void reset() noexcept {
        for (auto& o : oversampler) o.reset();
        dry = {}; dryPos = 0;
        for (auto& c : channel) c = {};
        snapNext = true;
    }
    SaturationCurve activeCurve() const noexcept { return channel[0].current; }

    void process(float* left, float* right, int count, const Settings& settings) noexcept {
        if (snapNext) {
            drive.reset(settings.driveDb); tone.reset(std::log(std::clamp(settings.toneHz, 20.0, 20000.0)));
            mix.reset(std::clamp(settings.mix, 0.0, 1.0)); output.reset(settings.outputDb);
            for (auto& c : channel) { c.current = c.previous = settings.curve; c.fade = 1.0; }
            snapNext = false;
        }
        drive.setTarget(settings.driveDb); tone.setTarget(std::log(std::clamp(settings.toneHz, 20.0, 20000.0)));
        mix.setTarget(std::clamp(settings.mix, 0.0, 1.0)); output.setTarget(settings.outputDb);
        for (int done = 0; done < count;) {
            const int length = std::min(chunk, count - done);
            const double driveFrom = dbToGain(drive.value()), mixFrom = mix.value(), gainFrom = dbToGain(output.value());
            drive.advance(length); tone.advance(length); mix.advance(length); output.advance(length);
            const double driveTo = dbToGain(drive.value()), mixTo = mix.value(), gainTo = dbToGain(output.value());
            const double toneHz = std::exp(tone.value());
            const double toneCoefficient = toneHz >= openTone ? 1.0 : 1.0 - std::exp(-2.0 * pi * toneHz / rate);
            for (int i = 0; i < length; ++i) {
                const double t = length > 1 ? static_cast<double>(i + 1) / length : 1.0;
                const double gain = driveFrom + (driveTo - driveFrom) * t, m = mixFrom + (mixTo - mixFrom) * t, g = gainFrom + (gainTo - gainFrom) * t;
                float* samples[2]{left + done + i, right + done + i};
                for (int c = 0; c < 2; ++c) {
                    const double x = *samples[c];
                    auto& st = channel[static_cast<std::size_t>(c)];
                    double wet = oversampler[static_cast<std::size_t>(c)].process(x * gain, [&](double u) { return shape(st, u, settings.curve); });
                    // DC blocker (the warm curve is asymmetric), then the tone low-pass.
                    const double blocked = wet - st.dcIn + dcCoefficient * st.dcOut;
                    st.dcIn = wet; st.dcOut = blocked;
                    st.tone += toneCoefficient * (blocked - st.tone);
                    wet = toneCoefficient == 1.0 ? blocked : st.tone;
                    const double delayed = dry[static_cast<std::size_t>(c)][static_cast<std::size_t>(dryPos)];
                    dry[static_cast<std::size_t>(c)][static_cast<std::size_t>(dryPos)] = x;
                    *samples[c] = static_cast<float>((delayed * (1.0 - m) + wet * m) * g);
                }
                dryPos = (dryPos + 1) % latency;
            }
            done += length;
        }
    }

private:
    struct Channel {
        double dcIn{}, dcOut{}, tone{}, fade{1.0};
        SaturationCurve current{SaturationCurve::soft}, previous{SaturationCurve::soft};
    };
    // The curve at the oversampled rate, crossfading from the previous one after a change.
    double shape(Channel& c, double u, SaturationCurve target) const noexcept {
        if (target != c.current) { c.previous = c.current; c.current = target; c.fade = 0.0; }
        if (c.fade >= 1.0) return saturate(c.current, u);
        const double y = saturate(c.previous, u) * (1.0 - c.fade) + saturate(c.current, u) * c.fade;
        c.fade = std::min(1.0, c.fade + fadeStep);
        return y;
    }
    double rate{44100}, fadeStep{0.01}, dcCoefficient{0.999};
    Smoother drive, tone, mix, output;
    bool snapNext{true};
    std::array<Oversampler4x, 2> oversampler{};
    std::array<std::array<double, latency>, 2> dry{};
    int dryPos{0};
    std::array<Channel, 2> channel{};
};

// Stereo-linked envelope differential shaper. The fast follower catches onsets;
// the slower follower holds decays. Normalised differences make the response
// independent of input level above the noise floor. One gain preserves the
// stereo image; no delay, generated tail, or dynamically allocated state.
class TransientShaper {
public:
    struct Settings { double attackDb{}, sustainDb{}, mix{1}, outputDb{}; };
    void prepare(double sampleRate) noexcept {
        const double rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 44100.0;
        const auto coefficient = [rate](double ms) { return std::exp(-1.0 / (ms * .001 * rate)); };
        fastRise = coefficient(.2); fastFall = coefficient(20);
        slowRise = coefficient(15); slowFall = coefficient(150);
        for (auto* control : {&attack, &sustain, &mix, &output}) control->configure(rate, 5);
        reset();
    }
    void reset() noexcept { fast = slow = 0; snapNext = true; }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double fallback) {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
        };
        s.attackDb = bounded(s.attackDb, -12, 12, 0); s.sustainDb = bounded(s.sustainDb, -12, 12, 0);
        s.mix = bounded(s.mix, 0, 1, 1); s.outputDb = bounded(s.outputDb, -12, 12, 0);
        if (snapNext) {
            attack.reset(s.attackDb); sustain.reset(s.sustainDb); mix.reset(s.mix); output.reset(s.outputDb); snapNext = false;
        }
        attack.setTarget(s.attackDb); sustain.setTarget(s.sustainDb); mix.setTarget(s.mix); output.setTarget(s.outputDb);
        for (int i = 0; i < samples; ++i) {
            const float l = finite(left[i]) ? left[i] : 0, r = finite(right[i]) ? right[i] : 0;
            const double level = std::max(std::abs(l), std::abs(r));
            const auto follow = [level](double current, double rise, double fall) {
                const double c = level > current ? rise : fall;
                const double next = level + c * (current - level);
                return next < 1e-15 ? 0.0 : next;
            };
            fast = follow(fast, fastRise, fastFall); slow = follow(slow, slowRise, slowFall);
            const double onset = std::clamp((fast - slow) / std::max(fast, 1e-9), 0.0, 1.0);
            const double decay = std::clamp((slow - fast) / std::max(slow, 1e-9), 0.0, 1.0);
            const double db = attack.advance(1) * onset + sustain.advance(1) * decay;
            const double wet = mix.advance(1), trim = output.advance(1);
            // Zero mix includes the output trim in the wet path, so it is exact dry.
            const double gain = 1.0 + wet * (dbToGain(db + trim) - 1.0);
            left[i] = static_cast<float>(l * gain); right[i] = static_cast<float>(r * gain);
        }
    }
private:
    double fast{}, slow{}, fastRise{}, fastFall{}, slowRise{}, slowFall{};
    Smoother attack, sustain, mix, output;
    bool snapNext{true};
};

// Intentional quantisation and sample-and-hold aliasing; not a resampler.
// A shared sample clock preserves stereo timing across arbitrary host blocks.
class BitCrusher {
public:
    struct Settings { double bits{12}, reduction{1}, mix{}; };
    void prepare(double sampleRate) noexcept { wet.configure(std::max(8000.0, sampleRate), 5); reset(); }
    void reset() noexcept { remaining = 0; held = {}; snapNext = true; }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        const int bits = static_cast<int>(std::round(bounded(s.bits, 4, 24, 12)));
        const int period = static_cast<int>(std::round(bounded(s.reduction, 1, 32, 1)));
        const double mix = bounded(s.mix, 0, 1, 0), scale = std::ldexp(1.0, bits - 1);
        if (snapNext) { wet.reset(mix); snapNext = false; }
        wet.setTarget(mix);
        // A reduced period must take effect immediately, rather than waiting for
        // the old longer hold to expire. Quantisation/clock changes are discrete.
        if (period != previousPeriod || bits != previousBits) remaining = 0;
        previousPeriod = period; previousBits = bits;
        for (int i = 0; i < samples; ++i) {
            const float l = finite(left[i]) ? left[i] : 0, r = finite(right[i]) ? right[i] : 0;
            if (remaining == 0) {
                held[0] = quantizeBipolar(l, scale);
                held[1] = quantizeBipolar(r, scale);
                remaining = period;
            }
            --remaining;
            const double amount = wet.advance(1);
            left[i] = static_cast<float>(l + amount * (held[0] - l));
            right[i] = static_cast<float>(r + amount * (held[1] - r));
        }
    }
private:
    Smoother wet;
    std::array<double, 2> held{};
    int remaining{}, previousPeriod{1}, previousBits{12};
    bool snapNext{true};
};

// Mid/side width control: preserve the mid signal and scale only the side.
// This does not synthesise stereo from mono. Output trim belongs to the wet path.
class StereoImager {
public:
    struct Settings { double width{1}, mix{1}, outputDb{}; };
    void prepare(double sampleRate) noexcept {
        const double rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        for (auto* control : {&width, &mix, &output}) control->configure(rate, 5);
        reset();
    }
    void reset() noexcept { snapNext = true; }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.width = bounded(s.width, 0, 2, 1); s.mix = bounded(s.mix, 0, 1, 1); s.outputDb = bounded(s.outputDb, -12, 12, 0);
        if (snapNext) { width.reset(s.width); mix.reset(s.mix); output.reset(s.outputDb); snapNext = false; }
        width.setTarget(s.width); mix.setTarget(s.mix); output.setTarget(s.outputDb);
        for (int i = 0; i < samples; ++i) {
            const double l = finite(left[i]) ? left[i] : 0, r = finite(right[i]) ? right[i] : 0;
            const double delta = (l - r) * .5 * (width.advance(1) - 1);
            const double wet = mix.advance(1), gain = dbToGain(output.advance(1));
            left[i] = static_cast<float>(l + wet * ((l + delta) * gain - l));
            right[i] = static_cast<float>(r + wet * ((r - delta) * gain - r));
        }
    }
private:
    Smoother width, mix, output;
    bool snapNext{true};
};

// Short stereo modulated delay with signed feedback. Separate channel state,
// quadrature modulation and a sample-counted clock; allocation only in prepare.
class StereoFlanger {
public:
    struct Settings { double rateHz{.25}, depth{.7}, feedback{.35}, mix{.5}; };
    static constexpr double tailSeconds = .5; // covers 6 ms loops at |feedback| <= .85 to below -100 dB
    void prepare(double sampleRate) {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100;
        for (auto* line : {&leftLine, &rightLine}) line->prepare(static_cast<int>(std::ceil(rate * .007)) + 8);
        coefficient = 1 - std::exp(-1 / (.02 * rate)); ready = true; reset();
    }
    void reset() noexcept { leftLine.clear(); rightLine.clear(); phase = 0; initialised = false; }
    void process(float* left, float* right, int count, Settings s) noexcept {
        if (!ready || count <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.rateHz = bounded(s.rateHz, .05, 5, .25); s.depth = bounded(s.depth, 0, 1, .7);
        s.feedback = bounded(s.feedback, -.85, .85, .35); s.mix = bounded(s.mix, 0, 1, .5);
        if (!initialised) { speed = s.rateHz; depth = s.depth; feedback = s.feedback; mix = s.mix; initialised = true; }
        const auto smooth = [&](double& value, double target) {
            value += coefficient * (target - value); if (std::abs(value - target) < 1e-9) value = target;
        };
        for (int i = 0; i < count; ++i) {
            smooth(speed, s.rateHz); smooth(depth, s.depth); smooth(feedback, s.feedback); smooth(mix, s.mix);
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            const double wetL = leftLine.readLinear(rate * (.00325 + .00275 * depth * std::sin(phase)));
            const double wetR = rightLine.readLinear(rate * (.00325 + .00275 * depth * std::cos(phase)));
            // Feedback storage has generous headroom but cannot be poisoned by
            // pathological finite input approaching the float range limit.
            leftLine.push(static_cast<float>(std::clamp(dryL + feedback * wetL, -32.0, 32.0)));
            rightLine.push(static_cast<float>(std::clamp(dryR + feedback * wetR, -32.0, 32.0)));
            left[i] = static_cast<float>(dryL * (1 - mix) + wetL * mix);
            right[i] = static_cast<float>(dryR * (1 - mix) + wetR * mix);
            phase += 2 * pi * speed / rate; if (phase >= 2 * pi) phase -= 2 * pi;
        }
    }
private:
    FractionalDelayLine leftLine, rightLine;
    double rate{44100}, coefficient{}, phase{}, speed{}, depth{}, feedback{}, mix{};
    bool ready{}, initialised{};
};

// Complementary first-order low/high split. Only the high band is attenuated;
// one peak envelope drives both channels. Fixed detector attack/release: .5/60 ms.
class DeEsser {
public:
    struct Settings { double frequency{5000}, thresholdDb{-18}, reductionDb{6}, mix{1}; };
    static constexpr double tailSeconds = .02;
    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        for (auto* control : {&frequency, &threshold, &amount, &mix}) control->configure(rate, 5);
        const auto coefficient = [this](double ms) { return std::exp(-1 / (ms * .001 * rate)); };
        attack = coefficient(.5); release = coefficient(60); gainRelease = coefficient(20);
        ready = true; reset();
    }
    void reset() noexcept { state = {}; envelope = reduction = 0; previousFrequency = -1; snapNext = true; }
    double reductionDb() const noexcept { return reduction; } // audio-thread-owned kernel state
    void process(float* left, float* right, int count, Settings s) noexcept {
        if (!ready || count <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.frequency = bounded(s.frequency, 2000, 12000, 5000); s.thresholdDb = bounded(s.thresholdDb, -60, 0, -18);
        s.reductionDb = bounded(s.reductionDb, 0, 18, 6); s.mix = bounded(s.mix, 0, 1, 1);
        if (snapNext) { frequency.reset(s.frequency); threshold.reset(s.thresholdDb); amount.reset(s.reductionDb); mix.reset(s.mix); snapNext = false; }
        frequency.setTarget(s.frequency); threshold.setTarget(s.thresholdDb); amount.setTarget(s.reductionDb); mix.setTarget(s.mix);
        for (int i = 0; i < count; ++i) {
            const double cutoff = std::min(frequency.advance(1), rate * .45);
            if (cutoff != previousFrequency) {
                const double g = std::tan(pi * cutoff / rate); split = g / (1 + g); previousFrequency = cutoff;
            }
            const double l = finite(left[i]) ? left[i] : 0, r = finite(right[i]) ? right[i] : 0;
            const auto high = [this](double x, int channel) {
                auto& memory = state[static_cast<std::size_t>(channel)];
                const double v = (x - memory) * split, low = v + memory;
                memory = low + v; if (std::abs(memory) < 1e-15) memory = 0;
                return x - low;
            };
            const double highL = high(l, 0), highR = high(r, 1), level = std::max(std::abs(highL), std::abs(highR));
            const double detectorCoefficient = level > envelope ? attack : release;
            envelope = level + detectorCoefficient * (envelope - level); if (envelope < 1e-15) envelope = 0;
            const double wanted = std::min(amount.advance(1), std::max(0.0, gainToDb(envelope) - threshold.advance(1)));
            const double gainCoefficient = wanted > reduction ? attack : gainRelease;
            reduction = wanted + gainCoefficient * (reduction - wanted); if (reduction < 1e-9) reduction = 0;
            const double delta = (dbToGain(-reduction) - 1) * mix.advance(1);
            left[i] = static_cast<float>(l + highL * delta); right[i] = static_cast<float>(r + highR * delta);
        }
    }
private:
    Smoother frequency, threshold, amount, mix;
    std::array<double, 2> state{};
    double rate{44100}, attack{}, release{}, gainRelease{}, split{}, previousFrequency{-1}, envelope{}, reduction{};
    bool ready{}, snapNext{true};
};

// Complementary first-order splits at 250/2500 Hz. Low = LP250,
// mid = LP2500 - LP250, high = input - LP2500. Gain deltas recombine
// against dry, giving exact unity when all three band gains are one.
class MultibandCompressor {
public:
    struct Settings {
        std::array<double, 3> thresholdDb{-18, -18, -18};
        double ratio{4}, attackMs{10}, releaseMs{120}, outputDb{}, mix{1};
    };
    static constexpr double tailSeconds = .1;
    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100;
        lowCoefficient = 1 - std::exp(-2 * pi * 250 / rate);
        highCoefficient = 1 - std::exp(-2 * pi * 2500 / rate);
        detectorFall = std::exp(-1 / (.01 * rate));
        for (auto& t : thresholds) t.configure(rate, 5);
        for (auto* t : {&ratio, &output, &mix}) t->configure(rate, 5);
        ready = true; reset();
    }
    void reset() noexcept { low = {}; upper = {}; envelope = {}; reduction = {}; snapNext = true; }
    double reductionDb(int band) const noexcept { return band >= 0 && band < 3 ? reduction[band] : 0; }
    void process(float* left, float* right, int count, Settings s) noexcept {
        if (!ready || count <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        for (auto& t : s.thresholdDb) t = bounded(t, -60, 0, -18);
        s.ratio = bounded(s.ratio, 1, 20, 4); s.attackMs = bounded(s.attackMs, .1, 200, 10);
        s.releaseMs = bounded(s.releaseMs, 5, 2000, 120);
        s.outputDb = bounded(s.outputDb, -12, 12, 0); s.mix = bounded(s.mix, 0, 1, 1);
        if (snapNext) {
            for (int b = 0; b < 3; ++b) thresholds[b].reset(s.thresholdDb[b]);
            ratio.reset(s.ratio); output.reset(s.outputDb); mix.reset(s.mix); snapNext = false;
        }
        for (int b = 0; b < 3; ++b) thresholds[b].setTarget(s.thresholdDb[b]);
        ratio.setTarget(s.ratio); output.setTarget(s.outputDb); mix.setTarget(s.mix);
        const double attack = std::exp(-1 / (s.attackMs * .001 * rate)), release = std::exp(-1 / (s.releaseMs * .001 * rate));
        for (int i = 0; i < count; ++i) {
            const std::array<double, 2> dry{finite(left[i]) ? left[i] : 0, finite(right[i]) ? right[i] : 0};
            std::array<std::array<double, 2>, 3> bands{};
            for (int c = 0; c < 2; ++c) {
                low[c] += lowCoefficient * (dry[c] - low[c]); upper[c] += highCoefficient * (dry[c] - upper[c]);
                if (std::abs(low[c]) < 1e-20) low[c] = 0;
                if (std::abs(upper[c]) < 1e-20) upper[c] = 0;
                bands[0][c] = low[c]; bands[1][c] = upper[c] - low[c]; bands[2][c] = dry[c] - upper[c];
            }
            std::array<double, 2> wet = dry;
            const double currentRatio = ratio.advance(1);
            for (int b = 0; b < 3; ++b) {
                const double level = std::max(std::abs(bands[b][0]), std::abs(bands[b][1]));
                envelope[b] = std::max(level, envelope[b] * detectorFall);
                const double wanted = compressorReductionDb(gainToDb(envelope[b]), thresholds[b].advance(1), currentRatio, 6);
                const double coefficient = wanted > reduction[b] ? attack : release;
                reduction[b] = wanted + coefficient * (reduction[b] - wanted);
                if (reduction[b] < 1e-9) reduction[b] = 0;
                const double delta = dbToGain(-reduction[b]) - 1;
                for (int c = 0; c < 2; ++c) wet[c] += bands[b][c] * delta;
            }
            const double amount = mix.advance(1), gain = dbToGain(output.advance(1));
            const auto asFloat = [](double v) { constexpr double limit = std::numeric_limits<float>::max(); return static_cast<float>(std::clamp(v, -limit, limit)); };
            left[i] = asFloat(dry[0] + amount * (wet[0] * gain - dry[0]));
            right[i] = asFloat(dry[1] + amount * (wet[1] * gain - dry[1]));
        }
    }
private:
    double rate{44100}, lowCoefficient{}, highCoefficient{}, detectorFall{};
    std::array<double, 2> low{}, upper{};
    std::array<double, 3> envelope{}, reduction{};
    std::array<Smoother, 3> thresholds;
    Smoother ratio, output, mix;
    bool ready{}, snapNext{true};
};

// ---- Utility (Ableton Utility / Fruity Balance style) ---------------------------
// Gain, balance, mid/side width, mono fold and per-channel polarity. Zero mix of
// unusual settings is not needed: every control has a true bypass value so a
// default rack insert leaves the signal untouched. No delay or generated tail.
class Utility {
public:
    struct Settings { double gainDb{}, balance{}, width{1}; bool mono{}, invertLeft{}, invertRight{}; };
    void prepare(double sampleRate) noexcept {
        const double rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        for (auto* control : {&gain, &balance, &width}) control->configure(rate, 5);
        reset();
    }
    void reset() noexcept { snapNext = true; }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.gainDb = bounded(s.gainDb, -60, 24, 0); s.balance = bounded(s.balance, -1, 1, 0); s.width = bounded(s.width, 0, 2, 1);
        if (snapNext) { gain.reset(s.gainDb); balance.reset(s.balance); width.reset(s.width); snapNext = false; }
        gain.setTarget(s.gainDb); balance.setTarget(s.balance); width.setTarget(s.width);
        for (int i = 0; i < samples; ++i) {
            double l = finite(left[i]) ? left[i] : 0, r = finite(right[i]) ? right[i] : 0;
            if (s.invertLeft) l = -l;
            if (s.invertRight) r = -r;
            const double widthNow = width.advance(1);
            if (s.mono) { const double m = 0.5 * (l + r); l = r = m; }
            else {
                const double mid = 0.5 * (l + r), side = 0.5 * (l - r) * widthNow;
                l = mid + side; r = mid - side;
            }
            const double pan = balance.advance(1), g = dbToGain(gain.advance(1));
            // Constant-power balance: centre is exact unity on both (shared gain, not cos/sin of pi/4,
            // which are not bit-identical and would break mono/zero-width equality).
            if (pan == 0.0) {
                left[i] = static_cast<float>(l * g);
                right[i] = static_cast<float>(r * g);
            } else {
                const double angle = (pan + 1) * 0.25 * pi;
                left[i] = static_cast<float>(l * g * std::cos(angle) * std::sqrt(2.0));
                right[i] = static_cast<float>(r * g * std::sin(angle) * std::sqrt(2.0));
            }
        }
    }
private:
    Smoother gain, balance, width;
    bool snapNext{true};
};

// ---- Auto pan (Ableton Auto Pan style) ----------------------------------------
// Amplitude LFO on left/right with optional quadrature (phase) offset. Shape is
// sine or triangle. Mix zero is exact dry; depth zero is unity gain. No delay.
class AutoPan {
public:
    enum class Shape { sine, triangle };
    struct Settings { double rateHz{1}, depth{.7}, phaseDegrees{180}, mix{1}; Shape shape{Shape::sine}; };
    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        coefficient = 1 - std::exp(-1 / (.02 * rate));
        ready = true; reset();
    }
    void reset() noexcept { phase = 0; initialised = false; }
    void process(float* left, float* right, int count, Settings s) noexcept {
        if (!ready || count <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.rateHz = bounded(s.rateHz, .05, 10, 1); s.depth = bounded(s.depth, 0, 1, .7);
        s.phaseDegrees = bounded(s.phaseDegrees, 0, 180, 180); s.mix = bounded(s.mix, 0, 1, 1);
        if (!initialised) { speed = s.rateHz; depth = s.depth; offset = s.phaseDegrees; mix = s.mix; initialised = true; }
        const auto smooth = [&](double& value, double target) {
            value += coefficient * (target - value); if (std::abs(value - target) < 1e-9) value = target;
        };
        const auto wave = [&](double p) {
            const double wrapped = p - std::floor(p);
            if (s.shape == Shape::triangle) return wrapped < 0.5 ? 4 * wrapped - 1 : 3 - 4 * wrapped;
            return std::sin(2 * pi * wrapped);
        };
        for (int i = 0; i < count; ++i) {
            smooth(speed, s.rateHz); smooth(depth, s.depth); smooth(offset, s.phaseDegrees); smooth(mix, s.mix);
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            // depth 0 keeps unity gain; depth 1 swings each side from silence to full.
            const double leftMod = 1.0 - depth + depth * (0.5 + 0.5 * wave(phase));
            const double rightMod = 1.0 - depth + depth * (0.5 + 0.5 * wave(phase + offset / 360.0));
            left[i] = static_cast<float>(dryL * (1 - mix) + dryL * leftMod * mix);
            right[i] = static_cast<float>(dryR * (1 - mix) + dryR * rightMod * mix);
            phase += speed / rate; if (phase >= 1) phase -= std::floor(phase);
        }
    }
    double position() const noexcept { return phase; }   // how far through its sweep it is, 0 to 1
private:
    double rate{44100}, coefficient{}, phase{}, speed{}, depth{}, offset{}, mix{};
    bool ready{}, initialised{};
};

// ---- Overdrive (Ableton Overdrive style; not the oversampled saturator) -------
// Pre-emphasis tone into an asymmetric soft clip, optional input compression
// (dynamics) so loud signals hit the curve more evenly, then a post low-pass and
// parallel mix. No fixed latency: dry and wet share the same sample index.
class Overdrive {
public:
    struct Settings { double driveDb{12}, toneHz{6500}, dynamics{.35}, mix{1}, outputDb{}; };
    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        for (auto* control : {&drive, &tone, &dynamics, &mix, &output}) control->configure(rate, 10);
        envelopeFall = std::exp(-1 / (.05 * rate));
        ready = true; reset();
    }
    void reset() noexcept { envelope = 0; toneState = {}; snapNext = true; }
    void process(float* left, float* right, int count, Settings s) noexcept {
        if (!ready || count <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.driveDb = bounded(s.driveDb, 0, 40, 12); s.toneHz = bounded(s.toneHz, 500, 20000, 6500);
        s.dynamics = bounded(s.dynamics, 0, 1, .35); s.mix = bounded(s.mix, 0, 1, 1); s.outputDb = bounded(s.outputDb, -24, 12, 0);
        if (snapNext) {
            drive.reset(s.driveDb); tone.reset(std::log(s.toneHz)); dynamics.reset(s.dynamics);
            mix.reset(s.mix); output.reset(s.outputDb); snapNext = false;
        }
        drive.setTarget(s.driveDb); tone.setTarget(std::log(s.toneHz)); dynamics.setTarget(s.dynamics);
        mix.setTarget(s.mix); output.setTarget(s.outputDb);
        for (int i = 0; i < count; ++i) {
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            const double peak = std::max(std::abs(dryL), std::abs(dryR));
            envelope = peak > envelope ? peak : envelope + envelopeFall * (peak - envelope);
            const double dyn = dynamics.advance(1);
            const double compressed = envelope > 1e-6 ? std::pow(envelope, -dyn) : 1.0;
            const double gain = dbToGain(drive.advance(1)) * compressed;
            // Asymmetric soft clip: positive side softer (even harmonics), like a diode stage.
            auto shape = [](double x) {
                const double y = x >= 0 ? std::tanh(x) : std::tanh(1.4 * x) / 1.4;
                return y;
            };
            double wetL = shape(dryL * gain), wetR = shape(dryR * gain);
            const double toneHz = std::exp(tone.advance(1));
            const double coeff = toneHz >= 19999.0 ? 1.0 : 1.0 - std::exp(-2.0 * pi * toneHz / rate);
            toneState[0] += coeff * (wetL - toneState[0]);
            toneState[1] += coeff * (wetR - toneState[1]);
            if (coeff != 1.0) { wetL = toneState[0]; wetR = toneState[1]; }
            const double amount = mix.advance(1), out = dbToGain(output.advance(1));
            left[i] = static_cast<float>((dryL * (1 - amount) + wetL * amount) * out);
            right[i] = static_cast<float>((dryR * (1 - amount) + wetR * amount) * out);
        }
    }
private:
    double rate{44100}, envelopeFall{}, envelope{};
    std::array<double, 2> toneState{};
    Smoother drive, tone, dynamics, mix, output;
    bool ready{}, snapNext{true};
};

// Ring modulator: multiply each channel by a sine carrier (Ableton Frequency Shifter
// ring-mod mode / Fruity Frequency Shifter). Stereo width offsets the right carrier phase.
// Zero mix is exact dry; no delay, allocation only in prepare, no crossfeed.
class RingModulator {
public:
    struct Settings { double frequencyHz{200}, fineHz{}, width{1}, mix{1}; };
    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        for (auto* control : {&frequency, &fine, &width, &mix}) control->configure(rate, 20);
        reset();
    }
    void reset() noexcept { phase = 0; snapNext = true; }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.frequencyHz = bounded(s.frequencyHz, 0.1, 8000, 200);
        s.fineHz = bounded(s.fineHz, -100, 100, 0);
        s.width = bounded(s.width, 0, 1, 1);
        s.mix = bounded(s.mix, 0, 1, 1);
        if (snapNext) {
            frequency.reset(s.frequencyHz); fine.reset(s.fineHz); width.reset(s.width); mix.reset(s.mix);
            snapNext = false;
        }
        frequency.setTarget(s.frequencyHz); fine.setTarget(s.fineHz); width.setTarget(s.width); mix.setTarget(s.mix);
        for (int i = 0; i < samples; ++i) {
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            const double hz = std::clamp(frequency.advance(1) + fine.advance(1), 0.0, rate * .45);
            const double stereo = width.advance(1), amount = mix.advance(1);
            const double carrierL = std::sin(phase);
            const double carrierR = std::sin(phase + stereo * pi);
            left[i] = static_cast<float>(dryL + amount * (dryL * carrierL - dryL));
            right[i] = static_cast<float>(dryR + amount * (dryR * carrierR - dryR));
            phase += 2 * pi * hz / rate;
            if (phase >= 2 * pi) phase -= 2 * pi;
        }
    }
private:
    double rate{44100}, phase{};
    Smoother frequency, fine, width, mix;
    bool snapNext{true};
};

// Mastering-friendly soft clip without oversampling. Drive into a tanh knee scaled
// to a ceiling (dB); distinct from the oversampled Saturator and asymmetric Overdrive.
class SoftClipper {
public:
    struct Settings { double driveDb{6}, ceilingDb{-0.3}, mix{1}, outputDb{}; };
    void prepare(double sampleRate) noexcept {
        const double rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        for (auto* control : {&drive, &ceiling, &mix, &output}) control->configure(rate, 10);
        reset();
    }
    void reset() noexcept { snapNext = true; }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.driveDb = bounded(s.driveDb, 0, 36, 6);
        s.ceilingDb = bounded(s.ceilingDb, -24, 0, -0.3);
        s.mix = bounded(s.mix, 0, 1, 1);
        s.outputDb = bounded(s.outputDb, -24, 12, 0);
        if (snapNext) {
            drive.reset(s.driveDb); ceiling.reset(s.ceilingDb); mix.reset(s.mix); output.reset(s.outputDb);
            snapNext = false;
        }
        drive.setTarget(s.driveDb); ceiling.setTarget(s.ceilingDb); mix.setTarget(s.mix); output.setTarget(s.outputDb);
        for (int i = 0; i < samples; ++i) {
            const double gain = dbToGain(drive.advance(1));
            const double ceilLin = dbToGain(ceiling.advance(1));
            const double amount = mix.advance(1), trim = dbToGain(output.advance(1));
            for (float* sample : {left + i, right + i}) {
                const double dry = finite(*sample) ? *sample : 0;
                const double driven = dry * gain;
                const double wet = ceilLin * std::tanh(driven / std::max(ceilLin, 1.0e-6)) * trim;
                *sample = static_cast<float>(dry + amount * (wet - dry));
            }
        }
    }
private:
    Smoother drive, ceiling, mix, output;
    bool snapNext{true};
};

// Vinyl / wow & flutter character: short delay modulated by slow wow and faster flutter
// LFOs, plus optional filtered crackle noise (Ableton Vinyl Distortion lite).
class Vinyl {
public:
    struct Settings { double wow{0.35}, flutter{0.2}, noise{0.15}, mix{0.5}; };
    static constexpr double baseDelayMs = 8.0, wowMs = 3.0, flutterMs = 0.45, tailSeconds = 0.02;
    void prepare(double sampleRate) {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        const int capacity = static_cast<int>(std::ceil(rate * (baseDelayMs + wowMs + flutterMs) * 0.001)) + 16;
        leftLine.prepare(capacity); rightLine.prepare(capacity);
        for (auto* control : {&wow, &flutter, &noise, &mix}) control->configure(rate, 25);
        noiseTone = 1.0 - std::exp(-2.0 * pi * 1800.0 / rate);
        reset();
    }
    void reset() noexcept {
        leftLine.clear(); rightLine.clear();
        wowPhase = flutterPhase = 0; noiseState = 0; noiseFilter = 0; snapNext = true;
    }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.wow = bounded(s.wow, 0, 1, 0.35);
        s.flutter = bounded(s.flutter, 0, 1, 0.2);
        s.noise = bounded(s.noise, 0, 1, 0.15);
        s.mix = bounded(s.mix, 0, 1, 0.5);
        if (snapNext) {
            wow.reset(s.wow); flutter.reset(s.flutter); noise.reset(s.noise); mix.reset(s.mix);
            snapNext = false;
        }
        wow.setTarget(s.wow); flutter.setTarget(s.flutter); noise.setTarget(s.noise); mix.setTarget(s.mix);
        const double baseDelay = rate * baseDelayMs * 0.001;
        for (int i = 0; i < samples; ++i) {
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            const double wowAmt = wow.advance(1), flutterAmt = flutter.advance(1);
            const double noiseAmt = noise.advance(1), amount = mix.advance(1);
            const double delay = baseDelay
                + rate * 0.001 * wowMs * wowAmt * std::sin(wowPhase)
                + rate * 0.001 * flutterMs * flutterAmt * std::sin(flutterPhase);
            leftLine.push(static_cast<float>(dryL));
            rightLine.push(static_cast<float>(dryR));
            const double wetL = leftLine.read(delay), wetR = rightLine.read(delay);
            // xorshift32 white noise, then a gentle low-pass for vinyl crackle colour.
            noiseState ^= noiseState << 13; noiseState ^= noiseState >> 17; noiseState ^= noiseState << 5;
            if (noiseState == 0) noiseState = 0xA5A5A5A5u;
            const double white = (static_cast<double>(noiseState) / 4294967295.0) * 2.0 - 1.0;
            noiseFilter += noiseTone * (white - noiseFilter);
            const double crackle = noiseFilter * noiseAmt * 0.08;
            left[i] = static_cast<float>(dryL + amount * (wetL + crackle - dryL));
            right[i] = static_cast<float>(dryR + amount * (wetR + crackle * 0.85 - dryR));
            wowPhase += 2 * pi * 0.65 / rate; if (wowPhase >= 2 * pi) wowPhase -= 2 * pi;
            flutterPhase += 2 * pi * 12.0 / rate; if (flutterPhase >= 2 * pi) flutterPhase -= 2 * pi;
        }
    }
private:
    FractionalDelayLine leftLine, rightLine;
    double rate{44100}, wowPhase{}, flutterPhase{}, noiseTone{}, noiseFilter{};
    std::uint32_t noiseState{0xC001D00Du};
    Smoother wow, flutter, noise, mix;
    bool snapNext{true};
};

// Auto Filter: MultimodeFilter response with a free-running LFO on log-frequency
// (Ableton Auto Filter lite). Depth is bipolar octaves around the centre cutoff.
// Zero mix / zero depth leave the filter path exact; mode/slope switches clear state.
class AutoFilter {
public:
    enum class Shape { sine, triangle };
    struct Settings {
        FilterMode mode{FilterMode::lowPass};
        bool steep{false};
        double frequency{1000}, resonance{MultimodeFilter::butterworthQ};
        double rateHz{1}, depthOctaves{1};
        Shape shape{Shape::sine};
        double mix{1}, outputDb{};
    };
    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        for (auto* control : {&frequency, &resonance, &lfoRate, &depth, &mix, &output}) control->configure(rate, 20);
        reset();
    }
    void reset() noexcept {
        for (auto& c : state) for (auto& s : c) s = {};
        phase = 0; mode = FilterMode::lowPass; steep = false; snapNext = true; redesign(1000, MultimodeFilter::butterworthQ);
    }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
        s.frequency = bounded(s.frequency, 20, 20000, 1000);
        s.resonance = bounded(s.resonance, 0.1, 20, MultimodeFilter::butterworthQ);
        s.rateHz = bounded(s.rateHz, .05, 20, 1);
        s.depthOctaves = bounded(s.depthOctaves, 0, 4, 1);
        s.mix = bounded(s.mix, 0, 1, 1);
        s.outputDb = bounded(s.outputDb, -12, 12, 0);
        if (snapNext) {
            frequency.reset(std::log(s.frequency)); resonance.reset(s.resonance);
            lfoRate.reset(s.rateHz); depth.reset(s.depthOctaves); mix.reset(s.mix); output.reset(s.outputDb);
            mode = s.mode; steep = s.steep; snapNext = false;
            redesign(s.frequency, s.resonance);
        }
        if (s.mode != mode || s.steep != steep) {
            mode = s.mode; steep = s.steep;
            for (auto& c : state) for (auto& st : c) st = {};
        }
        frequency.setTarget(std::log(s.frequency)); resonance.setTarget(s.resonance);
        lfoRate.setTarget(s.rateHz); depth.setTarget(s.depthOctaves); mix.setTarget(s.mix); output.setTarget(s.outputDb);
        for (int i = 0; i < samples; ++i) {
            const double centre = std::exp(frequency.advance(1));
            const double q = resonance.advance(1);
            const double speed = lfoRate.advance(1), octaves = depth.advance(1);
            const double amount = mix.advance(1), gain = dbToGain(output.advance(1));
            const double wave = s.shape == Shape::triangle ? triangle(phase) : std::sin(phase);
            const double hz = std::clamp(centre * std::pow(2.0, octaves * wave), 20.0, rate * .45);
            redesign(hz, q);
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            double wetL = state[0][0].process(coeffs[0], dryL), wetR = state[1][0].process(coeffs[0], dryR);
            if (steep) { wetL = state[0][1].process(coeffs[1], wetL); wetR = state[1][1].process(coeffs[1], wetR); }
            left[i] = static_cast<float>((dryL * (1.0 - amount) + wetL * amount) * gain);
            right[i] = static_cast<float>((dryR * (1.0 - amount) + wetR * amount) * gain);
            phase += 2 * pi * speed / rate; if (phase >= 2 * pi) phase -= 2 * pi;
        }
    }
private:
    static double triangle(double p) noexcept {
        const double x = p / pi; // 0..2
        return x < 1.0 ? 2.0 * x - 1.0 : 3.0 - 2.0 * x;
    }
    void redesign(double hz, double q) noexcept {
        const auto stages = MultimodeFilter::stageQ(steep, q);
        coeffs[0] = designFilter(mode, hz, stages[0], rate);
        coeffs[1] = designFilter(mode, hz, stages[1], rate);
    }
    double rate{44100}, phase{};
    Smoother frequency, resonance, lfoRate, depth, mix, output;
    FilterMode mode{FilterMode::lowPass};
    bool steep{false}, snapNext{true};
    std::array<BiquadCoefficients, 2> coeffs{};
    std::array<std::array<BiquadState, 2>, 2> state{};
};

// Cabinet / Amp: tube-ish asymmetric drive into a speaker-cabinet filter bank
// (Ableton Amp+Cabinet lite). No IR load and no fixed latency — dry and wet share
// the sample index. Cab type sets high-pass / low-pass / presence; tone tilts the
// presence shelf; character picks the soft-clip hardness.
class CabinetAmp {
public:
    enum class Character { clean, crunch, hot };
    enum class Cab { closed1x12, closed2x12, closed4x12, openBack };
    struct Settings {
        double driveDb{18};
        Character character{Character::crunch};
        Cab cab{Cab::closed2x12};
        double tone{0.55}; // 0 dull … 1 bright presence
        double mix{1}, outputDb{};
    };
    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        for (auto* control : {&drive, &tone, &mix, &output}) control->configure(rate, 12);
        ready = true; reset();
    }
    void reset() noexcept {
        for (auto& c : highPass) c = {};
        for (auto& c : lowPass) c = {};
        for (auto& c : presence) c = {};
        character = Character::crunch; cab = Cab::closed2x12; lastTone = -1;
        snapNext = true; redesign();
    }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (!ready || samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
        };
        s.driveDb = bounded(s.driveDb, 0, 40, 18);
        s.tone = bounded(s.tone, 0, 1, 0.55);
        s.mix = bounded(s.mix, 0, 1, 1);
        s.outputDb = bounded(s.outputDb, -24, 12, 0);
        if (snapNext) {
            drive.reset(s.driveDb); tone.reset(s.tone); mix.reset(s.mix); output.reset(s.outputDb);
            character = s.character; cab = s.cab; snapNext = false; redesign();
        }
        if (s.character != character || s.cab != cab) {
            character = s.character; cab = s.cab;
            for (auto& c : highPass) c = {};
            for (auto& c : lowPass) c = {};
            for (auto& c : presence) c = {};
            redesign();
        }
        drive.setTarget(s.driveDb); tone.setTarget(s.tone); mix.setTarget(s.mix); output.setTarget(s.outputDb);
        for (int i = 0; i < samples; ++i) {
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            const double gain = dbToGain(drive.advance(1));
            const double amount = mix.advance(1), trim = dbToGain(output.advance(1));
            const double toneAmt = tone.advance(1);
            if (toneAmt != lastTone) { lastTone = toneAmt; redesignPresence(toneAmt); }
            double wetL = shape(dryL * gain), wetR = shape(dryR * gain);
            wetL = highPass[0].process(hpCoeffs, wetL);
            wetR = highPass[1].process(hpCoeffs, wetR);
            wetL = lowPass[0].process(lpCoeffs, wetL);
            wetR = lowPass[1].process(lpCoeffs, wetR);
            wetL = presence[0].process(presenceCoeffs, wetL);
            wetR = presence[1].process(presenceCoeffs, wetR);
            // Presence can lift peaks above the amp curve; a light tanh keeps the wet path bounded.
            wetL = std::tanh(wetL); wetR = std::tanh(wetR);
            left[i] = static_cast<float>((dryL * (1.0 - amount) + wetL * amount) * trim);
            right[i] = static_cast<float>((dryR * (1.0 - amount) + wetR * amount) * trim);
        }
    }
private:
    struct CabShape { double highPassHz, lowPassHz, presenceHz, presenceDb; };
    static CabShape shapeFor(Cab c) noexcept {
        switch (c) {
            case Cab::closed1x12: return {95, 6200, 3200, 3.5};
            case Cab::closed4x12: return {55, 4800, 2200, 2.0};
            case Cab::openBack: return {110, 8500, 4000, 1.5};
            default: return {70, 5500, 2800, 2.8}; // 2x12
        }
    }
    double shape(double x) const noexcept {
        // Clean ≈ gentle tanh; crunch adds even harmonics; hot is harder.
        switch (character) {
            case Character::clean: return std::tanh(x);
            case Character::hot: {
                const double y = x >= 0 ? std::tanh(1.6 * x) : std::tanh(2.2 * x) / 1.15;
                return y;
            }
            default: { // crunch
                const double y = x >= 0 ? std::tanh(x) : std::tanh(1.45 * x) / 1.45;
                return y;
            }
        }
    }
    void redesign() noexcept {
        const auto band = shapeFor(cab);
        hpCoeffs = designFilter(FilterMode::highPass, band.highPassHz, MultimodeFilter::butterworthQ, rate);
        lpCoeffs = designFilter(FilterMode::lowPass, band.lowPassHz, MultimodeFilter::butterworthQ, rate);
        redesignPresence(tone.value());
    }
    void redesignPresence(double toneAmt) noexcept {
        const auto band = shapeFor(cab);
        // Tone 0 → −6 dB dull, 0.55 → cab default presence, 1 → +6 dB bright.
        const double presenceDb = band.presenceDb + (toneAmt - 0.55) * (12.0 / 0.55);
        presenceCoeffs = designBiquad(BiquadKind::peak, band.presenceHz, presenceDb, 0.9, rate);
    }
    double rate{44100}, lastTone{-1};
    Smoother drive, tone, mix, output;
    Character character{Character::crunch};
    Cab cab{Cab::closed2x12};
    BiquadCoefficients hpCoeffs{}, lpCoeffs{}, presenceCoeffs{};
    std::array<BiquadState, 2> highPass{}, lowPass{}, presence{};
    bool ready{}, snapNext{true};
};

// Beat Repeat: tempo-synced grid capture and gated looping (Ableton Beat Repeat–inspired).
// Each interval locks the preceding grid chunk, then loops it for `gate` of the interval
// with optional pitch variation on successive loops. Dry and wet share the sample index
// (no fixed latency). Mix is smoothed; gate edges use a short linear fade.
inline constexpr std::array<double, 8> beatRepeatBeats{0.125, 0.25, 0.5, 1.0 / 3.0, 1.0, 2.0, 4.0, 8.0};
inline double beatRepeatIntervalSamples(int division, double bpm, double sampleRate) noexcept {
    const double beats = beatRepeatBeats[static_cast<std::size_t>(std::clamp(division, 0, static_cast<int>(beatRepeatBeats.size()) - 1))];
    const double seconds = 60.0 / std::clamp(bpm, 20.0, 400.0) * beats;
    return std::max(2.0, seconds * sampleRate);
}

class BeatRepeat {
public:
    struct Settings {
        int interval{1}; // index into beatRepeatBeats (default 1/16)
        double gate{0.5}; // 0..1 fraction of the interval that loops the capture
        double variation{0}; // 0..1 pitch chaos on successive loops
        double mix{0.5};
        double bpm{120};
    };
    static constexpr double maxSeconds = 4.0;
    static constexpr int fadeSamples = 64;

    void prepare(double sampleRate) {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        capacity = std::max(8, static_cast<int>(std::ceil(maxSeconds * rate)) + 8);
        historyL.assign(static_cast<std::size_t>(capacity), 0.0f);
        historyR.assign(static_cast<std::size_t>(capacity), 0.0f);
        sliceL.assign(static_cast<std::size_t>(capacity), 0.0f);
        sliceR.assign(static_cast<std::size_t>(capacity), 0.0f);
        mix.configure(rate, 12);
        ready = true;
        reset();
    }
    void reset() noexcept {
        std::fill(historyL.begin(), historyL.end(), 0.0f);
        std::fill(historyR.begin(), historyR.end(), 0.0f);
        std::fill(sliceL.begin(), sliceL.end(), 0.0f);
        std::fill(sliceR.begin(), sliceR.end(), 0.0f);
        write = 0; filled = 0; intervalPos = 0; sliceLen = 0;
        playPos = 0; playRate = 1; rng = 0xA341316Cu; snapNext = true;
    }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (!ready || samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
        };
        s.interval = std::clamp(s.interval, 0, static_cast<int>(beatRepeatBeats.size()) - 1);
        s.gate = bounded(s.gate, 0, 1, 0.5);
        s.variation = bounded(s.variation, 0, 1, 0);
        s.mix = bounded(s.mix, 0, 1, 0.5);
        s.bpm = bounded(s.bpm, 20, 400, 120);
        const int intervalLen = std::clamp(static_cast<int>(std::lround(beatRepeatIntervalSamples(s.interval, s.bpm, rate))),
                                           2, capacity);
        intervalSize = intervalLen;
        if (snapNext) {
            mix.reset(s.mix);
            snapNext = false;
            capture(intervalLen);
            playPos = 0;
            playRate = 1;
            intervalPos = 0;
        }
        mix.setTarget(s.mix);
        for (int i = 0; i < samples; ++i) {
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            historyL[static_cast<std::size_t>(write)] = static_cast<float>(dryL);
            historyR[static_cast<std::size_t>(write)] = static_cast<float>(dryR);
            write = write + 1 == capacity ? 0 : write + 1;
            if (filled < capacity) ++filled;

            if (intervalPos == 0) {
                capture(intervalLen);
                playPos = 0;
                playRate = variationRate(s.variation);
            }

            const int gateLen = static_cast<int>(std::lround(s.gate * static_cast<double>(intervalLen)));
            double wetL = dryL, wetR = dryR;
            if (gateLen > 0 && sliceLen > 0 && intervalPos < gateLen) {
                readSlice(playPos, wetL, wetR);
                double edge = 1.0;
                const int fade = std::min(fadeSamples, std::max(1, gateLen / 4));
                if (intervalPos < fade) edge = static_cast<double>(intervalPos) / static_cast<double>(fade);
                const int fromEnd = gateLen - intervalPos;
                if (fromEnd < fade) edge = std::min(edge, static_cast<double>(fromEnd) / static_cast<double>(fade));
                wetL = dryL + edge * (wetL - dryL);
                wetR = dryR + edge * (wetR - dryR);
                playPos += playRate;
                while (playPos >= static_cast<double>(sliceLen) && sliceLen > 0) {
                    playPos -= static_cast<double>(sliceLen);
                    playRate = variationRate(s.variation);
                }
            }

            const double amount = mix.advance(1);
            left[i] = static_cast<float>(dryL * (1.0 - amount) + wetL * amount);
            right[i] = static_cast<float>(dryR * (1.0 - amount) + wetR * amount);

            ++intervalPos;
            if (intervalPos >= intervalLen) intervalPos = 0;
        }
    }
    // How far the sound has got through the current interval, 0..1 (on the audio thread, after process).
    double intervalProgress() const noexcept { return intervalSize > 0 ? static_cast<double>(intervalPos) / intervalSize : 0.0; }
private:
    void capture(int len) noexcept {
        sliceLen = std::clamp(len, 1, std::max(1, filled));
        for (int i = 0; i < sliceLen; ++i) {
            int index = write - sliceLen + i;
            while (index < 0) index += capacity;
            sliceL[static_cast<std::size_t>(i)] = historyL[static_cast<std::size_t>(index)];
            sliceR[static_cast<std::size_t>(i)] = historyR[static_cast<std::size_t>(index)];
        }
    }
    void readSlice(double pos, double& outL, double& outR) const noexcept {
        if (sliceLen <= 0) { outL = outR = 0; return; }
        pos = std::clamp(pos, 0.0, static_cast<double>(sliceLen - 1));
        const int i0 = static_cast<int>(pos);
        const int i1 = i0 + 1 < sliceLen ? i0 + 1 : 0;
        const double t = pos - i0;
        const double l0 = sliceL[static_cast<std::size_t>(i0)], l1 = sliceL[static_cast<std::size_t>(i1)];
        const double r0 = sliceR[static_cast<std::size_t>(i0)], r1 = sliceR[static_cast<std::size_t>(i1)];
        outL = l0 + t * (l1 - l0);
        outR = r0 + t * (r1 - r0);
    }
    double variationRate(double variation) noexcept {
        if (variation <= 0) return 1.0;
        rng = rng * 1664525u + 1013904223u;
        // Map to one of five discrete ratios centred on 1.0; scale by variation.
        const int step = static_cast<int>((rng >> 16) % 5) - 2; // -2..+2
        return 1.0 + variation * 0.12 * static_cast<double>(step);
    }
    double rate{44100};
    int capacity{8}, write{}, filled{}, intervalPos{}, sliceLen{}, intervalSize{};
    double playPos{}, playRate{1};
    std::uint32_t rng{0xA341316Cu};
    Smoother mix;
    std::vector<float> historyL, historyR, sliceL, sliceR;
    bool ready{}, snapNext{true};
};

// Grain Delay: delay-line grains with Hann windows (Ableton Grain Delay–inspired lite).
// Parameters: grain size, pitch (with per-grain scatter), density, mix. Dry and wet share
// the sample index (no fixed latency). Storage is prepared up front; process() is RT-safe.
class GrainDelay {
public:
    struct Settings {
        double sizeMs{40};   // 1..150
        double pitch{0};     // -12..+12 semitones (base transpose)
        double density{0.5}; // 0..1 spawn density / overlap
        double mix{0.5};
    };
    static constexpr double maxGrainMs = 150.0;
    static constexpr double maxHistorySeconds = 0.5;
    static constexpr int maxVoices = 16;
    static constexpr double scatterSemitones = 4.0; // ± scatter scaled by density
    static constexpr double lookbackMs = 20.0;       // grain start offset behind the write head

    void prepare(double sampleRate) {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 192000.0) : 44100.0;
        capacity = std::max(8, static_cast<int>(std::ceil(maxHistorySeconds * rate)) + 8);
        historyL.assign(static_cast<std::size_t>(capacity), 0.0f);
        historyR.assign(static_cast<std::size_t>(capacity), 0.0f);
        mix.configure(rate, 12);
        ready = true;
        reset();
    }
    void reset() noexcept {
        std::fill(historyL.begin(), historyL.end(), 0.0f);
        std::fill(historyR.begin(), historyR.end(), 0.0f);
        write = 0; filled = 0; spawnCountdown = 0; rng = 0xC2B2AE35u; snapNext = true;
        for (auto& g : grains) g = {};
    }
    void process(float* left, float* right, int samples, Settings s) noexcept {
        if (!ready || samples <= 0) return;
        const auto bounded = [](double v, double lo, double hi, double def) {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
        };
        s.sizeMs = bounded(s.sizeMs, 1, maxGrainMs, 40);
        s.pitch = bounded(s.pitch, -12, 12, 0);
        s.density = bounded(s.density, 0, 1, 0.5);
        s.mix = bounded(s.mix, 0, 1, 0.5);
        const int grainLen = std::clamp(static_cast<int>(std::lround(s.sizeMs * 0.001 * rate)), 2, capacity - 2);
        // Density 0 → ~2 grains/s, 1 → near-continuous overlap (~1/grainLen).
        const double spawnHz = 2.0 + s.density * (std::max(4.0, rate / static_cast<double>(grainLen)) - 2.0);
        const double spawnInterval = rate / spawnHz;
        if (snapNext) {
            mix.reset(s.mix);
            snapNext = false;
            spawnCountdown = 0;
        }
        mix.setTarget(s.mix);
        for (int i = 0; i < samples; ++i) {
            const double dryL = finite(left[i]) ? left[i] : 0, dryR = finite(right[i]) ? right[i] : 0;
            historyL[static_cast<std::size_t>(write)] = static_cast<float>(dryL);
            historyR[static_cast<std::size_t>(write)] = static_cast<float>(dryR);
            write = write + 1 == capacity ? 0 : write + 1;
            if (filled < capacity) ++filled;

            if (spawnCountdown <= 0) {
                spawnGrain(grainLen, s.pitch, s.density);
                spawnCountdown += spawnInterval;
            }
            spawnCountdown -= 1.0;

            double wetL = 0, wetR = 0;
            int active = 0;
            for (auto& g : grains) {
                if (!g.on) continue;
                ++active;
                const double env = hann(g.age / static_cast<double>(std::max(1, g.length - 1)));
                double sampleL = 0, sampleR = 0;
                readAt(g.pos, sampleL, sampleR);
                wetL += sampleL * env;
                wetR += sampleR * env;
                g.pos += g.rate;
                while (g.pos >= capacity) g.pos -= capacity;
                while (g.pos < 0) g.pos += capacity;
                ++g.age;
                if (g.age >= g.length) g.on = false;
            }
            // Keep overlapping grains near one-grain level.
            if (active > 1) {
                const double scale = 1.0 / std::sqrt(static_cast<double>(active));
                wetL *= scale; wetR *= scale;
            }

            const double amount = mix.advance(1);
            left[i] = static_cast<float>(dryL * (1.0 - amount) + wetL * amount);
            right[i] = static_cast<float>(dryR * (1.0 - amount) + wetR * amount);
        }
    }
private:
    struct Grain {
        bool on{};
        int age{}, length{};
        double pos{}, rate{1};
    };
    static double hann(double t) noexcept {
        t = std::clamp(t, 0.0, 1.0);
        return 0.5 - 0.5 * std::cos(2.0 * pi * t);
    }
    void spawnGrain(int length, double pitchSemitones, double density) noexcept {
        int slot = -1;
        for (int i = 0; i < maxVoices; ++i) if (!grains[static_cast<std::size_t>(i)].on) { slot = i; break; }
        if (slot < 0) {
            // Steal the oldest (highest age fraction).
            double worst = -1;
            for (int i = 0; i < maxVoices; ++i) {
                const auto& g = grains[static_cast<std::size_t>(i)];
                const double progress = g.length > 0 ? static_cast<double>(g.age) / static_cast<double>(g.length) : 1;
                if (progress > worst) { worst = progress; slot = i; }
            }
        }
        auto& g = grains[static_cast<std::size_t>(slot)];
        g.on = true; g.age = 0; g.length = length;
        // Start a short lookback behind the newest sample so pitch playback has room.
        const int lookback = std::clamp(static_cast<int>(std::lround(lookbackMs * 0.001 * rate)), 2, std::max(2, filled - 1));
        g.pos = static_cast<double>(write - 1 - lookback);
        while (g.pos < 0) g.pos += capacity;
        rng = rng * 1664525u + 1013904223u;
        const double unit = static_cast<double>(rng >> 8) / static_cast<double>(1u << 24); // ~0..1
        const double scatter = (unit * 2.0 - 1.0) * scatterSemitones * density;
        g.rate = std::pow(2.0, (pitchSemitones + scatter) / 12.0);
    }
    void readAt(double index, double& outL, double& outR) const noexcept {
        if (filled < 2) { outL = outR = 0; return; }
        while (index < 0) index += capacity;
        while (index >= capacity) index -= capacity;
        const int i0 = static_cast<int>(index);
        const int i1 = i0 + 1 < capacity ? i0 + 1 : 0;
        const double t = index - i0;
        const double l0 = historyL[static_cast<std::size_t>(i0)], l1 = historyL[static_cast<std::size_t>(i1)];
        const double r0 = historyR[static_cast<std::size_t>(i0)], r1 = historyR[static_cast<std::size_t>(i1)];
        outL = l0 + t * (l1 - l0);
        outR = r0 + t * (r1 - r0);
    }
    double rate{44100}, spawnCountdown{};
    int capacity{8}, write{}, filled{};
    std::uint32_t rng{0xC2B2AE35u};
    Smoother mix;
    std::array<Grain, maxVoices> grains{};
    std::vector<float> historyL, historyR;
    bool ready{}, snapNext{true};
};

// Drum bus: a combined channel strip for drums. Soft saturation warms the signal,
// a simple stereo-linked compressor glues the kit, an envelope-based transient
// control adds or removes punch, and a low shelf adds weight underneath.
class DrumBus {
public:
    struct Settings {
        double driveDb{6}, crunch{.5};
        double thresholdDb{-12}, ratio{3}, attackMs{10}, releaseMs{80};
        double transients{};
        double boomHz{80}, boomDb{};
        double mix{1}, outputDb{};
    };

    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 44100.0;
        detectorFall = std::exp(-1.0 / (5.0 * 0.001 * rate));
        for (auto* s : {&drive, &crunch, &transients, &boomDb, &mixCtl, &output})
            s->configure(rate, 10);
        const auto coeff = [this](double ms) { return std::exp(-1.0 / (ms * .001 * rate)); };
        fastRise = coeff(.3); fastFall = coeff(15);
        slowRise = coeff(10); slowFall = coeff(100);
        ready = true; reset();
    }

    // The gain the compressor is holding back now, in dB. Audio thread.
    double heldBackDb() const noexcept { return reductionDb; }
    void reset() noexcept {
        envelope = 0; reductionDb = 0;
        fast = slow = 0;
        for (auto& ch : shelf) ch = {};
        snapNext = true;
    }

    void process(float* left, float* right, int count, Settings s) noexcept {
        if (!ready || count <= 0) return;
        const auto bound = [](double v, double lo, double hi, double def) {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
        };
        s.driveDb    = bound(s.driveDb, 0, 24, 6);
        s.crunch     = bound(s.crunch, 0, 1, .5);
        s.thresholdDb= bound(s.thresholdDb, -40, 0, -12);
        s.ratio      = bound(s.ratio, 1, 20, 3);
        s.attackMs   = bound(s.attackMs, 0.1, 100, 10);
        s.releaseMs  = bound(s.releaseMs, 10, 500, 80);
        s.transients = bound(s.transients, -1, 1, 0);
        s.boomHz     = bound(s.boomHz, 30, 200, 80);
        s.boomDb     = bound(s.boomDb, -12, 12, 0);
        s.mix        = bound(s.mix, 0, 1, 1);
        s.outputDb   = bound(s.outputDb, -24, 12, 0);

        if (snapNext) {
            drive.reset(s.driveDb); crunch.reset(s.crunch); transients.reset(s.transients);
            boomDb.reset(s.boomDb); mixCtl.reset(s.mix); output.reset(s.outputDb);
            snapNext = false;
        }
        drive.setTarget(s.driveDb); crunch.setTarget(s.crunch); transients.setTarget(s.transients);
        boomDb.setTarget(s.boomDb); mixCtl.setTarget(s.mix); output.setTarget(s.outputDb);

        const double attack = std::exp(-1.0 / (std::max(s.attackMs, 0.1) * 0.001 * rate));
        const double release = std::exp(-1.0 / (std::max(s.releaseMs, 10.0) * 0.001 * rate));

        for (int i = 0; i < count; ++i) {
            const double dryL = finite(left[i]) ? left[i] : 0;
            const double dryR = finite(right[i]) ? right[i] : 0;

            const double driveGain = dbToGain(drive.advance(1));
            const double cr = crunch.advance(1);
            auto saturate = [cr](double x) {
                const double soft = std::tanh(x);
                const double hard = std::clamp(x, -1.0, 1.0);
                return soft * (1.0 - cr) + hard * cr;
            };
            double wetL = saturate(dryL * driveGain);
            double wetR = saturate(dryR * driveGain);

            const double peak = std::max(std::abs(wetL), std::abs(wetR));
            envelope = std::max(peak, envelope * detectorFall);
            const double levelDb = envelope > 1e-6 ? gainToDb(envelope) : -120.0;
            const double wanted = compressorReductionDb(levelDb, s.thresholdDb, s.ratio, 6.0);
            const double coeff = wanted > reductionDb ? attack : release;
            reductionDb = coeff * reductionDb + (1.0 - coeff) * wanted;
            if (reductionDb < 1e-9) reductionDb = 0;
            const double compGain = dbToGain(-reductionDb);
            wetL *= compGain; wetR *= compGain;

            const double level = std::max(std::abs(wetL), std::abs(wetR));
            auto follow = [level](double cur, double rise, double fall) {
                const double c = level > cur ? rise : fall;
                const double next = level + c * (cur - level);
                return next < 1e-15 ? 0.0 : next;
            };
            fast = follow(fast, fastRise, fastFall);
            slow = follow(slow, slowRise, slowFall);
            const double onset = std::clamp((fast - slow) / std::max(fast, 1e-9), 0.0, 1.0);
            const double trans = transients.advance(1);
            const double transGain = dbToGain(trans * 6.0 * onset);
            wetL *= transGain; wetR *= transGain;

            const double bDb = boomDb.advance(1);
            if (std::abs(bDb) > 0.01) {
                const auto coeffs = designBiquad(BiquadKind::lowShelf, s.boomHz, bDb, 0.7, rate);
                for (int c = 0; c < 2; ++c) {
                    double* wet = c == 0 ? &wetL : &wetR;
                    *wet = shelf[static_cast<std::size_t>(c)].process(coeffs, *wet);
                }
            }

            const double m = mixCtl.advance(1);
            const double g = dbToGain(output.advance(1));
            left[i]  = static_cast<float>((dryL * (1.0 - m) + wetL * m) * g);
            right[i] = static_cast<float>((dryR * (1.0 - m) + wetR * m) * g);
        }
    }

private:
    double rate{44100};
    double detectorFall{}, envelope{}, reductionDb{};
    double fast{}, slow{}, fastRise{}, fastFall{}, slowRise{}, slowFall{};
    std::array<BiquadState, 2> shelf{};
    Smoother drive, crunch, transients, boomDb, mixCtl, output;
    bool ready{}, snapNext{true};
};

// Super-delay with feedback filtering (highpass + lowpass in the feedback path),
// LFO modulation on the delay tap for chorus-like wobble, stereo spread and
// dry/wet mix. The delay buffer uses FractionalDelayLine; the feedback path
// uses BiquadState with designFilter for HP/LP filtering.
class Echo {
public:
    struct Settings {
        double timeMs{350}, feedback{0.4};
        double hpHz{80}, lpHz{12000};
        double modRateHz{0.5}, modDepth{0.3};
        double spread{0.5}, mix{0.3};
    };
    static constexpr double maxDelayMs = 2000.0;

    void prepare(double sampleRate) {
        rate = sampleRate;
        const int capacity = static_cast<int>(std::ceil(maxDelayMs * 0.001 * rate)) + 8;
        lineL.prepare(capacity); lineR.prepare(capacity);
        time.configure(rate, 40); fb.configure(rate, 10);
        hpFreq.configure(rate, 10); lpFreq.configure(rate, 10);
        modRate.configure(rate, 10); modDep.configure(rate, 10);
        sprd.configure(rate, 10); wet.configure(rate, 10);
        reset();
    }
    void reset() noexcept {
        lineL.clear(); lineR.clear();
        hpL = hpR = {}; lpL = lpR = {};
        lfoPhase = 0;
        snapNext = true;
    }

    void process(float* left, float* right, int count, const Settings& s) noexcept {
        time.setTarget(std::clamp(s.timeMs, 1.0, maxDelayMs));
        fb.setTarget(std::clamp(s.feedback, 0.0, 0.95));
        hpFreq.setTarget(std::clamp(s.hpHz, 20.0, 2000.0));
        lpFreq.setTarget(std::clamp(s.lpHz, 200.0, 20000.0));
        modRate.setTarget(std::clamp(s.modRateHz, 0.01, 20.0));
        modDep.setTarget(std::clamp(s.modDepth, 0.0, 1.0));
        sprd.setTarget(std::clamp(s.spread, 0.0, 1.0));
        wet.setTarget(std::clamp(s.mix, 0.0, 1.0));
        if (snapNext) {
            time.reset(std::clamp(s.timeMs, 1.0, maxDelayMs));
            fb.reset(std::clamp(s.feedback, 0.0, 0.95));
            hpFreq.reset(std::clamp(s.hpHz, 20.0, 2000.0));
            lpFreq.reset(std::clamp(s.lpHz, 200.0, 20000.0));
            modRate.reset(std::clamp(s.modRateHz, 0.01, 20.0));
            modDep.reset(std::clamp(s.modDepth, 0.0, 1.0));
            sprd.reset(std::clamp(s.spread, 0.0, 1.0));
            wet.reset(std::clamp(s.mix, 0.0, 1.0));
            snapNext = false;
        }

        const double phaseInc = 1.0 / rate;
        for (int i = 0; i < count; ++i) {
            const double t = time.advance(1);
            const double feedback = fb.advance(1);
            const double hp = hpFreq.advance(1);
            const double lp = lpFreq.advance(1);
            const double mRate = modRate.advance(1);
            const double mDep = modDep.advance(1);
            const double spread = sprd.advance(1);
            const double amount = wet.advance(1);

            const double delaySamples = t * 0.001 * rate;
            const double maxMod = std::min(delaySamples * 0.3, 0.003 * rate);
            const double lfoL = std::sin(2.0 * pi * lfoPhase);
            const double lfoR = std::sin(2.0 * pi * (lfoPhase + 0.25 * spread));
            const double modL = delaySamples + lfoL * mDep * maxMod;
            const double modR = delaySamples + lfoR * mDep * maxMod;
            lfoPhase += mRate * phaseInc;
            if (lfoPhase >= 1.0) lfoPhase -= 1.0;

            const double tapL = lineL.readLinear(std::max(modL, 2.0));
            const double tapR = lineR.readLinear(std::max(modR, 2.0));

            const auto hpCoeffs = designFilter(FilterMode::highPass, hp, 0.707, rate);
            const auto lpCoeffs = designFilter(FilterMode::lowPass, lp, 0.707, rate);
            const double filtL = lpL.process(lpCoeffs, hpL.process(hpCoeffs, tapL));
            const double filtR = lpR.process(lpCoeffs, hpR.process(hpCoeffs, tapR));

            const double dryL = finite(left[i]) ? static_cast<double>(left[i]) : 0.0;
            const double dryR = finite(right[i]) ? static_cast<double>(right[i]) : 0.0;

            const double crossL = filtL * (1.0 - spread * 0.5) + filtR * (spread * 0.5);
            const double crossR = filtR * (1.0 - spread * 0.5) + filtL * (spread * 0.5);

            lineL.push(static_cast<float>(dryL + crossL * feedback));
            lineR.push(static_cast<float>(dryR + crossR * feedback));

            left[i] = static_cast<float>(dryL * (1.0 - amount) + tapL * amount);
            right[i] = static_cast<float>(dryR * (1.0 - amount) + tapR * amount);
        }
    }
private:
    double rate{44100}, lfoPhase{};
    FractionalDelayLine lineL, lineR;
    BiquadState hpL, hpR, lpL, lpR;
    Smoother time, fb, hpFreq, lpFreq, modRate, modDep, sprd, wet;
    bool snapNext{true};
};

// Filter-bank vocoder. A bank of bandpass filters analyses the modulator's
// spectral shape; envelope followers track each band's level; those levels
// scale the matching carrier bands. Zero added latency, no heap after prepare().
class Vocoder {
    static constexpr int maxBands = 32;
public:
    struct Settings {
        int bands{16};
        double depth{1};
        double formant{};
        double attackMs{5};
        double releaseMs{30};
        double rangeLo{80};
        double rangeHi{12000};
        double mix{1};
        double outputDb{};
    };

    void prepare(double sampleRate) noexcept {
        rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 44100.0;
        for (auto* s : {&depthCtl, &mixCtl, &outputCtl})
            s->configure(rate, 10);
        ready = true;
        reset();
    }

    void reset() noexcept {
        for (auto& band : modFilter1) for (auto& ch : band) ch = {};
        for (auto& band : modFilter2) for (auto& ch : band) ch = {};
        for (auto& band : carFilter1) for (auto& ch : band) ch = {};
        for (auto& band : carFilter2) for (auto& ch : band) ch = {};
        for (auto& band : envState) for (auto& ch : band) ch = 0;
        snapNext = true;
    }

    void process(float* left, float* right, int count, Settings s,
                 const float* modL, const float* modR) noexcept {
        if (!ready || count <= 0) return;
        const auto bound = [](double v, double lo, double hi, double def) {
            return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
        };
        const int bands = std::clamp(s.bands, 4, maxBands);
        s.depth     = bound(s.depth, 0, 1, 1);
        s.formant   = bound(s.formant, -24, 24, 0);
        s.attackMs  = bound(s.attackMs, 0.1, 50, 5);
        s.releaseMs = bound(s.releaseMs, 1, 200, 30);
        s.rangeLo   = bound(s.rangeLo, 20, 2000, 80);
        s.rangeHi   = bound(s.rangeHi, 500, 20000, 12000);
        s.mix       = bound(s.mix, 0, 1, 1);
        s.outputDb  = bound(s.outputDb, -24, 12, 0);

        if (s.rangeHi <= s.rangeLo) s.rangeHi = s.rangeLo * 2;

        if (snapNext) {
            depthCtl.reset(s.depth); mixCtl.reset(s.mix); outputCtl.reset(s.outputDb);
            snapNext = false;
        }
        depthCtl.setTarget(s.depth); mixCtl.setTarget(s.mix); outputCtl.setTarget(s.outputDb);

        const double attackCoeff  = std::exp(-1.0 / (std::max(s.attackMs, 0.1) * 0.001 * rate));
        const double releaseCoeff = std::exp(-1.0 / (std::max(s.releaseMs, 1.0) * 0.001 * rate));

        const double logLo = std::log(s.rangeLo), logHi = std::log(s.rangeHi);
        const double logSpan = logHi - logLo;
        const double bandWidth = logSpan / bands;
        const double qPerBand = 1.0 / (std::exp(bandWidth) - 1.0);
        const double formantOffset = s.formant * bandWidth / 2.0;

        struct BandSpec { BiquadCoefficients modCoeff, carCoeff; };
        std::array<BandSpec, maxBands> specs{};
        for (int b = 0; b < bands; ++b) {
            const double t = (b + 0.5) / bands;
            const double carFreq = std::exp(logLo + t * logSpan);
            const double modFreq = std::clamp(carFreq * std::exp(formantOffset), 10.0, rate * 0.45);
            const double q = std::max(qPerBand * 0.7, 0.5);
            specs[static_cast<std::size_t>(b)].modCoeff = designBiquad(BiquadKind::bandpass, modFreq, 0, q, rate);
            specs[static_cast<std::size_t>(b)].carCoeff = designBiquad(BiquadKind::bandpass, carFreq, 0, q, rate);
        }

        for (int i = 0; i < count; ++i) {
            const double dryL = finite(left[i])  ? left[i]  : 0;
            const double dryR = finite(right[i]) ? right[i] : 0;

            const double mL = modL ? (finite(modL[i]) ? modL[i] : 0) : dryL;
            const double mR = modR ? (finite(modR[i]) ? modR[i] : 0) : dryR;

            double sumL = 0, sumR = 0;
            for (int b = 0; b < bands; ++b) {
                const auto bi = static_cast<std::size_t>(b);
                const auto& mc = specs[bi].modCoeff;
                const auto& cc = specs[bi].carCoeff;

                double modBandL = modFilter2[bi][0].process(mc, modFilter1[bi][0].process(mc, mL));
                double modBandR = modFilter2[bi][1].process(mc, modFilter1[bi][1].process(mc, mR));

                double envL = std::abs(modBandL);
                double envR = std::abs(modBandR);
                double coeffL = envL > envState[bi][0] ? (1.0 - attackCoeff) : (1.0 - releaseCoeff);
                double coeffR = envR > envState[bi][1] ? (1.0 - attackCoeff) : (1.0 - releaseCoeff);
                envState[bi][0] += coeffL * (envL - envState[bi][0]);
                envState[bi][1] += coeffR * (envR - envState[bi][1]);

                double carBandL = carFilter2[bi][0].process(cc, carFilter1[bi][0].process(cc, dryL));
                double carBandR = carFilter2[bi][1].process(cc, carFilter1[bi][1].process(cc, dryR));

                sumL += carBandL * envState[bi][0];
                sumR += carBandR * envState[bi][1];
            }

            const double d = depthCtl.advance(1);
            double wetL = dryL * (1.0 - d) + sumL * d;
            double wetR = dryR * (1.0 - d) + sumR * d;

            const double m = mixCtl.advance(1);
            const double g = dbToGain(outputCtl.advance(1));
            left[i]  = static_cast<float>((dryL * (1.0 - m) + wetL * m) * g);
            right[i] = static_cast<float>((dryR * (1.0 - m) + wetR * m) * g);
        }
    }

private:
    double rate{44100};
    std::array<std::array<BiquadState, 2>, maxBands> modFilter1{}, modFilter2{};
    std::array<std::array<BiquadState, 2>, maxBands> carFilter1{}, carFilter2{};
    std::array<std::array<double, 2>, maxBands> envState{};
    Smoother depthCtl, mixCtl, outputCtl;
    bool ready{}, snapNext{true};
};

// ---- Frequency Shifter -----------------------------------------------------

// Bode-style frequency shifter: a Hilbert transform via paired first-order
// allpass chains (Schroeder network, 4 stages each) produces in-phase and
// quadrature components, then single-sideband modulation shifts the spectrum
// up or down by the shift amount. Stereo spread offsets the right channel's
// shift frequency for a widening effect.
class FrequencyShifter {
public:
    struct Settings {
        double shiftHz{0};  // -5000 .. +5000
        double fineHz{0};   // -10 .. +10
        double spread{0};   // 0 .. 1
        double mix{0.5};    // 0 .. 1
    };

    void prepare(double sampleRate) {
        rate = sampleRate;
        shiftSm.configure(rate, 20);
        spreadSm.configure(rate, 10);
        mixSm.configure(rate, 10);
        reset();
    }
    void reset() noexcept {
        for (auto& s : apReal) s = {};
        for (auto& s : apImag) s = {};
        phaseL = phaseR = 0;
        snapNext = true;
    }

    void process(float* left, float* right, int count, const Settings& s) noexcept {
        const double totalShift = std::clamp(s.shiftHz + s.fineHz, -5000.0, 5000.0);
        shiftSm.setTarget(totalShift);
        spreadSm.setTarget(std::clamp(s.spread, 0.0, 1.0));
        mixSm.setTarget(std::clamp(s.mix, 0.0, 1.0));
        if (snapNext) {
            shiftSm.reset(totalShift); shiftSm.setTarget(totalShift); shiftSm.advance(1);
            spreadSm.reset(s.spread); spreadSm.setTarget(std::clamp(s.spread, 0.0, 1.0)); spreadSm.advance(1);
            mixSm.reset(s.mix); mixSm.setTarget(std::clamp(s.mix, 0.0, 1.0)); mixSm.advance(1);
            snapNext = false;
        }

        for (int i = 0; i < count; ++i) {
            const double sh = shiftSm.advance(1);
            const double spread = spreadSm.advance(1);
            const double amount = mixSm.advance(1);

            const double dryL = finite(left[i]) ? static_cast<double>(left[i]) : 0.0;
            const double dryR = finite(right[i]) ? static_cast<double>(right[i]) : 0.0;

            double reL = dryL, imL = dryL;
            double reR = dryR, imR = dryR;
            for (int k = 0; k < stages; ++k) {
                reL = apStep(reL, apReal[k * 2],     realCoeffs[k]);
                imL = apStep(imL, apImag[k * 2],     imagCoeffs[k]);
                reR = apStep(reR, apReal[k * 2 + 1], realCoeffs[k]);
                imR = apStep(imR, apImag[k * 2 + 1], imagCoeffs[k]);
            }

            const double freqR = sh + spread * 10.0;
            const double cL = std::cos(2.0 * pi * phaseL);
            const double sL = std::sin(2.0 * pi * phaseL);
            const double cR = std::cos(2.0 * pi * phaseR);
            const double sR = std::sin(2.0 * pi * phaseR);

            const double wetL = reL * cL - imL * sL;
            const double wetR = reR * cR - imR * sR;

            phaseL += sh / rate;
            phaseR += freqR / rate;
            phaseL -= std::floor(phaseL);
            phaseR -= std::floor(phaseR);

            left[i]  = static_cast<float>(dryL * (1.0 - amount) + wetL * amount);
            right[i] = static_cast<float>(dryR * (1.0 - amount) + wetR * amount);
        }
    }
private:
    static constexpr int stages = 4;
    static constexpr double realCoeffs[stages] = {
        0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737
    };
    static constexpr double imagCoeffs[stages] = {
        0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278
    };
    struct APState { double x1{}, y1{}; };
    static double apStep(double x, APState& s, double a) noexcept {
        const double y = a * (x - s.y1) + s.x1;
        s.x1 = x; s.y1 = y;
        return y;
    }

    double rate{44100}, phaseL{}, phaseR{};
    Smoother shiftSm, spreadSm, mixSm;
    APState apReal[stages * 2]{};
    APState apImag[stages * 2]{};
    bool snapNext{true};
};

} // namespace alien::dsp
