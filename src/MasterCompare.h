#pragma once
// Compare the mix before and after Master FX at matched loudness (T2-03). A mastering chain usually makes the mix
// louder, and louder sounds better, so switching Master FX off and on misleads. While comparing, the engine plays the
// mix as it reaches Master FX, turned up or down by the difference between the two loudness meters (after and before
// Master FX, short-term), so what is heard is what the chain does to the sound, not to the level. Master FX keep
// running meanwhile, and the Master meter keeps measuring the mix after them. Kept for the session; nothing is saved.
#include "LiveLoudness.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>

namespace alien {

class MasterCompare {
public:
    static constexpr int maxBlock = 512;          // PluginRuntime::blockSize
    static constexpr float maxMatchDb = 24.0f;

    // Heap, so an engine kept on the stack (tests) stays small.
    MasterCompare() : pre(std::make_unique<std::array<float, 2 * maxBlock>>()), preMeter(std::make_unique<LiveLoudness>()) {}

    void prepare(double rate) noexcept {
        preMeter->prepare(rate);
        coefficient = 1.0f - static_cast<float>(std::exp(-1.0 / (0.05 * std::max(rate, 1.0))));   // 50 ms glide
        ramp = matchGain.load(std::memory_order_relaxed);
    }

    // The level change that brings the mix before Master FX to the loudness after them, within +-24 dB; 0 until both
    // meters have a reading.
    static float matchFor(float afterLufs, float beforeLufs) noexcept {
        if (!std::isfinite(afterLufs) || !std::isfinite(beforeLufs)) return 0.0f;
        return std::clamp(afterLufs - beforeLufs, -maxMatchDb, maxMatchDb);
    }

    // Message thread.
    std::atomic<bool> comparing{false};
    void setMatchDb(float db) noexcept {
        const float kept = std::isfinite(db) ? std::clamp(db, -maxMatchDb, maxMatchDb) : 0.0f;
        matchDb.store(kept, std::memory_order_relaxed);
        matchGain.store(std::pow(10.0f, kept / 20.0f), std::memory_order_relaxed);
    }
    float matchDbNow() const noexcept { return matchDb.load(std::memory_order_relaxed); }
    // The loudness of the mix before Master FX, read like the Master meter.
    const LiveLoudness& before() const noexcept { return *preMeter; }
    LiveLoudness& before() noexcept { return *preMeter; }

    // Audio thread, once a block, before Master FX run: keeps the mix as it reaches them.
    void capture(const float* left, const float* right, int samples) noexcept {
        const int n = std::clamp(samples, 0, maxBlock);
        std::copy(left, left + n, pre->begin());
        std::copy(right, right + n, pre->begin() + maxBlock);
    }
    // Audio thread, each sample after Master FX: measures sample `i` before them (at the master volume, like the Master
    // meter), and returns what is heard - the mix after Master FX, or while comparing the mix before them, level matched.
    std::array<float, 2> heard(int i, float afterLeft, float afterRight, float masterGain) noexcept {
        const float l = (*pre)[static_cast<std::size_t>(i)], r = (*pre)[static_cast<std::size_t>(maxBlock + i)];
        if (std::isfinite(l) && std::isfinite(r)) preMeter->push(l * masterGain, r * masterGain);
        ramp += coefficient * (matchGain.load(std::memory_order_relaxed) - ramp);
        if (!comparing.load(std::memory_order_relaxed)) return {afterLeft, afterRight};
        return {l * ramp, r * ramp};
    }

private:
    std::unique_ptr<std::array<float, 2 * maxBlock>> pre;
    std::unique_ptr<LiveLoudness> preMeter;
    std::atomic<float> matchDb{0.0f}, matchGain{1.0f};
    float ramp{1.0f}, coefficient{1.0f};
};

} // namespace alien
