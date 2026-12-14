#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Tap tempo: the user taps a button on the beat and the tempo is the average gap between taps.
// Pure and clock-free (the caller passes the time in milliseconds), so it is testable and never
// touches the audio thread. A pause longer than `resetGapMs` starts a new count, and a single
// stray gap (a missed or doubled tap) is dropped as an outlier before averaging.
namespace alien::tap_tempo {
inline constexpr double minBpm = 20.0, maxBpm = 999.0;
inline constexpr double resetGapMs = 2500.0;     // slower than 24 BPM, or a break: start over
inline constexpr std::size_t maxTaps = 8;        // the last eight taps are averaged
inline constexpr double outlierRatio = 0.35;     // a gap this far from the median is ignored

class Tracker {
public:
    void reset() noexcept { count_ = 0; }
    std::size_t taps() const noexcept { return count_; }

    // Returns the tempo after this tap, or 0 while fewer than two taps have been counted.
    double tap(double nowMs) noexcept {
        if (!std::isfinite(nowMs)) return 0.0;
        if (count_ > 0 && (nowMs - times_[count_ - 1] > resetGapMs || nowMs <= times_[count_ - 1])) count_ = 0;
        if (count_ == maxTaps) {
            std::copy(times_.begin() + 1, times_.end(), times_.begin());
            --count_;
        }
        times_[count_++] = nowMs;
        return bpm();
    }

    double bpm() const noexcept {
        if (count_ < 2) return 0.0;
        std::array<double, maxTaps - 1> gaps{};
        const std::size_t n = count_ - 1;
        for (std::size_t i = 0; i < n; ++i) gaps[i] = times_[i + 1] - times_[i];
        auto sorted = gaps;
        std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(n));
        const double median = n % 2 ? sorted[n / 2] : 0.5 * (sorted[n / 2 - 1] + sorted[n / 2]);
        double sum = 0.0;
        std::size_t kept = 0;
        for (std::size_t i = 0; i < n; ++i)
            if (n < 3 || std::abs(gaps[i] - median) <= median * outlierRatio) { sum += gaps[i]; ++kept; }
        if (kept == 0 || sum <= 0.0) return 0.0;
        return std::clamp(60000.0 / (sum / static_cast<double>(kept)), minBpm, maxBpm);
    }

private:
    std::array<double, maxTaps> times_{};
    std::size_t count_{};
};

// Nudge moves the tempo a little and keeps it inside the project range.
inline int nudged(int bpm, int delta) noexcept { return std::clamp(bpm + delta, static_cast<int>(minBpm), static_cast<int>(maxBpm)); }
}
