#pragma once
#include "Automation.h"
#include "MacroLfo.h"
#include <algorithm>
#include <cmath>
#include <vector>

// PARITY-33 part 1: tools that reshape a stretch of an automation lane. Each takes the points of the lane and a range
// of ticks (both ends included) and returns the points that range should hold afterwards, in tick order, all inside
// the range. The caller writes them with WriteAutomationLane, which replaces just that range as one Undo step, so the
// tools change no file format and need no command of their own. Pure functions: nothing here touches a document.
namespace alien::automation_tools {
using automation::Point;
using automation::Curve;
using automation::maxPoints;
// The points of `points` from tick `from` to tick `to`, both included.
inline std::vector<Point> within(const std::vector<Point>& points, std::int64_t from, std::int64_t to) {
    std::vector<Point> held;
    for (const auto& p : points) if (p.tick >= from && p.tick <= to) held.push_back(p);
    return held;
}

// Thinning (Ramer-Douglas-Peucker): drops the points that a straight line between their neighbours matches to within
// `tolerance` (in the lane's own value units), keeping the first and last point of the range. A point that is not a
// straight (linear) segment start, such as a hold step or a curve, is kept as it is, since removing it would change
// the shape that the tolerance cannot measure. The result never lies further than `tolerance` from a line the
// original points drew between the kept ones, and it is never longer than the input.
inline std::vector<Point> thin(const std::vector<Point>& points, std::int64_t from, std::int64_t to, double tolerance) {
    const auto held = within(points, from, to);
    if (held.size() <= 2 || !(tolerance >= 0.0) || !std::isfinite(tolerance)) return held;
    std::vector<bool> keep(held.size(), false);
    keep.front() = keep.back() = true;
    for (std::size_t i = 0; i < held.size(); ++i) if (held[i].curve != Curve::linear) keep[i] = true;
    // Between two kept points, keep the point furthest from their line when it is further than the tolerance, and look at the
    // two halves. Iterative, so a long lane cannot overflow the stack.
    std::vector<std::pair<std::size_t, std::size_t>> spans;
    std::size_t start = 0;
    for (std::size_t i = 1; i < held.size(); ++i) if (keep[i]) { spans.emplace_back(start, i); start = i; }
    while (!spans.empty()) {
        const auto [a, b] = spans.back(); spans.pop_back();
        if (b <= a + 1) continue;
        const double t0 = static_cast<double>(held[a].tick), t1 = static_cast<double>(held[b].tick);
        const double v0 = held[a].value, v1 = held[b].value;
        double worst = -1.0; std::size_t at = a;
        for (std::size_t i = a + 1; i < b; ++i) {
            const double line = t1 > t0 ? v0 + (v1 - v0) * (static_cast<double>(held[i].tick) - t0) / (t1 - t0) : v0;
            const double away = std::abs(static_cast<double>(held[i].value) - line);
            if (away > worst) { worst = away; at = i; }
        }
        if (worst > tolerance) { keep[at] = true; spans.emplace_back(a, at); spans.emplace_back(at, b); }
    }
    std::vector<Point> result;
    for (std::size_t i = 0; i < held.size(); ++i) if (keep[i]) result.push_back(held[i]);
    return result;
}

// Scaling: moves every point in the range away from (factor above 1) or towards (below 1) the middle of the range's
// values by `factor`, kept inside [low, high]. 1 changes nothing; 0 flattens the range to its middle.
inline std::vector<Point> scale(const std::vector<Point>& points, std::int64_t from, std::int64_t to, double factor, float low, float high) {
    auto held = within(points, from, to);
    if (held.empty() || !std::isfinite(factor) || factor < 0.0) return held;
    float lowest = held.front().value, highest = lowest;
    for (const auto& p : held) { lowest = std::min(lowest, p.value); highest = std::max(highest, p.value); }
    const double middle = (static_cast<double>(lowest) + highest) / 2.0;
    for (auto& p : held) p.value = static_cast<float>(std::clamp(middle + (static_cast<double>(p.value) - middle) * factor, static_cast<double>(low), static_cast<double>(high)));
    return held;
}

// Stamping an LFO: replaces the range with `cycles` cycles of a wave of the given shape (LfoShape; MacroLfo.h), swinging
// `depth` (0 to 1) of the lane's half-range each way around `centre`, as straight segments through about sixteen
// points a cycle. The range's first and last ticks are points, so the stretch joins what lies either side.
inline std::vector<Point> stampLfo(std::int64_t from, std::int64_t to, int shape, double cycles, double depth, float centre, float low, float high,
                                   int pointsPerCycle = 16) {
    std::vector<Point> stamped;
    if (to <= from || !(cycles > 0.0) || !std::isfinite(cycles) || !std::isfinite(depth) || pointsPerCycle < 4) return stamped;
    const double span = static_cast<double>(to - from);
    const double want = std::ceil(cycles * pointsPerCycle);
    const std::size_t count = static_cast<std::size_t>(std::clamp(want, 2.0, static_cast<double>(maxPoints / 2))) + 1;
    const double swing = std::clamp(depth, 0.0, 1.0) * (static_cast<double>(high) - low) / 2.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double along = static_cast<double>(i) / static_cast<double>(count - 1);
        const auto tick = i + 1 == count ? to : from + static_cast<std::int64_t>(std::llround(span * along));
        if (!stamped.empty() && tick <= stamped.back().tick) continue;   // a range shorter than the points asked for
        Point p;
        p.tick = tick;
        p.value = static_cast<float>(std::clamp(centre + lfoShape(shape, along * cycles) * swing, static_cast<double>(low), static_cast<double>(high)));
        stamped.push_back(p);
    }
    return stamped;
}

// PARITY-33 part 2: the pencil. A hand-drawn stroke (the samples of a mouse drag, in the order they were made, each
// a tick and a value) becomes points on a grid of `step` ticks: the stroke is read as a line through its samples
// (a sample drawn later at the same tick wins; ticks before the first and after the last hold their end value), then
// valued at every multiple of `step` from the one at or below its first tick to the one at or above its last. Values
// are kept inside [low, high]. The points replace the lane between `from` and `to`, both included. A stroke too long
// for the lane's point limit gets a coarser grid, in whole steps, so it always fits. Empty when there is no stroke,
// the step is not above 0, or a sample is not a number.
struct Drawn { std::int64_t from{}, to{}; std::vector<Point> points; };
inline Drawn pencil(const std::vector<Point>& stroke, std::int64_t step, float low, float high) {
    Drawn drawn;
    if (stroke.empty() || step <= 0 || !(low <= high)) return drawn;
    for (const auto& p : stroke) if (!std::isfinite(p.value) || p.tick < 0) return drawn;
    std::vector<Point> path = stroke;
    std::stable_sort(path.begin(), path.end(), [](const Point& a, const Point& b) { return a.tick < b.tick; });
    // Of samples at one tick, the last one drawn stays.
    std::vector<Point> line;
    for (const auto& p : path) { if (!line.empty() && line.back().tick == p.tick) line.back() = p; else line.push_back(p); }
    const std::int64_t first = line.front().tick, last = line.back().tick;
    const std::int64_t limit = static_cast<std::int64_t>(maxPoints / 2);
    const auto span = [&](std::int64_t s) { return ((last + s - 1) / s - first / s) + 1; };
    std::int64_t grid = step;
    while (span(grid) > limit) grid += step;
    drawn.from = (first / grid) * grid;
    drawn.to = ((last + grid - 1) / grid) * grid;
    std::size_t at = 0;
    for (std::int64_t tick = drawn.from; tick <= drawn.to; tick += grid) {
        while (at + 1 < line.size() && line[at + 1].tick <= tick) ++at;
        double value;
        if (tick <= line.front().tick) value = line.front().value;
        else if (tick >= line.back().tick) value = line.back().value;
        else {
            const auto& a = line[at]; const auto& b = line[at + 1];
            value = a.value + (static_cast<double>(b.value) - a.value) * static_cast<double>(tick - a.tick) / static_cast<double>(b.tick - a.tick);
        }
        Point p;
        p.tick = tick; p.value = static_cast<float>(std::clamp(value, static_cast<double>(low), static_cast<double>(high)));
        drawn.points.push_back(p);
    }
    return drawn;
}
} // namespace alien::automation_tools
