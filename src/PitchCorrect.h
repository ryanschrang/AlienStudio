#pragma once
// Pitch correction (INTEL-01, the "pitch correction" link of the musical context): pulls a monophonic voice or
// instrument to the nearest note of a key and scale, in real time.
//
// - Tracking: the input (mid) is averaged down to about 12 kHz; every 64 of those samples (about 5 ms) its pitch is
//   found between 70 Hz and 1 kHz with the cumulative mean normalised difference of YIN. Quiet or unpitched input
//   asks for no correction.
// - Target: the nearest pitch whose class is in the key and scale (by cents, so a note a little sharp of A goes to A).
//   The correction ratio glides toward it with the Speed time constant (0 snaps at once), within six semitones.
// - Shifting: two read taps on a delay line move through a 40 ms window at a rate set by the ratio and cross-fade
//   (triangular, the gains summing to one), the classic delay-line pitch shifter. With no correction the window
//   settles on one tap at half the window, so the effect is a plain delay of `latencySamples()`, which it reports.
// All buffers are sized in prepare(); process() allocates nothing and takes no lock.
#include "PianoRollScale.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace alien::dsp {

class PitchCorrector {
public:
    // `classes`, when not 0, is the set of allowed pitch classes (bit 0 is C) in place of root and scale: the project scale.
    struct Settings { int root{}; ScaleType scale{ScaleType::chromatic}; float speedMs{}; float mix{1.0f}; std::uint16_t classes{}; double forcedRatio{}; };
    static constexpr double windowSeconds = 0.04, lowestHz = 70.0, highestHz = 1000.0;
    static constexpr int hop = 64;   // tracking hop in reduced samples

    void prepare(double sampleRate) {
        rate = sampleRate > 0.0 ? sampleRate : 48000.0;
        factor = std::max(1, static_cast<int>(std::lround(rate / 12000.0)));
        reducedRate = rate / factor;
        minLag = std::max(2, static_cast<int>(std::floor(reducedRate / highestHz)));
        maxLag = static_cast<int>(std::ceil(reducedRate / lowestHz));
        span = maxLag;
        history.assign(static_cast<std::size_t>(span + maxLag + 2), 0.0f);
        difference.assign(static_cast<std::size_t>(maxLag + 2), 0.0);
        window = std::max(64, static_cast<int>(rate * windowSeconds));
        delaySize = static_cast<std::size_t>(window) * 2 + 8;
        for (auto& line : lines) line.assign(delaySize, 0.0f);
        reset();
    }
    void reset() noexcept {
        std::fill(history.begin(), history.end(), 0.0f);
        for (auto& line : lines) std::fill(line.begin(), line.end(), 0.0f);
        write = 0; filled = 0; accumulator = 0.0; accumulated = 0; sinceTrack = 0;
        ratio = targetRatio = 1.0; phase = 0.5;
        heard = landing = 0.0;
    }
    int latencySamples() const noexcept { return window / 2; }
    double currentRatio() const noexcept { return ratio; }
    // The note last heard and the note it is pulled to, as MIDI numbers; 0 while there is no clear pitch. Audio thread.
    double heardNote() const noexcept { return heard; }
    double landingNote() const noexcept { return landing; }

    void process(float* left, float* right, int samples, const Settings& s) noexcept {
        if (history.empty() || lines[0].empty()) return;
        const std::uint16_t classes = classesOf(s);
        const double glide = s.speedMs <= 0.0f ? 1.0 : 1.0 - std::exp(-1.0 / (static_cast<double>(s.speedMs) * 0.001 * rate));
        const float mix = std::clamp(s.mix, 0.0f, 1.0f);
        const bool forced = s.forcedRatio > 0.0;   // PITCH-01 note edits: the caller sets the ratio; nothing is tracked
        if (forced) targetRatio = std::clamp(s.forcedRatio, 0.25, 4.0);
        for (int i = 0; i < samples; ++i) {
            const float inL = std::isfinite(left[i]) ? left[i] : 0.0f, inR = std::isfinite(right[i]) ? right[i] : 0.0f;
            // Tracking, on the reduced mid signal.
            accumulator += 0.5 * (inL + inR); ++accumulated;
            if (accumulated == factor) {
                std::move(history.begin() + 1, history.end(), history.begin());
                history.back() = static_cast<float>(accumulator / factor);
                accumulator = 0.0; accumulated = 0;
                if (filled < history.size()) ++filled;
                if (++sinceTrack >= hop) { sinceTrack = 0; if (!forced) targetRatio = track(classes); }
            }
            ratio += glide * (targetRatio - ratio);
            // Shifting: two taps half a window apart, cross-faded.
            lines[0][write] = inL; lines[1][write] = inR;
            const double step = (1.0 - ratio) / window;
            if (std::abs(1.0 - ratio) < 1e-4) phase += std::clamp(0.5 - phase, -0.5 / window, 0.5 / window);   // settle on one tap
            else phase += step;
            phase -= std::floor(phase);
            const double other = phase + 0.5 - std::floor(phase + 0.5);
            const double gainA = 1.0 - std::abs(2.0 * phase - 1.0), gainB = 1.0 - std::abs(2.0 * other - 1.0);
            for (int c = 0; c < 2; ++c) {
                const float wet = static_cast<float>(gainA * read(lines[static_cast<std::size_t>(c)], phase * window)
                                                   + gainB * read(lines[static_cast<std::size_t>(c)], other * window));
                const float dry = read(lines[static_cast<std::size_t>(c)], latencySamples());
                (c == 0 ? left : right)[i] = dry + mix * (wet - dry);
            }
            write = (write + 1) % delaySize;
        }
    }

private:
    static std::uint16_t classesOf(const Settings& s) noexcept {
        if ((s.classes & 0x0fff) != 0) return static_cast<std::uint16_t>(s.classes & 0x0fff);
        std::uint16_t mask = scaleMask(s.scale);
        if (mask == 0) mask = 0x0fff;
        std::uint16_t classes = 0;
        for (int i = 0; i < 12; ++i) if ((mask >> i) & 1u) classes |= static_cast<std::uint16_t>(1u << ((i + s.root % 12 + 12) % 12));
        return classes;
    }
    // A delayed sample, `delay` samples back from the one just written (linear interpolation; 0 is the current sample).
    float read(const std::vector<float>& line, double delay) const noexcept {
        const double at = static_cast<double>(write) - delay + static_cast<double>(delaySize);
        const auto first = static_cast<std::size_t>(at) % delaySize;
        const auto second = (first + 1) % delaySize;
        const float f = static_cast<float>(at - std::floor(at));
        return line[first] + (line[second] - line[first]) * f;
    }
    // The ratio that brings the tracked pitch to the nearest allowed note, or 1 when there is no clear pitch.
    double track(std::uint16_t classes) noexcept {
        heard = landing = 0.0;
        if (filled < history.size()) return 1.0;
        const auto start = std::size_t{0};
        double energy = 0.0;
        for (int j = 0; j < span; ++j) energy += static_cast<double>(history[start + static_cast<std::size_t>(j)]) * history[start + static_cast<std::size_t>(j)];
        if (energy / span < 1e-6) return 1.0;
        double running = 0.0;
        int best = -1;
        double bestValue = 1.0;
        for (int tau = 1; tau <= maxLag + 1; ++tau) {
            double sum = 0.0;
            for (int j = 0; j < span; ++j) {
                const double e = static_cast<double>(history[static_cast<std::size_t>(j)]) - history[static_cast<std::size_t>(j + tau)];
                sum += e * e;
            }
            running += sum;
            difference[static_cast<std::size_t>(tau)] = running > 0.0 ? sum * tau / running : 1.0;
        }
        for (int tau = minLag; tau <= maxLag; ++tau) {
            if (difference[static_cast<std::size_t>(tau)] < 0.15) {
                while (tau + 1 <= maxLag && difference[static_cast<std::size_t>(tau + 1)] < difference[static_cast<std::size_t>(tau)]) ++tau;
                best = tau; break;
            }
            if (difference[static_cast<std::size_t>(tau)] < bestValue) { bestValue = difference[static_cast<std::size_t>(tau)]; }
        }
        if (best < 0) return 1.0;
        const double y0 = difference[static_cast<std::size_t>(best - 1)], y1 = difference[static_cast<std::size_t>(best)], y2 = difference[static_cast<std::size_t>(best + 1)];
        const double bend = y0 - 2.0 * y1 + y2;
        const double period = best + (bend > 0.0 ? std::clamp(0.5 * (y0 - y2) / bend, -0.5, 0.5) : 0.0);
        const double midi = 69.0 + 12.0 * std::log2(reducedRate / period / 440.0);
        double target = midi, nearest = 1e9;
        for (int candidate = static_cast<int>(std::floor(midi)) - 6; candidate <= static_cast<int>(std::ceil(midi)) + 6; ++candidate)
            if (((classes >> (((candidate % 12) + 12) % 12)) & 1u) && std::abs(candidate - midi) < nearest) { nearest = std::abs(candidate - midi); target = candidate; }
        heard = midi; landing = target;
        return std::exp2(std::clamp(target - midi, -6.0, 6.0) / 12.0);
    }

    double rate{48000.0}, reducedRate{12000.0};
    int factor{4}, minLag{12}, maxLag{172}, span{172}, window{1920}, accumulated{}, sinceTrack{};
    double accumulator{}, ratio{1.0}, targetRatio{1.0}, phase{0.5};
    std::size_t filled{}, write{}, delaySize{};
    double heard{}, landing{};
    std::vector<float> history;
    std::vector<double> difference;
    std::array<std::vector<float>, 2> lines;
};

} // namespace alien::dsp
