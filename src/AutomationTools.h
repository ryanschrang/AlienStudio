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

// PARITY-33 part 3: transforms. Flip mirrors the range's values top to bottom inside [low, high]: every value v becomes
// low + high - v. Every curve shape is a fraction of the way between its two values, so a flipped segment is exactly
// the original turned upside down, and the points' curves and handles stay as they are.
inline std::vector<Point> flip(const std::vector<Point>& points, std::int64_t from, std::int64_t to, float low, float high) {
    auto held = within(points, from, to);
    if (!(low <= high)) return held;
    for (auto& p : held) p.value = std::clamp(low + high - p.value, low, high);
    return held;
}

// Reverse plays the range backwards: a point at tick t moves to from + to - t. A segment's shape comes from the point
// on its left, so after reversing each segment takes the curve of the segment it mirrors. Linear segments stay linear
// and a bezier gets its handles mirrored (1 - handle2, 1 - handle1), which is exact. A hold segment holds its left
// value and jumps at its right end; reversed, it jumps at its left end, written as a hold point one tick later. An
// exponential segment reversed is no longer exponential: it is written as `exponentialPieces` straight pieces that
// follow it. The range's last point keeps the curve the range's last point had, so what follows the range is unchanged.
inline constexpr int exponentialPieces = 8;
inline std::vector<Point> reverse(const std::vector<Point>& points, std::int64_t from, std::int64_t to) {
    const auto held = within(points, from, to);
    if (held.size() < 2 || to < from) {
        auto single = held;
        for (auto& p : single) p.tick = from + to - p.tick;
        return single;
    }
    const auto mirrored = [&](std::int64_t tick) { return from + to - tick; };
    const auto plain = [](Point p, Curve c) { p.curve = c; p.handle1 = automation::defaultHandle1; p.handle2 = automation::defaultHandle2; return p; };
    std::vector<Point> out;
    // Walk the original from its last point back to its first. Segment k runs from held[k] to held[k + 1] with held[k]'s shape;
    // reversed it starts at held[k + 1]'s mirrored tick.
    for (std::size_t k = held.size() - 1; k-- > 0;) {
        const auto& a = held[k];
        const auto& b = held[k + 1];
        const auto start = mirrored(b.tick), end = mirrored(a.tick);
        Point first = b;
        first.tick = start;
        switch (a.curve) {
        case Curve::linear: out.push_back(plain(first, Curve::linear)); break;
        case Curve::bezier:
            first.curve = Curve::bezier;
            first.handle1 = 1.0f - a.handle2;
            first.handle2 = 1.0f - a.handle1;
            out.push_back(first);
            break;
        case Curve::hold:
            // The original showed a's value up to b, then b's. Backwards: b's value at the start, then a's straight away.
            out.push_back(plain(first, Curve::hold));
            if (end - start > 1) { Point next = plain(a, Curve::hold); next.tick = start + 1; out.push_back(next); }
            break;
        case Curve::exponential:
            for (int i = 0; i < exponentialPieces; ++i) {
                const double along = static_cast<double>(i) / exponentialPieces;   // along the reversed segment
                const auto tick = start + static_cast<std::int64_t>(std::llround(static_cast<double>(end - start) * along));
                if (!out.empty() && tick <= out.back().tick) continue;
                Point piece = plain(b, Curve::linear);
                piece.tick = tick;
                piece.value = static_cast<float>(automation::interpolate(a.value, b.value, 1.0 - along, Curve::exponential));
                out.push_back(piece);
            }
            break;
        }
    }
    Point last = held.front();
    last.tick = mirrored(last.tick);
    last.curve = held.back().curve;
    last.handle1 = held.back().handle1;
    last.handle2 = held.back().handle2;
    out.push_back(last);
    return out;
}

// Tilt leans the range: each point moves by an amount that grows in a straight line from -amount/2 at `from` to
// +amount/2 at `to`, where `amount` is a share of the lane's span (high - low); a negative amount leans it down.
// Values are kept inside [low, high]. Curves and handles stay as they are; only the points move.
inline std::vector<Point> tilt(const std::vector<Point>& points, std::int64_t from, std::int64_t to, double amount, float low, float high) {
    auto held = within(points, from, to);
    if (held.empty() || to <= from || !std::isfinite(amount) || !(low <= high)) return held;
    const double span = static_cast<double>(high) - low;
    for (auto& p : held) {
        const double along = static_cast<double>(p.tick - from) / static_cast<double>(to - from);
        p.value = static_cast<float>(std::clamp(p.value + amount * span * (along - 0.5), static_cast<double>(low), static_cast<double>(high)));
    }
    return held;
}

// PARITY-33 part 4: time skew bends WHEN things happen inside the range without moving its ends. A point at a share
// `along` of the way from `from` to `to` moves to the share along^power: a power above 1 pulls the points toward the
// start (they happen earlier, the range then lingers near its end), below 1 pushes them toward the end. Values, curves
// and handles stay as they are, so a segment keeps its shape and just takes more or less time. Two points that land on
// one tick keep the first. An empty range, a non-positive or non-finite power or a range with no length changes nothing.
inline std::vector<Point> skew(const std::vector<Point>& points, std::int64_t from, std::int64_t to, double power) {
    auto held = within(points, from, to);
    if (held.empty() || to <= from || !(power > 0.0) || !std::isfinite(power)) return held;
    std::vector<Point> bent;
    for (auto p : held) {
        const double along = static_cast<double>(p.tick - from) / static_cast<double>(to - from);
        p.tick = std::clamp(from + static_cast<std::int64_t>(std::llround(std::pow(along, power) * static_cast<double>(to - from))), from, to);
        if (!bent.empty() && bent.back().tick >= p.tick) continue;
        bent.push_back(p);
    }
    return bent;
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
