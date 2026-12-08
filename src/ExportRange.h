#pragma once
// P0-04 part 3: the export dialog's From bar / To bar, as the timeline ticks the render takes. Bars are counted from 1
// and To is included, following the song's meter changes; the range stops at the end of the song.
#include "Timeline.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <utility>

namespace alien::export_range {
struct Bars {
    int from{1}, to{1};
    bool operator==(const Bars&) const = default;
};
// How many bars the song has.
inline int songBars(const timeline::Timeline& t) {
    return static_cast<int>(std::max<std::int64_t>(1, t.meterMap().barsCovering(t.length())));
}
// The bars a tick range covers (to == -1: the end of the song).
inline Bars barsOf(const timeline::Timeline& t, std::int64_t from, std::int64_t to) {
    const auto meter = t.meterMap();
    const auto end = to < 0 ? t.length() : std::min(to, t.length());
    const int first = static_cast<int>(meter.barAt(static_cast<double>(std::max<std::int64_t>(0, from))).index) + 1;
    return {first, std::max(first, static_cast<int>(meter.barsCovering(end)))};
}
// The ticks of bars `from` to `to`, or nothing (and why) when they are not bars of the song in order.
inline std::optional<std::pair<std::int64_t, std::int64_t>> ticksOf(const timeline::Timeline& t, int from, int to, juce::String& error) {
    const int bars = songBars(t);
    if (from < 1 || to < from || to > bars) {
        error = "Choose bars from 1 to " + juce::String(bars) + ", the first no later than the last.";
        return std::nullopt;
    }
    const auto meter = t.meterMap();
    return std::make_pair(meter.tickOfBar(from - 1), std::min(meter.tickOfBar(to), t.length()));
}
} // namespace alien::export_range
