#pragma once
// A stereo meter for the Master output (T2-03): over each 300 ms window, the correlation between left and right
// (+1 mono, 0 unrelated, -1 opposite: a mix that cancels when summed to mono), the width (the side signal's share of
// mid plus side energy, 0% mono to 100% all side) and the balance (how much louder left is than right, in dB). The
// audio thread only adds to a few sums; each finished window is published as atomics. No allocation, no lock.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace alien {
class StereoMeter {
public:
    static constexpr double windowSeconds = 0.3;
    static constexpr double silentPower = 1e-10;   // per sample: below about -100 dBFS a window counts as silent
    static constexpr float none = std::numeric_limits<float>::quiet_NaN();

    // Not while the audio thread pushes (the engine calls it from prepare).
    void prepare(double rate) noexcept {
        windowLength = std::max(1, static_cast<int>(std::lround((rate > 0.0 ? rate : 48000.0) * windowSeconds)));
        ll = rr = lr = 0.0; count = 0;
        correlationValue.store(none); widthValue.store(none); balanceValue.store(none);
    }
    // Audio thread, once per output sample.
    void push(float left, float right) noexcept {
        const double l = left, r = right;
        ll += l * l; rr += r * r; lr += l * r;
        if (++count < windowLength) return;
        publish();
        ll = rr = lr = 0.0; count = 0;
    }
    // Any thread: the last finished window. NaN while silent (or before the first window).
    float correlation() const noexcept { return correlationValue.load(std::memory_order_relaxed); }
    float width() const noexcept { return widthValue.load(std::memory_order_relaxed); }       // 0 to 1
    float balanceDb() const noexcept { return balanceValue.load(std::memory_order_relaxed); }  // + is louder left

private:
    void publish() noexcept {
        const double n = static_cast<double>(count);
        if ((ll + rr) / (2.0 * n) < silentPower) {
            correlationValue.store(none); widthValue.store(none); balanceValue.store(none);
            return;
        }
        // One silent side: no correlation to speak of; the width and balance still say where the sound is.
        correlationValue.store(ll > 0.0 && rr > 0.0 ? static_cast<float>(std::clamp(lr / std::sqrt(ll * rr), -1.0, 1.0)) : 0.0f);
        // mid = (l + r) / 2, side = (l - r) / 2, so their energies come from the same sums.
        const double mid = (ll + rr + 2.0 * lr) / 4.0, side = (ll + rr - 2.0 * lr) / 4.0;
        widthValue.store(static_cast<float>(std::clamp(side / (mid + side), 0.0, 1.0)));
        const double floor = silentPower * n;
        balanceValue.store(static_cast<float>(std::clamp(10.0 * std::log10(std::max(ll, floor) / std::max(rr, floor)), -60.0, 60.0)));
    }
    double ll{}, rr{}, lr{};
    int count{}, windowLength{14400};
    std::atomic<float> correlationValue{none}, widthValue{none}, balanceValue{none};
};
} // namespace alien
