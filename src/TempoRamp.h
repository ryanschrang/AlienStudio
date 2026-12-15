#pragma once
#include "Timeline.h"
#include <algorithm>
#include <cmath>
#include <vector>

// PARITY-24 part 2: a gradual tempo change (ritardando or accelerando). The Song's tempo map is stepped, so a ramp is
// written as a run of small steps whose tempo follows a straight line in beats from `startBpm` at `startTick` to
// `endBpm` at `endTick`. It needs no file format of its own: a project holds the steps like any other tempo changes,
// and an older build plays them as they are. Pure functions; the caller writes the result with SetTempoChange.
namespace alien::tempo_ramp {
inline constexpr int stepsPerBeat = 4;           // a step lasts a sixteenth note
inline constexpr std::size_t maxRampSteps = 256; // one ramp never uses more than this many tempo changes

// The tempo changes of a ramp: the step starting at `startTick` plays the tempo at its own middle, so the ramp reaches
// `endBpm` at `endTick`, where the last change holds it. Empty when the range, a tempo or the range's length is not usable.
inline std::vector<timeline::TempoChange> steps(std::int64_t startTick, std::int64_t endTick, double startBpm, double endBpm) {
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
        out.push_back({tick, std::clamp(startBpm + (endBpm - startBpm) * middle, timeline::minTempo, timeline::maxTempo)});
    }
    if (out.empty() || out.back().tick < endTick) out.push_back({endTick, endBpm});
    return out;
}
} // namespace alien::tempo_ramp
