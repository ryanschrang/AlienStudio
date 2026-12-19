#pragma once
#include "Timeline.h"
#include <algorithm>
#include <cmath>
#include <vector>

// PARITY-24 part 2: a gradual tempo change (ritardando or accelerando). The Song's tempo map is stepped, so a ramp is
// written as a run of small steps whose tempo follows a line (or, from part 3, a curve; see Shape) in beats from `startBpm` at `startTick` to
// `endBpm` at `endTick`. It needs no file format of its own: a project holds the steps like any other tempo changes,
// and an older build plays them as they are. Pure functions; the caller writes the result with SetTempoChange.
namespace alien::tempo_ramp {
inline constexpr int stepsPerBeat = 4;           // a step lasts a sixteenth note
inline constexpr std::size_t maxRampSteps = 256; // one ramp never uses more than this many tempo changes

// PARITY-24 part 3: the shape of a ramp, as how far (0 to 1) the tempo has gone from start to end when a share `x`
// (0 to 1) of the ramp's beats has passed. Straight is a line; Ease in changes slowly at first and quickly at the end;
// Ease out the reverse; S-curve starts and ends gently and changes fastest in the middle. Every shape starts at 0,
// ends at 1 and never turns back, so a ramp up never slows down on the way.
enum class Shape : int { straight = 0, easeIn = 1, easeOut = 2, sCurve = 3 };
inline constexpr int shapeCount = 4;
inline double shaped(Shape shape, double x) noexcept {
    x = std::clamp(x, 0.0, 1.0);
    switch (shape) {
    case Shape::easeIn: return x * x;
    case Shape::easeOut: return 1.0 - (1.0 - x) * (1.0 - x);
    case Shape::sCurve: return x * x * (3.0 - 2.0 * x);
    case Shape::straight: break;
    }
    return x;
}

// The tempo changes of a ramp: the step starting at `startTick` plays the tempo at its own middle, so the ramp reaches
// `endBpm` at `endTick`, where the last change holds it. Empty when the range, a tempo or the range's length is not usable.
inline std::vector<timeline::TempoChange> steps(std::int64_t startTick, std::int64_t endTick, double startBpm, double endBpm,
                                                Shape shape = Shape::straight) {
    std::vector<timeline::TempoChange> out;
    if (startTick < 0 || endTick <= startTick || !timeline::validTempo(startBpm) || !timeline::validTempo(endBpm)) return out;
    const double beats = static_cast<double>(endTick - startTick) / static_cast<double>(timeline::ticksPerBeat);
    const auto wanted = static_cast<std::size_t>(std::ceil(beats * stepsPerBeat));
    const std::size_t count = std::clamp<std::size_t>(wanted, 1, maxRampSteps);
    const double span = static_cast<double>(endTick - startTick);
    for (std::size_t i = 0; i < count; ++i) {
        const auto tick = startTick + static_cast<std::int64_t>(std::llround(span * static_cast<double>(i) / static_cast<double>(count)));
        if (!out.empty() && tick <= out.back().tick) continue;   // a very short ramp cannot have more steps than ticks
        const double middle = (static_cast<double>(i) + 0.5) / static_cast<double>(count);
        out.push_back({tick, std::clamp(startBpm + (endBpm - startBpm) * shaped(shape, middle), timeline::minTempo, timeline::maxTempo)});
    }
    if (out.empty() || out.back().tick < endTick) out.push_back({endTick, endBpm});
    return out;
}
} // namespace alien::tempo_ramp
