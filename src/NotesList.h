#pragma once
#include "ProjectDocument.h"
#include "Timeline.h"
#include <juce_core/juce_core.h>
#include <vector>

// REQ-13: every note in the project in one list, so none is lost: tracks first, in track order, then Song markers by position.
namespace alien::note_list {

struct Entry {
    bool onMarker{false};
    int track{-1};                // the track slot, for a track note
    std::uint32_t marker{};       // the marker id, for a marker note
    std::int64_t tick{};          // the marker's position
    juce::String name;            // the track's or marker's name
    juce::String text;            // the whole note
};

inline std::vector<Entry> collect(const ProjectDocument& doc, const timeline::Timeline& song) {
    std::vector<Entry> out;
    for (int t = 0; t < doc.trackCount(); ++t) {
        const auto& track = doc.tracks[static_cast<std::size_t>(t)];
        if (track.notes.isNotEmpty()) out.push_back({false, t, 0, 0, track.name, track.notes});
    }
    auto markers = song.markers;
    std::stable_sort(markers.begin(), markers.end(), [](const auto& a, const auto& b) { return a.tick < b.tick; });
    for (const auto& m : markers)
        if (!m.note.empty()) out.push_back({true, -1, m.id, m.tick, juce::String::fromUTF8(m.name.c_str()), juce::String::fromUTF8(m.note.c_str())});
    return out;
}

// One menu line: the first line of the note, cut short.
inline juce::String summary(const Entry& e, const juce::String& where) {
    auto first = e.text.upToFirstOccurrenceOf("\n", false, false).trim();
    if (first.length() > 40 || e.text.containsChar('\n')) first = first.substring(0, 40).trimEnd() + "...";
    return (e.onMarker ? (where + " " + e.name).trim() : "Track " + e.name) + ": " + first;
}

} // namespace alien::note_list
