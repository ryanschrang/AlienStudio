#pragma once
#include "ArrangementWarp.h"
#include "PianoRollGroove.h"

// PARITY-29: a Groove Pool groove on an audio clip, through its warp markers. Each detected transient's marker is moved
// onto the groove's position for its sixteenth (the sixteenth it is nearest, shifted by that cell's timing), so the warp
// stretches the audio to put every hit where the groove puts it. The audio is untouched in the document: only the
// markers change (SetSongClipWarp), one Undo step, and "Disable warp" or Undo brings the original timing back.
namespace alien::groove {

// `markers` are warp markers as detectWarpTransients makes them (ticks counted like Region::offset). `contentZero` is
// the Song tick of content tick 0 (Region::start - Region::offset), which says which sixteenth of the bar each marker
// is near. The first and last markers (the clip's ends) stay. A marker whose new place would touch its neighbour is
// dropped, so the result is always a valid warp; a bad setting or fewer than three markers returns them as they were.
inline std::vector<timeline::WarpMarker> applyToWarp(const std::vector<timeline::WarpMarker>& markers, const Template& groove,
                                                     const Settings& settings, std::int64_t contentZero) {
    if (markers.size() < 3 || !settings.valid() || !timeline::validWarp(markers)) return markers;
    constexpr std::int64_t step = PianoRollPattern::ticksPerStep;   // 240 ticks to a sixteenth
    const double timing = settings.amountPercent / 100.0 * settings.timingPercent / 100.0;
    std::vector<timeline::WarpMarker> result{markers.front()};
    for (std::size_t i = 1; i + 1 < markers.size(); ++i) {
        const auto& m = markers[i];
        const std::int64_t songTick = contentZero + m.tick;
        const std::int64_t sixteenth = static_cast<std::int64_t>(std::floor(static_cast<double>(songTick) / step + 0.5));
        const auto& cell = groove.grid[static_cast<std::size_t>(((sixteenth % Template::cells) + Template::cells) % Template::cells)];
        const std::int64_t target = sixteenth * step + static_cast<std::int64_t>(std::llround(cell.timingTicks * timing)) - contentZero;
        if (target <= result.back().tick || target >= markers.back().tick || target < 0) continue;
        result.push_back({target, m.seconds});
    }
    result.push_back(markers.back());
    return timeline::validWarp(result) ? result : markers;
}
} // namespace alien::groove
