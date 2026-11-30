#pragma once
// A live loudness meter for the Master output (T2-03): momentary (400 ms), short-term (3 s) and integrated loudness
// in LUFS, as ITU-R BS.1770 / EBU R 128 define them, at any device sample rate. The audio thread pushes samples; the
// values are published as atomics the interface reads. Everything is fixed-size: integrated loudness keeps a
// histogram of block loudness (0.1 LU bins from -70 to +10 LUFS) instead of a growing list, so the callback never
// allocates. A reset may be asked for from any thread; the audio thread carries it out at its next sample.
#include "StockDsp.h"
#include <array>
#include <atomic>
#include <cmath>
#include <limits>

namespace alien {
class LiveLoudness {
public:
    static constexpr double absoluteGate = -70.0, topBin = 10.0, binWidth = 0.1;
    static constexpr int bins = static_cast<int>((topBin - absoluteGate) / binWidth);
    static constexpr int shortTermChunks = 30;   // 30 x 100 ms
    static constexpr float none = -std::numeric_limits<float>::infinity();

    // The K-weighting filters for `rate` (BS.1770 Annex 1: a high shelf, then the RLB high-pass), designed by the
    // bilinear transform from their analogue prototypes; at 48 kHz they equal the table in the standard.
    static std::array<dsp::BiquadCoefficients, 2> kWeighting(double rate) noexcept {
        constexpr double pi = 3.14159265358979323846;
        dsp::BiquadCoefficients shelf, highPass;
        {
            const double f0 = 1681.974450955533, gainDb = 3.999843853973347, q = 0.7071752369554196;
            const double k = std::tan(pi * f0 / rate), vh = std::pow(10.0, gainDb / 20.0), vb = std::pow(vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            shelf = {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                     2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
        }
        {
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const double k = std::tan(pi * f0 / rate), a0 = 1.0 + k / q + k * k;
            highPass = {1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
        }
        return {shelf, highPass};
    }

    // Not while the audio thread pushes (the engine calls it from prepare). Clears everything.
    void prepare(double rate) noexcept {
        sampleRate = rate > 0.0 ? rate : 48000.0;
        filters = kWeighting(sampleRate);
        chunkLength = std::max(1, static_cast<int>(std::lround(sampleRate * 0.1)));
        clear();
    }
    // Any thread: start measuring afresh at the audio thread's next sample.
    void requestReset() noexcept { resetRequested.store(true, std::memory_order_release); }

    // Audio thread, once per output sample.
    void push(float left, float right) noexcept {
        if (resetRequested.exchange(false, std::memory_order_acq_rel)) clear();
        const double l = state[1].process(filters[1], state[0].process(filters[0], static_cast<double>(left)));
        const double r = state[3].process(filters[1], state[2].process(filters[0], static_cast<double>(right)));
        chunkEnergy += l * l + r * r;
        if (++inChunk < chunkLength) return;
        finishChunk();
    }

    // Any thread. `none` until there is enough signal: 400 ms for momentary, 3 s for short-term, and one block
    // above the absolute gate for integrated.
    float momentary() const noexcept { return momentaryLufs.load(std::memory_order_relaxed); }
    float shortTerm() const noexcept { return shortTermLufs.load(std::memory_order_relaxed); }
    float integrated() const noexcept { return integratedLufs.load(std::memory_order_relaxed); }

private:
    static double lufsOf(double power) noexcept { return -0.691 + 10.0 * std::log10(power); }
    void clear() noexcept {
        for (auto& s : state) s = {};
        chunks.fill(0.0); binCount.fill(0); binPower.fill(0.0);
        chunkEnergy = 0.0; inChunk = 0; nextChunk = 0; filled = 0; gatedPower = 0.0; gatedCount = 0;
        momentaryLufs.store(none); shortTermLufs.store(none); integratedLufs.store(none);
    }
    double meanPower(int count) const noexcept {
        double sum = 0.0;
        for (int i = 1; i <= count; ++i) sum += chunks[static_cast<std::size_t>((nextChunk - i + shortTermChunks) % shortTermChunks)];
        return sum / (static_cast<double>(count) * chunkLength);
    }
    void finishChunk() noexcept {
        chunks[static_cast<std::size_t>(nextChunk)] = chunkEnergy;
        nextChunk = (nextChunk + 1) % shortTermChunks;
        chunkEnergy = 0.0; inChunk = 0;
        if (filled < shortTermChunks) ++filled;
        if (filled < 4) return;
        // A 400 ms block every 100 ms (75% overlap): the momentary loudness, and a block for the integrated value.
        const double block = meanPower(4);
        const float momentaryValue = block > 0.0 ? static_cast<float>(lufsOf(block)) : none;
        momentaryLufs.store(momentaryValue, std::memory_order_relaxed);
        if (filled == shortTermChunks) {
            const double shortPower = meanPower(shortTermChunks);
            shortTermLufs.store(shortPower > 0.0 ? static_cast<float>(lufsOf(shortPower)) : none, std::memory_order_relaxed);
        }
        if (block <= 0.0) return;
        const double loudness = lufsOf(block);
        if (loudness <= absoluteGate) return;
        const int bin = std::clamp(static_cast<int>((loudness - absoluteGate) / binWidth), 0, bins - 1);
        ++binCount[static_cast<std::size_t>(bin)]; binPower[static_cast<std::size_t>(bin)] += block;
        gatedPower += block; ++gatedCount;
        // The relative gate is 10 LU below the mean of the blocks above the absolute gate; the integrated loudness is
        // the mean of the blocks above both. A bin counts when its middle is above the relative gate.
        const double relative = lufsOf(gatedPower / static_cast<double>(gatedCount)) - 10.0;
        double power = 0.0; std::uint64_t count = 0;
        for (int b = 0; b < bins; ++b) {
            if (binCount[static_cast<std::size_t>(b)] == 0 || absoluteGate + (b + 0.5) * binWidth <= relative) continue;
            power += binPower[static_cast<std::size_t>(b)]; count += binCount[static_cast<std::size_t>(b)];
        }
        if (count > 0) integratedLufs.store(static_cast<float>(lufsOf(power / static_cast<double>(count))), std::memory_order_relaxed);
    }

    double sampleRate{48000.0};
    std::array<dsp::BiquadCoefficients, 2> filters{kWeighting(48000.0)};
    std::array<dsp::BiquadState, 4> state{};   // shelf and high-pass, left then right
    std::array<double, shortTermChunks> chunks{};
    std::array<std::uint64_t, bins> binCount{};
    std::array<double, bins> binPower{};
    double chunkEnergy{}, gatedPower{};
    std::uint64_t gatedCount{};
    int chunkLength{4800}, inChunk{}, nextChunk{}, filled{};
    std::atomic<bool> resetRequested{false};
    std::atomic<float> momentaryLufs{none}, shortTermLufs{none}, integratedLufs{none};
};
} // namespace alien
