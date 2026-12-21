#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace alien::timeline {
struct EnvelopePoint {
    std::int64_t tick{};
    float value{};
    bool operator==(const EnvelopePoint&) const = default;
};
inline constexpr std::size_t maxEnvelopePoints = 64;
// T1-07: an envelope may repeat at its own length instead of following the clip. `loop` in ticks, 0 follows the clip.
inline double envelopeTick(double tick, std::int64_t loop) noexcept {
    return loop > 0 && tick > 0.0 ? std::fmod(tick, static_cast<double>(loop)) : tick;
}
// Volume multiplies the clip's gain (0 to 2); pan turns one side down (-1 left to 1 right).
// PARITY-18 / T1-07 residual: velocity multiplies note velocity (0 to 2); cc is 0 to 1, sent on the clip's chosen
// controller (CC1, the modulation wheel, unless changed). 120-127 are channel mode messages and are not offered.
enum class ClipEnvelopeTarget { volume, pan, velocity, cc };
inline constexpr const char* envelopeTargetName(ClipEnvelopeTarget target) noexcept {
    switch (target) {
    case ClipEnvelopeTarget::volume: return "volume";
    case ClipEnvelopeTarget::pan: return "pan";
    case ClipEnvelopeTarget::velocity: return "velocity";
    case ClipEnvelopeTarget::cc: return "cc";
    }
    return "volume";
}
inline bool envelopeTargetFromName(std::string_view name, ClipEnvelopeTarget& out) noexcept {
    if (name == "volume") { out = ClipEnvelopeTarget::volume; return true; }
    if (name == "pan") { out = ClipEnvelopeTarget::pan; return true; }
    if (name == "velocity") { out = ClipEnvelopeTarget::velocity; return true; }
    if (name == "cc") { out = ClipEnvelopeTarget::cc; return true; }
    return false;
}
inline constexpr int maxEnvelopeController = 119;
inline constexpr bool validEnvelopeController(int controller) noexcept { return controller >= 0 && controller <= maxEnvelopeController; }
inline float envelopeLow(ClipEnvelopeTarget target) noexcept {
    return target == ClipEnvelopeTarget::pan ? -1.0f : 0.0f;
}
inline float envelopeHigh(ClipEnvelopeTarget target) noexcept {
    switch (target) {
    case ClipEnvelopeTarget::volume: case ClipEnvelopeTarget::velocity: return 2.0f;
    case ClipEnvelopeTarget::pan: case ClipEnvelopeTarget::cc: return 1.0f;
    }
    return 1.0f;
}
inline double envelopeFallback(ClipEnvelopeTarget target) noexcept {
    return target == ClipEnvelopeTarget::volume || target == ClipEnvelopeTarget::velocity ? 1.0 : 0.0;
}
// Maps a 0..1 vertical part of the editor to the target's stored value.
inline float envelopeValueFromPart(ClipEnvelopeTarget target, float part) noexcept {
    const float p = std::clamp(part, 0.0f, 1.0f);
    return envelopeLow(target) + p * (envelopeHigh(target) - envelopeLow(target));
}
inline float envelopePartFromValue(ClipEnvelopeTarget target, float value) noexcept {
    const float span = envelopeHigh(target) - envelopeLow(target);
    return span > 0.0f ? (value - envelopeLow(target)) / span : 0.0f;
}
inline bool validEnvelopePoints(const std::vector<EnvelopePoint>& points, ClipEnvelopeTarget target, std::int64_t maxTick) noexcept {
    const float low = envelopeLow(target), high = envelopeHigh(target);
    if (points.size() > maxEnvelopePoints) return false;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto& p = points[i];
        if (p.tick < 0 || p.tick > maxTick || !std::isfinite(p.value) || p.value < low || p.value > high || (i > 0 && p.tick <= points[i - 1].tick)) return false;
    }
    return true;
}
// The envelope's value at content tick `tick`: straight between points, held past the ends, `fallback` with no points.
// No allocation, so the audio thread may call it.
template <class Point>
double envelopeValue(const Point* points, std::size_t count, double tick, double fallback) noexcept {
    if (count == 0) return fallback;
    if (tick <= static_cast<double>(points[0].tick)) return points[0].value;
    const auto* after = std::upper_bound(points, points + count, tick,
        [](double at, const Point& point) { return at < static_cast<double>(point.tick); });
    if (after == points + count) return points[count - 1].value;
    const auto& a = *(after - 1); const auto& b = *after;
    return a.value + (static_cast<double>(b.value) - a.value) * (tick - static_cast<double>(a.tick)) / static_cast<double>(b.tick - a.tick);
}
inline double envelopeValue(const std::vector<EnvelopePoint>& points, double tick, double fallback) noexcept {
    return envelopeValue(points.data(), points.size(), tick, fallback);
}

} // namespace alien::timeline
