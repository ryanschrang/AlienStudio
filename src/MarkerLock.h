#pragma once
#include "Timeline.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

// PARITY-43: hit markers locked to time. The stored seconds are the truth and the
// tick is derived from them after each tempo edit, so ticks' rounding never adds up.
namespace alien::marker_lock {

inline constexpr double maxSeconds = 1.0e7;

// Locks a marker at the time it is at now, or unlocks it. False when nothing changes.
inline bool set(timeline::Timeline& song, std::uint32_t id, bool on, double baseBpm) {
    for (auto& m : song.markers) {
        if (m.id != id) continue;
        if (on == (m.lockSeconds >= 0.0)) return false;
        m.lockSeconds = on ? timeline::TempoMap{song.tempoChanges, baseBpm}.secondsBetween(0.0, static_cast<double>(m.tick)) : -1.0;
        return true;
    }
    return false;
}

using Held = std::vector<std::pair<std::uint32_t, double>>; // marker id, seconds

// Call before a tempo edit. A marker whose tick no longer matches its stored time
// was moved by hand or with its section, so it takes the time it is at now.
inline Held hold(timeline::Timeline& song, double baseBpm) {
    const timeline::TempoMap map{song.tempoChanges, baseBpm};
    Held held;
    for (auto& m : song.markers) {
        if (m.lockSeconds < 0.0) continue;
        if (std::llround(map.tickAfter(0.0, m.lockSeconds)) != m.tick)
            m.lockSeconds = map.secondsBetween(0.0, static_cast<double>(m.tick));
        held.emplace_back(m.id, m.lockSeconds);
    }
    return held;
}

// Call after the edit: puts each held marker back at its time, and lengthens the
// song when a faster tempo pushed one past the end.
inline void restore(timeline::Timeline& song, const Held& held, double baseBpm) {
    if (held.empty()) return;
    const timeline::TempoMap map{song.tempoChanges, baseBpm};
    for (auto& m : song.markers)
        for (const auto& [id, seconds] : held)
            if (m.id == id) m.tick = std::llround(map.tickAfter(0.0, seconds));
    std::stable_sort(song.markers.begin(), song.markers.end(),
        [](const timeline::Marker& a, const timeline::Marker& b) { return a.tick < b.tick; });
    while (song.lengthBars < timeline::maxBars && !song.markers.empty() && song.markers.back().tick > song.length()) ++song.lengthBars;
    // A song at its longest keeps the marker at the end; its stored time brings it back.
    for (auto& m : song.markers) m.tick = std::min(m.tick, song.length());
}

} // namespace alien::marker_lock
