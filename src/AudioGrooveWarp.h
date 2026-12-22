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
// `strengthPercent` (0..100) is how far each marker travels from where the transient was found toward the groove's
// place (100 = all the way, 0 = unmoved). `humanizePercent` (0..100) adds a seeded shift of up to +/-30 ticks at 100,
// the same limit as the piano roll's random; the same seed gives the same result every time. A value outside 0..100
// returns the markers as they were.
inline std::vector<timeline::WarpMarker> applyToWarp(const std::vector<timeline::WarpMarker>& markers, const Template& groove,
                                                     const Settings& settings, std::int64_t contentZero,
                                                     int strengthPercent = 100, int humanizePercent = 0) {
    if (markers.size() < 3 || !settings.valid() || !timeline::validWarp(markers)) return markers;
    if (strengthPercent < 0 || strengthPercent > 100 || humanizePercent < 0 || humanizePercent > 100) return markers;
    constexpr std::int64_t step = PianoRollPattern::ticksPerStep;   // 240 ticks to a sixteenth
    const double timing = settings.amountPercent / 100.0 * settings.timingPercent / 100.0;
    std::vector<timeline::WarpMarker> result{markers.front()};
    for (std::size_t i = 1; i + 1 < markers.size(); ++i) {
        const auto& m = markers[i];
        const std::int64_t songTick = contentZero + m.tick;
        const std::int64_t sixteenth = static_cast<std::int64_t>(std::floor(static_cast<double>(songTick) / step + 0.5));
        const auto& cell = groove.grid[static_cast<std::size_t>(((sixteenth % Template::cells) + Template::cells) % Template::cells)];
        std::int64_t target = sixteenth * step + static_cast<std::int64_t>(std::llround(cell.timingTicks * timing)) - contentZero;
        target = m.tick + static_cast<std::int64_t>(std::llround(static_cast<double>(target - m.tick) * strengthPercent / 100.0));
        if (humanizePercent > 0) {   // a hash of the seed and the marker's place: stable under re-render, no random state
            std::uint64_t h = (static_cast<std::uint64_t>(settings.seed) + 0x9E3779B97F4A7C15ull) ^ (static_cast<std::uint64_t>(m.tick) * 0xBF58476D1CE4E5B9ull);
            h ^= h >> 31; h *= 0x94D049BB133111EBull; h ^= h >> 29;
            const double unit = static_cast<double>(h % 2001) / 1000.0 - 1.0;   // -1..1
            target += static_cast<std::int64_t>(std::llround(unit * 30.0 * humanizePercent / 100.0));
        }
        if (target <= result.back().tick || target >= markers.back().tick || target < 0) continue;
        result.push_back({target, m.seconds});
    }
    result.push_back(markers.back());
    return timeline::validWarp(result) ? result : markers;
}
} // namespace alien::groove
