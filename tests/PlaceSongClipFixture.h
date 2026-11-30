#pragma once
#include "CommandEngine.h"

namespace alien::test {
// Fixture convenience only: commands own mutation/history, while the existing
// read-only metadata helper identifies the accepted placement for later checks.
inline bool placeSongClip(ProjectController& controller, int row, int source, std::int64_t start,
                          std::uint32_t* placed = nullptr, std::int64_t length = 0) {
    const auto before = controller.timeline();
    const auto* label = song_clip::placesPattern(controller.document(),row,source) ? "Place pattern" : "Place clip";
    const auto result = command::CommandEngine(controller).batch({command::PlaceSongClip{row,source,start,length}},label);
    if (!result.ok || !result.changed) return false;
    if (placed) *placed = song_clip::placedClip(controller.document(),before,controller.timeline(),row,source,start);
    return true;
}
// A Session clip's notes, as the Piano Roll writes them.
inline command::Command notes(int track, int scene, const PianoRollPattern& pattern) {
    return command::SetClipNotes{track, scene, std::make_shared<const PianoRollPattern>(pattern)};
}
// Writes a Session clip's notes through SetClipNotes as one Undo step; true when accepted (a no-op included).
inline bool setNotes(ProjectController& controller, int track, int scene, const PianoRollPattern& pattern, const juce::String& label = "Edit notes") {
    return command::CommandEngine(controller).batch({notes(track, scene, pattern)}, label).ok;
}
// A whole-bar placement (the old Timeline::placeBars fixture shape) through the same command.
inline bool placeSongBars(ProjectController& controller, int row, int source, int startBar, int bars,
                          std::uint32_t* placed = nullptr) {
    const auto& t = controller.timeline();
    const auto start = t.tickOfBar(startBar);
    return placeSongClip(controller, row, source, start, placed, t.tickOfBar(static_cast<std::int64_t>(startBar) + bars) - start);
}
// Runs named commands as one fixture step; true when they were accepted and changed the project.
inline bool run(ProjectController& controller, const std::vector<command::Command>& commands, const juce::String& label = "Fixture") {
    const auto result = command::CommandEngine(controller).batch(commands, label);
    return result.ok && result.changed;
}
// A finished recording through RecordAudioTakes: passes of one file on `row`, with the pass at `active` playing (the
// last when omitted). Like a real recording, the audio goes into the row's first free Session cell. `ids` gets the new
// takes in the order they were played.
inline bool recordTakes(ProjectController& controller, int row, std::shared_ptr<SessionAudioClip> audio, const juce::File& file,
                        const std::vector<TakePlacement>& passes, timeline::Ids* ids = nullptr, std::size_t active = SIZE_MAX) {
    if (passes.empty()) return false;
    recorded_take::Take take{row, file, std::move(audio), passes[std::min(active, passes.size() - 1)]};
    if (passes.size() > 1) { take.passes = passes; take.activePass = std::min(active, passes.size() - 1); }
    const auto before = controller.timeline().takes.size();
    auto prepared = std::make_shared<recorded_take::Prepared>(recorded_take::Prepared{recorded_take::capture(controller.document()), {take}});
    if (!run(controller, {command::RecordAudioTakes{prepared}}, "Record")) return false;
    if (ids) { ids->clear(); const auto& takes = controller.timeline().takes; for (auto i = before; i < takes.size(); ++i) ids->push_back(takes[i].id); }
    return true;
}
} // namespace alien::test
