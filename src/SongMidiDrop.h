#pragma once
#include "CommandEngine.h"
#include "MidiClipImport.h"
#include "PianoRollNoteInsert.h"
#include "ProjectController.h"
#include <algorithm>
#include <memory>
#include <vector>

// A MIDI file dropped on the Song timeline: its notes and controllers as note clips on one track, from where it was
// dropped. Every track and channel of the file goes into them, as an import into the piano roll does, and its tempo is
// not taken over. A clip holds at most 256 steps (16 bars of 4/4), so a longer file becomes several clips.
namespace alien::song_midi_drop {

struct Converted {
    std::shared_ptr<song_clip::Pasted> clips;   // starts are from the drop; null when the file has nothing to place
    int notes{};
    bool truncated{};   // notes left out: a clip holds only so many
};

inline Converted convert(const midi_import::ImportedClip& file, int row, const juce::String& name) {
    constexpr std::int64_t step = PianoRollPattern::ticksPerStep;
    constexpr std::int64_t chunk = static_cast<std::int64_t>(PianoRollPattern::maxLoopSteps) * step;
    Converted out;
    if (!file.ok()) return out;
    const auto notes = midi_import::pianoRollNotes(file);
    // To whole bars of the file's time signature, and never shorter than what is in it.
    std::int64_t end = file.lengthTicks;
    for (const auto& n : file.notes) end = std::max<std::int64_t>(end, static_cast<std::int64_t>(n.startTicks) + n.lengthTicks);
    for (const auto& point : file.controllers) end = std::max<std::int64_t>(end, static_cast<std::int64_t>(point.tick) + 1);
    const std::int64_t bar = file.barTicks > 0 ? file.barTicks : timeline::ticksPerBar;
    end = std::min<std::int64_t>((end + bar - 1) / bar * bar, timeline::maxLength);

    auto clips = std::make_shared<song_clip::Pasted>();
    std::uint32_t next = 0;
    for (std::int64_t from = 0; from < end; from += chunk) {
        const auto length = std::min(chunk, end - from);
        PianoRollPattern pattern;
        pattern.loopSteps = static_cast<int>((length + step - 1) / step);
        std::vector<PianoRollNote> here;
        for (auto note : notes) {
            const std::int64_t start = PianoRollPattern::toTicks(note.startStep);
            if (start < from || start >= from + length) continue;
            note.startStep = PianoRollPattern::fromTicks(static_cast<int>(start - from));
            here.push_back(note);
        }
        const auto added = insertNotes(pattern, here, 0.0);   // cuts a note at the clip's end
        out.notes += added.added;
        out.truncated = out.truncated || added.skipped > 0;
        int controllers = 0;
        for (auto point : file.controllers) {
            if (point.tick < from || point.tick >= from + length) continue;
            point.tick -= static_cast<int>(from);
            if (pattern.setControllerPoint(point)) ++controllers;
        }
        if (added.added == 0 && controllers == 0) continue;
        timeline::Region region;
        region.id = ++next;
        region.row = row;
        region.source = -1;   // a placement clip belongs to no scene
        region.start = from;
        region.length = length;
        region.clip = next;   // names the entry in `placements`; the paste gives it a library clip of its own
        clips->placements[region.clip] = {std::make_shared<const PianoRollPattern>(std::move(pattern)), name};
        clips->clips.regions.push_back(region);
    }
    // Silence before the first clip is kept: the file starts where it was dropped.
    if (!clips->clips.regions.empty()) out.clips = std::move(clips);
    return out;
}

// Places `file` on track `row` from `tick`, as one Undo step. Like a sample dropped on the Song, it needs free room:
// existing clips are never replaced. Returns what to tell the person; `placed` says whether anything changed.
inline juce::String place(ProjectController& controller, const juce::File& file, int row, std::int64_t tick, bool* placed = nullptr) {
    if (placed != nullptr) *placed = false;
    const auto& d = controller.document();
    if (row < 0 || row >= d.trackCount()) return "Drop a MIDI file on a track's lane. Nothing was imported.";
    if (controller.isTrackFrozen(row)) return "Unfreeze the track before adding a clip to it.";
    const auto read = midi_import::read(file);
    if (!read.ok()) return "No changes: " + read.error;
    const auto name = file.getFileNameWithoutExtension();
    const auto converted = convert(read, row, name);
    if (converted.clips == nullptr) return "No changes: " + name + " has no notes to place.";
    for (const auto& added : converted.clips->clips.regions)
        for (const auto& there : d.timeline.regions)
            if (there.row == row && there.start < tick + added.end() && tick + added.start < there.end())
                return "Choose a free Song range; existing clips are preserved.";
    const auto result = command::CommandEngine(controller).batch({command::PasteSongClips{converted.clips, tick, 0}}, "Import MIDI file");
    if (!result.ok) return result.error;
    if (placed != nullptr) *placed = result.changed;
    juce::String text = "Imported " + juce::String(converted.notes) + (converted.notes == 1 ? " note" : " notes") + " from " + name
        + " onto " + d.tracks[static_cast<std::size_t>(row)].name + ".";
    if (converted.truncated) text += " Some notes were left out.";
    return text;
}

} // namespace alien::song_midi_drop
