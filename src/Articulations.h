// REQ-10: a track's articulation list. Each articulation is a key switch: a note a sample instrument reads as
// "play the following notes this way". A note stores the key switch itself, so playback and MIDI export need no
// look-up, and the track's list only gives the keys their names.
#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace alien {
struct Articulation {
    juce::String name;
    int key{};
    bool operator==(const Articulation&) const = default;
};
namespace articulations {
inline constexpr int maxCount = 32;
inline bool valid(const std::vector<Articulation>& list) {
    if (list.size() > static_cast<std::size_t>(maxCount)) return false;
    for (const auto& a : list) if (a.name.trim().isEmpty() || a.name.length() > 64 || a.key < 0 || a.key > 127) return false;
    return true;
}
// "Staccato=24, Legato=25". False, leaving `out` alone, when any entry is not a name and a note number 0-127.
inline bool parse(const juce::String& text, std::vector<Articulation>& out) {
    std::vector<Articulation> list;
    for (const auto& entry : juce::StringArray::fromTokens(text, ",", "")) {
        if (entry.trim().isEmpty()) continue;
        const auto name = entry.upToLastOccurrenceOf("=", false, false).trim();
        const auto key = entry.fromLastOccurrenceOf("=", false, false).trim();
        if (!entry.containsChar('=') || key.isEmpty() || key.length() > 3 || !key.containsOnly("0123456789")) return false;
        list.push_back({name, key.getIntValue()});
    }
    if (!valid(list)) return false;
    out = std::move(list);
    return true;
}
inline juce::String text(const std::vector<Articulation>& list) {
    juce::StringArray parts;
    for (const auto& a : list) parts.add(a.name + "=" + juce::String(a.key));
    return parts.joinIntoString(", ");
}
}
}
