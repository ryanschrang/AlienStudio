#pragma once
// PLAYER-01: kept Session Player parts follow the chord track. A chord edit asks which parts are still exactly as the
// player wrote them, makes the edit, and writes those again. A part a person has changed is left alone, so nothing
// is stored to detect it: the notes are compared with what the player plays for the chords of that moment.
#include "ClipNotesCommands.h"
#include "MidiClipExport.h"
#include "PianoRollProcessing.h"
#include "ProjectDocument.h"
#include "SessionPlayer.h"
#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace alien::session_player {

// Where a track's Song MIDI clips start notes from `from` up to `to`, in order, each tick once. A muted clip and
// audio are not followed.
inline std::vector<std::int64_t> onsetsOf(const ProjectDocument& d, int row, std::int64_t from, std::int64_t to) {
    std::vector<midi_export::ExportNote> notes;
    for (const auto& r : d.timeline.regions) {
        const auto start = std::max(r.start, from), end = std::min(r.end(), to);
        if (r.isPattern() || r.row != row || r.muted || end <= start) continue;
        const auto clip = d.placementContent(r);
        if (clip.isAudioClip() || clip.pattern == nullptr) continue;
        midi_export::detail::collectPianoRollNotes(*clip.pattern, r.offset + (start - r.start), r.offset + (end - r.start), start, 0, notes);
    }
    std::vector<std::int64_t> ticks;
    for (const auto& n : notes) ticks.push_back(n.startTicks);
    std::sort(ticks.begin(), ticks.end());
    ticks.erase(std::unique(ticks.begin(), ticks.end()), ticks.end());
    return ticks;
}

using ClipNotes = std::vector<std::pair<std::uint64_t, std::shared_ptr<const PianoRollPattern>>>;   // library clip, notes

// The notes each of a part's clips should hold for the Song as it is now. Nothing when a clip is gone, moved,
// trimmed or on a frozen track, or the followed track is gone: such a part is not rewritten.
inline std::optional<ClipNotes> wanted(const ProjectDocument& d, const Part& part) {
    std::vector<std::int64_t> rhythm;
    if (part.follow) {
        const int row = d.trackSlot(*part.follow, TrackRole::session);
        if (row < 0) return std::nullopt;
        rhythm = onsetsOf(d, row, part.from, part.to);
    }
    const auto parts = pieces(d.timeline, part.from, part.to,
                              perform(d.timeline, part.from, part.to, part.settings, part.follow ? &rhythm : nullptr));
    ClipNotes out;
    for (const auto id : part.clips) {
        const auto r = std::find_if(d.timeline.regions.begin(), d.timeline.regions.end(),
                                    [&](const timeline::Region& region) { return region.clip == id; });
        if (r == d.timeline.regions.end() || r->offset != 0 || r->row < 0 || r->row >= d.trackCount()
            || d.tracks[static_cast<std::size_t>(r->row)].settings.frozen())
            return std::nullopt;
        const auto piece = std::find_if(parts.begin(), parts.end(), [&](const Piece& p) { return p.start == r->start; });
        auto pattern = std::make_shared<PianoRollPattern>();
        if (piece != parts.end()) {
            if (piece->length != r->length) return std::nullopt;
            *pattern = piece->pattern;
        } else pattern->loopSteps = static_cast<int>((r->length + PianoRollPattern::ticksPerStep - 1) / PianoRollPattern::ticksPerStep);
        out.emplace_back(r->clip, std::move(pattern));
    }
    return out;
}

// Which kept parts are still as written. Ask before changing the chords, and give the answer to rewrite() after.
inline std::vector<std::size_t> stillAsWritten(const ProjectDocument& d) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < d.playerParts.size(); ++i) {
        const auto notes = wanted(d, d.playerParts[i]);
        if (notes && std::all_of(notes->begin(), notes->end(), [&](const auto& n) {
                const auto now = d.contentOf(library::ClipId{n.first}).pattern;
                return now != nullptr && samePianoRollPattern(*now, *n.second);
            }))
            out.push_back(i);
    }
    return out;
}

inline void rewrite(ProjectDocument& d, const std::vector<std::size_t>& parts) {
    for (const auto i : parts) {
        if (i >= d.playerParts.size()) continue;
        const auto notes = wanted(d, d.playerParts[i]);
        if (!notes) continue;
        for (const auto& [clip, pattern] : *notes) {
            clip_notes::Edit edit;
            edit.kind = clip_notes::Kind::placement;
            edit.placement = clip;
            edit.notes = pattern;
            clip_notes::apply(d, edit);
        }
    }
}

// Keeps a part that was just written into the Song regions `made`, and forgets kept parts no region plays any more.
inline void keep(ProjectDocument& d, Part part, const std::vector<std::uint32_t>& made) {
    std::erase_if(d.playerParts, [&](const Part& p) {
        return std::none_of(d.timeline.regions.begin(), d.timeline.regions.end(),
                            [&](const timeline::Region& r) { return std::find(p.clips.begin(), p.clips.end(), r.clip) != p.clips.end(); });
    });
    if (d.playerParts.size() >= maxKeptParts) d.playerParts.erase(d.playerParts.begin());
    part.clips.clear();
    for (const auto id : made)
        if (const auto* r = d.timeline.find(id); r != nullptr && r->ownsClip()) part.clips.push_back(r->clip);
    if (!part.clips.empty()) d.playerParts.push_back(std::move(part));
}

} // namespace alien::session_player
