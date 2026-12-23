#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "SessionCapacity.h"

namespace alien::automation {
// A send's lane follows its return's slot (sendA is always return A), so removing a return never moves another's curve.
enum class Parameter : int { volume = 0, pan = 1, sendA = 2, sendB = 3, sendC = 4, sendD = 5, sendE = 6, sendF = 7, sendG = 8, sendH = 9,
    // PARITY-15: settings of the track's built-in synth; a value is the setting's knob position, 0 to 1.
    synthCutoff = 10, synthResonance = 11, synthFilterEnv = 12, synthDrive = 13, synthCrush = 14, synthChorus = 15,
    // PARITY-33: a strip's mute switch. A stepped lane: its points are 0 (sounding) or 1 (muted) and each holds until the next.
    mute = 16 };
inline constexpr int synthParameterCount = 6;
inline constexpr int parametersPerTrack = 2 + maxReturns + synthParameterCount + 1;
static_assert(static_cast<int>(Parameter::mute) == parametersPerTrack - 1, "one send lane per return slot, then the synth's, then mute");
inline constexpr bool stepped(Parameter p) noexcept { return p == Parameter::mute; }
inline bool validParameter(Parameter p) noexcept { return static_cast<int>(p) >= 0 && static_cast<int>(p) < parametersPerTrack; }
inline int sendIndex(Parameter p) noexcept { return static_cast<int>(p) >= 2 && static_cast<int>(p) < 2 + maxReturns ? static_cast<int>(p) - 2 : -1; }
// The patch key a synth lane moves; empty for a mixer lane.
inline const char* synthKey(Parameter p) noexcept {
    switch (p) {
    case Parameter::synthCutoff: return "cutoff"; case Parameter::synthResonance: return "resonance";
    case Parameter::synthFilterEnv: return "filterEnv"; case Parameter::synthDrive: return "fxDrive";
    case Parameter::synthCrush: return "fxCrush"; case Parameter::synthChorus: return "fxChorus";
    default: return "";
    }
}
inline float minimum(Parameter p) noexcept { return p == Parameter::pan ? -1.0f : 0.0f; }
inline float maximum(Parameter p) noexcept { return p == Parameter::volume ? 2.0f : 1.0f; }
// How a point moves to the next. Exponential (P0 WS-5, format 63) starts slowly and speeds up, either way.
// Bezier (format 65) is a cubic shaped by the point's two handles.
enum class Curve : int { linear = 0, hold = 1, exponential = 2, bezier = 3 };
inline constexpr bool validCurve(Curve c) noexcept {
    return c == Curve::linear || c == Curve::hold || c == Curve::exponential || c == Curve::bezier;
}
// A bezier segment's two control points sit a third and two thirds of the way along it in time, so time maps
// straight to the curve's parameter and nothing has to be solved while playing. A handle is how far (0 to 1) from
// the left point's value towards the right point's its control point lies; the defaults make a straight line, and
// handles inside 0..1 keep the whole segment between its two values.
inline constexpr float defaultHandle1 = 1.0f / 3.0f, defaultHandle2 = 2.0f / 3.0f;
inline bool validHandle(float h) noexcept { return std::isfinite(h) && h >= 0.0f && h <= 1.0f; }
// The value `amount` (0 to 1) of the way from `from` to `to` along `curve`. Allocation-free; hold stays at `from`.
inline double interpolate(double from, double to, double amount, Curve curve,
                          float handle1 = defaultHandle1, float handle2 = defaultHandle2) noexcept {
    if (curve == Curve::hold) return from;
    if (curve == Curve::exponential) amount = (std::exp2(4.0 * amount) - 1.0) / 15.0;   // 2^(4a): 0 at 0, 1 at 1
    else if (curve == Curve::bezier) {
        const double t = amount, u = 1.0 - t;
        amount = 3.0 * u * u * t * handle1 + 3.0 * u * t * t * handle2 + t * t * t;
    }
    return from + (to - from) * amount;
}
// How a lane takes a recorded move (P0 WS-5, format 66): read plays it; write replaces what is there while the
// transport plays; latch starts writing at the first touch and keeps the last value until stop; touch writes only
// while the control is held and then returns to what was there. A document field, so it is saved and undone.
enum class WriteMode : int { read = 0, write = 1, latch = 2, touch = 3 };
inline constexpr bool validMode(WriteMode m) noexcept { return static_cast<int>(m) >= 0 && static_cast<int>(m) <= 3; }
inline const char* modeName(WriteMode m) noexcept {
    switch (m) { case WriteMode::read: return "read"; case WriteMode::write: return "write"; case WriteMode::latch: return "latch"; case WriteMode::touch: return "touch"; }
    return "";
}
inline constexpr std::size_t maxPoints = 4096;
struct Point {
    std::int64_t tick{};
    float value{};
    Curve curve{Curve::linear}; // interpolation from this point to the next
    float handle1{defaultHandle1}, handle2{defaultHandle2};   // a bezier curve's shape; only a bezier point moves them
    bool operator==(const Point&) const = default;
};
// A point's curve is known, and only a bezier point has handles other than the defaults.
inline bool validShape(const Point& p) noexcept {
    if (!validCurve(p.curve)) return false;
    if (p.curve == Curve::bezier) return validHandle(p.handle1) && validHandle(p.handle2);
    return p.handle1 == defaultHandle1 && p.handle2 == defaultHandle2;
}
inline bool validValue(Parameter parameter, float value) noexcept {
    return validParameter(parameter) && std::isfinite(value) && value >= minimum(parameter) && value <= maximum(parameter)
        && (!stepped(parameter) || value == 0.0f || value == 1.0f);
}
struct Lane {
    int track{};
    Parameter parameter{Parameter::volume};
    bool enabled{true};
    std::vector<Point> points;
    WriteMode mode{WriteMode::read};
    bool operator==(const Lane&) const = default;
    bool valid(int tracks, std::int64_t length) const noexcept {
        if (track < 0 || track >= tracks || !validParameter(parameter) || !validMode(mode)
            || points.size() > maxPoints) return false;
        std::int64_t last = -1;
        for (const auto& p : points) {
            if (p.tick < 0 || p.tick > length || p.tick <= last || !validValue(parameter, p.value)
                || !validShape(p)) return false;
            last = p.tick;
        }
        return true;
    }
    // Read-only, allocation-free and independent of the audio block size. Before
    // the first point and after the last point, hold the nearest endpoint.
    float valueAt(double tick, float fallback) const noexcept {
        if (!enabled || points.empty() || !std::isfinite(tick)) return fallback;
        const auto right = std::upper_bound(points.begin(), points.end(), tick,
            [](double at, const Point& p) { return at < static_cast<double>(p.tick); });
        if (right == points.begin()) return right->value;
        const auto& left = *(right - 1);
        if (right == points.end() || left.curve == Curve::hold || stepped(parameter)) return left.value;
        const double amount = (tick - static_cast<double>(left.tick)) / static_cast<double>(right->tick - left.tick);
        return static_cast<float>(interpolate(left.value, right->value, amount, left.curve, left.handle1, left.handle2));
    }
    // Message-thread editing only. A point at an existing tick replaces it.
    bool put(Point point) {
        if (point.tick < 0 || !validValue(parameter, point.value) || !validShape(point)) return false;
        auto at = std::lower_bound(points.begin(), points.end(), point.tick,
            [](const Point& p, std::int64_t tick) { return p.tick < tick; });
        if (at != points.end() && at->tick == point.tick) {
            if (*at == point) return false;
            *at = point; return true;
        }
        if (points.size() >= maxPoints) return false;
        points.insert(at, point); return true;
    }
};
} // namespace alien::automation
