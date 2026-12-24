#pragma once
#include "ProjectDocument.h"
#include "SessionPlayerParts.h"
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <type_traits>
#include <variant>

// Pure document edits for the clips placed in the Song: placing a Session cell or rack pattern, moving, trimming, slipping, deleting, muting,
// gain, fades, crossfades, groups, audio source looping and reversing, warp markers, and splitting, duplicating and
// copying and pasting them, comping or forgetting recorded takes, and moving a section with the clips and chords inside it. The controller and command Preview share them, so
// what Preview predicts is what the live edit does. New clips take the next Song ids; a Preview hands out the
// same ones (timeline::id_stream).
namespace alien::song_clip {
enum class Kind { move, trimStart, trimEnd, slip, remove, mute, gain, fades, fadeIn, fadeOut, fadeShape, clearFades,
                  crossfade, group, ungroup, loopSource, reverse, split, duplicate, copy, comp, forget,
                  pitch, setWarp, addWarp, moveWarp, removeWarp, place, paste, moveSection, copySection, swapSections, stretch, addVersion, playVersion, renameVersion, removeVersion, envelope, compPlaylist };
inline constexpr bool versionEdit(Kind k) noexcept { return k >= Kind::addVersion && k <= Kind::removeVersion; }
// What a Song Paste carries: the copied clips, with rows and sources already this project's and starts relative to
// the earliest, and the placement clips' notes and names as they were copied, so a paste can bring back one that was
// cut (or edited since) as part of its own edit.
struct CopiedAutomation {
    TrackId owner;
    std::variant<automation::Lane, automation::ParameterLane, automation::MacroLane, automation::MidiFxLane> lane;
};
struct Pasted {
    timeline::Clipboard clips;
    std::vector<CopiedAutomation> automation;
    std::int64_t discardedLead{};   // time before the first clip left after stale sources were filtered
    std::map<std::uint64_t, std::pair<std::shared_ptr<const PianoRollPattern>, juce::String>> placements;
    std::optional<session_player::Part> part;   // PLAYER-01: a Session Player part to keep following the chords
};
struct Edit {
    Kind kind{Kind::move};
    timeline::Ids clips;            // the clips, by region id; trims and fade handles use one, a crossfade left then right
    std::int64_t ticks{};           // a move, slip or copy distance, a trim's new edge or split tick, a fade or crossfade length (fades: fade in)
    std::int64_t fadeOut{};         // fades
    int lanes{};                    // move, copy: rack lanes
    double gain{1.0};               // gain
    int semitones{}, cents{};       // pitch
    bool on{};                      // mute, loopSource, reverse
    timeline::FadeEdge edge{};      // fadeShape
    timeline::FadeCurve curve{};    // fadeShape
    std::uint32_t group{};          // group: the new group's id
    std::uint32_t take{};           // comp, forget: the recorded take's id (`clips` is empty)
    std::int64_t end{};             // comp: plays the take from `ticks` to `end`
    std::vector<timeline::WarpMarker> warp;   // setWarp: the clip's whole marker list (empty: no warp)
    std::optional<timeline::WarpMode> warpMode; // unset preserves the clip's current choice
    int index{};                    // moveWarp, removeWarp: which marker; addWarp and moveWarp use `ticks` as its source tick
    int row{}, source{};            // place: a track and scene, or a rack lane row and pattern; `ticks` is the start
    std::int64_t length{};          // place: in ticks; 0 is the clip's natural length
    std::shared_ptr<const Pasted> pasted;   // paste: what is pasted; `ticks` is where and `lanes` moves rack patterns
    std::uint32_t section{};        // moveSection, copySection: the section's id; `ticks` is where it goes (`clips` is empty)
    std::uint32_t other{};          // swapSections: the second section's id (`section` is the first)
    std::vector<timeline::EnvelopePoint> points;   // envelope: the whole new list
    timeline::ClipEnvelopeTarget target{};         // envelope
    std::optional<std::int64_t> loop{};            // envelope: its repeat length in ticks, 0 follows the clip; absent keeps it
    std::optional<int> controller{};               // cc envelope: the controller it drives; absent keeps it
    std::string name;               // renameVersion (`row` is the track, `index` the playlist/version number from 1)
    bool followAutomation{};      // move, copy, duplicate and trim: carry or trim track-owned automation
    // compPlaylist: `row` is the track, `index` the playlist number from 1, `ticks`..`end` the range to pull in
};

inline bool audioOnly(Kind k) noexcept {
    return k == Kind::gain || k == Kind::fades || k == Kind::fadeIn || k == Kind::fadeOut || k == Kind::fadeShape
        || k == Kind::clearFades || k == Kind::crossfade || k == Kind::loopSource || k == Kind::reverse || k == Kind::stretch || k == Kind::envelope;
}
inline bool warpEdit(Kind k) noexcept { return k == Kind::setWarp || k == Kind::addWarp || k == Kind::moveWarp || k == Kind::removeWarp; }
inline bool oneClip(Kind k) noexcept { return k == Kind::trimStart || k == Kind::trimEnd || k == Kind::fadeIn || k == Kind::fadeOut || k == Kind::stretch || k == Kind::envelope || warpEdit(k); }
inline bool creates(Kind k) noexcept { return k == Kind::split || k == Kind::duplicate || k == Kind::copy || k == Kind::comp || k == Kind::place || k == Kind::paste; }
inline bool takeEdit(Kind k) noexcept { return k == Kind::comp || k == Kind::forget; }

// What a placement of `source` on `row` really places: a Session cell that holds a rack clip places that clip's rack
// pattern on the first rack lane, as the Session menu's "Place in Song" always has.
struct Placement { int row{}, source{}; };
inline Placement placement(const ProjectDocument& d, int row, int source) {
    if (!timeline::isPatternRow(row) && d.isValidCell(row, source) && d.clip(row, source).rackClip != 0)
        return {timeline::rackRowBase, d.rackPatternForClip(d.clip(row, source).rackClip)};
    return {row, source};
}
inline bool placesPattern(const ProjectDocument& d, int row, int source) { return timeline::isPatternRow(placement(d, row, source).row); }

// How long a clip or pattern naturally lasts in the Song, in ticks: its loop for MIDI and rack patterns, its running
// time at the Song's tempo from `start` for audio (rounded up to a sixteenth so it ends on the grid).
inline std::int64_t naturalLength(const ProjectDocument& d, int row, int source, std::int64_t start = 0) {
    using namespace timeline;
    if (isPatternRow(row)) {
        if (!d.channelRack.validPattern(source)) return ticksPerBar;
        return static_cast<std::int64_t>(d.channelRack.pattern(source).length) * ticksPerStep;
    }
    if (!d.isValidCell(row, source)) return ticksPerBar;
    const auto& clip = d.clip(row, source);
    if (clip.audio != nullptr && clip.audio->sampleRate > 0.0) {
        const TempoMap tempo{d.timeline.tempoChanges, static_cast<double>(d.bpm)};
        const double seconds = static_cast<double>(clip.audio->frames) / clip.audio->sampleRate;
        const double ticks = tempo.tickAfter(static_cast<double>(start), seconds) - static_cast<double>(start);
        return std::clamp<std::int64_t>(static_cast<std::int64_t>(std::ceil(ticks / ticksPerStep)) * ticksPerStep, ticksPerStep, maxLength);
    }
    return static_cast<std::int64_t>(clip.notes().loopSteps) * ticksPerStep;
}

// The id of the clip a placement of `source` on `row` put in the Song (`before` became `after`), or 0. Placing clears
// its range on its row, so the placed clip is the only one there that starts at `start` and was not there before.
inline std::uint32_t placedClip(const ProjectDocument& d, const timeline::Timeline& before, const timeline::Timeline& after,
                                int row, int source, std::int64_t start) {
    const auto where = placement(d, row, source);
    for (const auto& r : after.regions)
        if (r.row == where.row && r.start == start && before.find(r.id) == nullptr) return r.id;
    return 0;
}

using ClipRanges = std::map<int, std::vector<std::pair<std::int64_t, std::int64_t>>>;

inline bool includesTick(const ClipRanges::mapped_type& ranges, std::int64_t tick) {
    return std::any_of(ranges.begin(), ranges.end(), [tick](const auto& range) {
        return tick >= range.first && tick < range.second;
    });
}

// Clipboard and clip edits use the same track ownership. Global racks have no Song clip row.
template<class Song, class Visit>
bool visitClipLanes(const ProjectDocument& d, Song& song, const ClipRanges& ranges, Visit visit) {
    if (ranges.empty()) return true;
    const auto visitLanes = [&](auto& lanes, auto owner) {
        for (auto& lane : lanes) {
            const auto track = ranges.find(owner(lane));
            if (track != ranges.end() && !visit(lane, track->first, track->second)) return false;
        }
        return true;
    };
    const auto trackIndex = [](const auto& lane) { return lane.track; };
    const auto rackOwner = [&](const automation::MacroLane& lane) { return d.trackSlot(TrackId{lane.track}, TrackRole::session); };
    const auto pluginOwner = [&](const automation::ParameterLane& lane) {
        const auto found = std::find_if(ranges.begin(), ranges.end(), [&](const auto& track) {
            return d.tracks[static_cast<std::size_t>(track.first)].plugins.hasDevice(lane.target.instance);
        });
        return found == ranges.end() ? -1 : found->first;
    };
    return visitLanes(song.automationLanes, trackIndex) && visitLanes(song.midiFxLanes, trackIndex)
        && visitLanes(song.macroLanes, rackOwner) && visitLanes(song.parameterLanes, pluginOwner);
}

inline bool mergeAutomationPoints(std::vector<automation::Point>& points, const std::vector<automation::Point>& incoming) {
    std::vector<automation::Point> merged;
    merged.reserve(points.size() + incoming.size());
    // The arriving point takes precedence at a destination tick already in use.
    std::set_union(incoming.begin(), incoming.end(), points.begin(), points.end(), std::back_inserter(merged),
                   [](const auto& a, const auto& b) { return a.tick < b.tick; });
    if (merged.size() > automation::maxPoints) return false;
    points = std::move(merged);
    return true;
}

// A point at the start is included. A point at the end belongs to the following range.
inline bool followClipAutomation(const ProjectDocument& d, timeline::Timeline& after, const Edit& edit, std::int64_t delta) {
    const bool trimming = edit.kind == Kind::trimStart || edit.kind == Kind::trimEnd;
    const bool cutting = edit.kind == Kind::remove;
    const bool moving = edit.kind == Kind::move;
    if (!trimming && !cutting && delta == 0) return true;
    ClipRanges ranges;
    for (const auto id : edit.clips) {
        const auto* original = d.timeline.find(id);
        if (original == nullptr || original->isPattern()) continue;
        auto start = original->start;
        auto end = original->end();
        if (trimming) {
            const auto* trimmed = after.find(id);
            if (trimmed == nullptr) continue;
            if (edit.kind == Kind::trimStart) end = trimmed->start;
            else start = trimmed->end();
        }
        if (start < end) ranges[original->row].emplace_back(start, end);
    }
    return visitClipLanes(d, after, ranges, [&](auto& lane, int, const auto& intervals) {
        const auto inside = [&](const auto& point) { return includesTick(intervals, point.tick); };
        if (trimming || cutting) {
            std::erase_if(lane.points, inside);
            return true;
        }
        // Collect from the original lane so intersecting source and destination ranges move a point once.
        std::vector<automation::Point> shifted;
        for (auto point : lane.points) {
            if (!inside(point)) continue;
            point.tick += delta;
            shifted.push_back(point);
        }
        if (shifted.empty()) return true;
        if (moving) std::erase_if(lane.points, inside);
        return mergeAutomationPoints(lane.points, shifted);
    });
}

inline std::vector<CopiedAutomation> copyClipAutomation(const ProjectDocument& d, const timeline::Ids& ids) {
    ClipRanges ranges;
    auto earliest = timeline::maxLength;
    for (const auto id : ids) {
        const auto* clip = d.timeline.find(id);
        if (clip == nullptr) continue;
        earliest = std::min(earliest, clip->start);
        if (!clip->isPattern()) ranges[clip->row].emplace_back(clip->start, clip->end());
    }
    std::vector<CopiedAutomation> copied;
    visitClipLanes(d, d.timeline, ranges, [&](const auto& lane, int row, const auto& intervals) {
        auto snapshot = lane;
        std::erase_if(snapshot.points, [&](const auto& point) { return !includesTick(intervals, point.tick); });
        if (snapshot.points.empty()) return true;
        for (auto& point : snapshot.points) point.tick -= earliest;
        copied.push_back({d.trackId(TrackRole::session, row), std::move(snapshot)});
        return true;
    });
    return copied;
}

template<class Lane, class Match>
bool pasteAutomationLane(std::vector<Lane>& lanes, Lane incoming, Match match) {
    if (auto found = std::find_if(lanes.begin(), lanes.end(), match); found != lanes.end())
        return mergeAutomationPoints(found->points, incoming.points);
    incoming.mode = automation::WriteMode::read;
    lanes.push_back(std::move(incoming));
    return true;
}

inline bool pasteClipAutomation(const ProjectDocument& d, timeline::Timeline& next, const Pasted& source, std::int64_t at) {
    if (source.automation.empty()) return true;
    ClipRanges surviving;
    for (const auto& clip : source.clips.regions)
        if (!clip.isPattern()) surviving[clip.row].emplace_back(clip.start, clip.end());
    for (const auto& entry : source.automation) {
        const int track = d.trackSlot(entry.owner, TrackRole::session);
        const auto row = surviving.find(track);
        if (row == surviving.end()) continue;
        const auto& current = d.tracks[static_cast<std::size_t>(track)];
        const auto paste = [&](auto lane) {
            using Lane = decltype(lane);
            std::erase_if(lane.points, [&](const auto& point) {
                return !includesTick(row->second, point.tick - source.discardedLead);
            });
            if (lane.points.empty()) return true;
            for (auto& point : lane.points) point.tick += at - source.discardedLead;
            if constexpr (std::is_same_v<Lane, automation::Lane>) {
                const auto parameter = lane.parameter;
                const int send = automation::sendIndex(parameter);
                if (send >= 0 && !d.returns[static_cast<std::size_t>(send)].used) return true;
                lane.track = track;
                return pasteAutomationLane(next.automationLanes, std::move(lane), [&](const auto& present) {
                    return present.track == track && present.parameter == parameter;
                });
            } else if constexpr (std::is_same_v<Lane, automation::ParameterLane>) {
                const auto target = lane.target;
                if (!current.plugins.hasDevice(target.instance)) return true;
                return pasteAutomationLane(next.parameterLanes, std::move(lane), [&](const auto& present) {
                    return present.target == target;
                });
            } else if constexpr (std::is_same_v<Lane, automation::MacroLane>) {
                const int macro = lane.macro;
                lane.track = entry.owner.value;
                return pasteAutomationLane(next.macroLanes, std::move(lane), [&](const auto& present) {
                    return present.track == entry.owner.value && present.macro == macro;
                });
            } else {
                const auto device = lane.device;
                const int parameter = lane.param;
                const int index = current.settings.midiFx.indexOfId(device);
                if (index < 0 || parameter >= midifx::info(current.settings.midiFx.devices[static_cast<std::size_t>(index)].kind).params)
                    return true;
                lane.track = track;
                return pasteAutomationLane(next.midiFxLanes, std::move(lane), [&](const auto& present) {
                    return present.track == track && present.device == device && present.param == parameter;
                });
            }
        };
        if (!std::visit(paste, entry.lane)) return false;
    }
    return true;
}

// Either why the edit is refused, or the Song it leaves (none when it changes nothing), and for a paste that brings
// back placement clips, the clip library that holds them. A paste also names the clips it pasted.
struct Outcome { juce::String why; std::optional<timeline::Timeline> next; std::optional<library::Library> library; timeline::Ids made; };

inline Outcome outcome(const ProjectDocument& d, const Edit& e) {
    using namespace timeline;
    const auto& song = d.timeline;
    const auto refuse = [](juce::String why) { Outcome o; o.why = std::move(why); return o; };
    if (takeEdit(e.kind)) {
        // A take is a kept recording pass, not a clip in the Song. Forgetting one leaves the comp and its audio file;
        // a comp plays part of it on its track over what is there, and the take stays.
        const auto found = std::find_if(song.takes.begin(), song.takes.end(), [&](const Region& r) { return r.id == e.take; });
        if (found == song.takes.end()) return refuse("There is no take " + juce::String(static_cast<juce::int64>(e.take)) + " in the song.");
        Timeline next = song;
        next.tempo = d.bpm;
        if (e.kind == Kind::forget) {
            std::erase_if(next.takes, [&](const Region& r) { return r.id == e.take; });
        } else {
            const auto& take = *found;
            if (!d.isValidCell(take.row, take.source) || !d.clip(take.row, take.source).isAudioClip()
                || (take.ownsClip() && d.library.clip(library::ClipId{take.clip}) == nullptr))
                return refuse("That take's audio is no longer in the project.");
            if (take.reversed || take.loopSource) return refuse("A reversed or looped take cannot be comped.");
            if (e.ticks < take.start || e.end > take.end() || e.end <= e.ticks) return refuse("Choose a range inside the take.");
            if (take.row >= 0 && take.row < d.trackCount() && d.tracks[static_cast<std::size_t>(take.row)].settings.frozen())
                return refuse("Unfreeze track " + juce::String(take.row + 1) + " before comping its takes.");
            if (!next.compTake(e.take, e.ticks, e.end) || !next.valid(d.trackCount(), d.sceneCount(), d.channelRack.patternCount))
                return refuse("That take cannot be comped there.");
        }
        Outcome o;
        o.next = std::move(next);
        return o;
    }
    // What every edit that made a new Song checks last: that the Song is still valid and leaves frozen tracks alone.
    const auto settle = [&](Timeline next, bool done) -> Outcome {
        if (!done && creates(e.kind)) return refuse("That does not fit there.");
        if (!done) return {};
        if (!next.valid(d.trackCount(), d.sceneCount(), d.channelRack.patternCount)) return refuse("That does not fit there.");
        if (next == song) return {};
        // A frozen track plays its render, so none of its clips may change (a move can land on one).
        bool frozen = false;
        for (int track = 0; track < d.trackCount(); ++track) {
            if (!d.tracks[static_cast<std::size_t>(track)].settings.frozen()) continue;
            frozen = true;
            std::vector<Region> before, after;
            for (const auto& r : song.regions) if (r.row == track) before.push_back(r);
            for (const auto& r : next.regions) if (r.row == track) after.push_back(r);
            if (before != after) return refuse("Unfreeze track " + juce::String(track + 1) + " before editing its clips.");
        }
        if (frozen && next.lengthBars != song.lengthBars) next.freezeBaseLengthBars = next.lengthBars;
        Outcome o;
        o.next = std::move(next);
        return o;
    };
    if (e.kind == Kind::place) {
        // A Session cell (empty or not) on its track, or a rack pattern on a rack lane. It overwrites what it lands on.
        const auto where = placement(d, e.row, e.source);
        if (isPatternRow(where.row)) {
            if (!d.channelRack.validPattern(where.source)) return refuse("There is no rack pattern " + juce::String(where.source + 1) + ".");
        } else {
            if (e.row < 0 || e.row >= d.trackCount()) return refuse("There is no track " + juce::String(e.row + 1) + ".");
            if (e.source < 0 || e.source >= d.sceneCount()) return refuse("There is no scene " + juce::String(e.source + 1) + ".");
        }
        if (e.ticks < 0 || e.ticks >= maxLength) return refuse("A Song clip must start inside the song.");
        if (e.length < 0 || e.length > maxLength) return refuse("A Song clip's length must be from 1 to " + juce::String(maxLength) + " ticks (0 for its own length).");
        Region r;
        r.row = where.row; r.source = where.source; r.start = e.ticks;
        r.length = e.length > 0 ? e.length : naturalLength(d, where.row, where.source, e.ticks);
        if (isPatternRow(where.row)) r.rackClip = d.channelRack.clips[static_cast<std::size_t>(where.source)];
        Timeline next = song;
        next.tempo = d.bpm;
        const bool done = next.place(r);
        return settle(std::move(next), done);
    }
    if (e.kind == Kind::paste) {
        // A pasted placement clip shares the copied one while that still holds what was copied; otherwise (it was cut,
        // or edited since) the paste brings back a clip of its own with the copied notes. What it lands on is replaced.
        if (e.pasted == nullptr || e.pasted->clips.empty()) return refuse("Nothing to paste.");
        if (e.ticks < 0 || e.ticks >= maxLength) return refuse("Paste inside the song.");
        auto clip = e.pasted->clips;
        std::optional<library::Library> made;
        std::map<std::uint64_t, std::uint64_t> restored;
        for (auto& r : clip.regions) {
            if (!r.ownsClip()) continue;
            const auto copied = e.pasted->placements.find(r.clip);
            const library::ClipId id{r.clip};
            if (d.library.clip(id) != nullptr && (copied == e.pasted->placements.end() || d.contentOf(id).pattern == copied->second.first)) continue;
            if (copied == e.pasted->placements.end() || copied->second.first == nullptr || !copied->second.first->valid())
                return refuse("A copied clip is no longer in the project.");
            auto& clipId = restored[r.clip];
            if (clipId == 0) {
                if (!made) made = d.library;
                clipId = ProjectDocument::addPlacementClipTo(*made, copied->second.first, copied->second.second).value;
            }
            r.clip = clipId;
        }
        Timeline next = song;
        next.tempo = d.bpm;
        timeline::Ids pasted;
        if (!next.paste(clip, e.ticks, e.lanes, &pasted)) return refuse("Those clips do not fit there.");
        if (!pasteClipAutomation(d, next, *e.pasted, e.ticks))
            return refuse("An automation lane has no room for the additional points.");
        auto o = settle(std::move(next), true);
        if (o.next) { o.library = std::move(made); o.made = std::move(pasted); }
        return o;
    }
    if (e.kind == Kind::swapSections) {
        // Two sections trade places (T2-04): with A before B, the Song from A's start to B's end becomes B, then what
        // lay between them, then A. Each section's clips and wholly-contained chords, and the clips/sections/chords
        // between them, move with their part, so the stretch keeps its length and nothing outside it moves. Tempo,
        // time signature, markers, automation, takes and the loop stay where they are, as for a section move.
        const auto* x = song.findSection(e.section);
        const auto* y = song.findSection(e.other);
        if (x == nullptr || y == nullptr) return refuse("There is no section " + juce::String(static_cast<juce::int64>(x == nullptr ? e.section : e.other)) + " in the song.");
        if (x->id == y->id) return refuse("Choose two different sections to swap.");
        const auto& a = x->start < y->start ? *x : *y;
        const auto& b = x->start < y->start ? *y : *x;
        const auto lengthA = a.end - a.start, lengthB = b.end - b.start, gap = b.start - a.end;
        // Where a part moves: B to A's start, the gap after B, A after the gap.
        const auto deltaOf = [&](std::int64_t start, std::int64_t end) -> std::optional<std::int64_t> {
            if (start >= a.start && end <= a.end) return lengthB + gap;
            if (start >= b.start && end <= b.end) return a.start - b.start;
            if (start >= a.end && end <= b.start) return lengthB - lengthA;
            return std::nullopt;
        };
        Ids ids;
        std::vector<std::pair<std::uint32_t, std::int64_t>> moves;
        for (const auto& r : song.regions) {
            if (r.end() <= a.start || r.start >= b.end) continue;
            const auto delta = deltaOf(r.start, r.end());
            if (!delta) return refuse("A clip crosses the edge of a section being swapped. Trim or split it first.");
            ids.push_back(r.id);
            moves.emplace_back(r.id, *delta);
        }
        if (song.expandGroups(ids).size() != ids.size()) return refuse("A clip in the swap is grouped with a clip outside it. Ungroup them first.");
        for (const auto& r : song.regions)
            if (r.group != 0 && contains(ids, r.id))
                for (const auto& o : song.regions)
                    if (o.group == r.group && deltaOf(o.start, o.end()) != deltaOf(r.start, r.end()))
                        return refuse("Grouped clips would be pulled apart by the swap. Ungroup them first.");
        for (const auto& chord : song.chords) {
            if (chord.end <= a.start || chord.start >= b.end) continue;
            if (!deltaOf(chord.start, chord.end))
                return refuse("A chord crosses the edge of a section being swapped. Trim or split it first.");
        }
        Timeline next = song;
        next.tempo = d.bpm;
        for (auto& r : next.regions)
            for (const auto& [id, delta] : moves) if (r.id == id) { r.start += delta; break; }
        for (auto& s : next.sections) {
            if (s.end <= a.start || s.start >= b.end) continue;
            const auto delta = deltaOf(s.start, s.end);
            if (!delta) return refuse("A section overlaps the swap without being one of the two sections.");
            s.start += *delta; s.end += *delta;
        }
        for (auto& chord : next.chords) {
            if (chord.end <= a.start || chord.start >= b.end) continue;
            const auto delta = deltaOf(chord.start, chord.end);
            if (!delta) return refuse("A chord crosses the edge of a section being swapped. Trim or split it first.");
            chord.start += *delta; chord.end += *delta;
        }
        std::sort(next.sections.begin(), next.sections.end(), [](const timeline::Section& p, const timeline::Section& q) { return p.start < q.start; });
        std::sort(next.chords.begin(), next.chords.end(), [](const timeline::SongChord& p, const timeline::SongChord& q) { return p.start < q.start; });
        return settle(std::move(next), true);
    }
    if (e.kind == Kind::moveSection || e.kind == Kind::copySection) {
        // A section moves with the clips and chords that lie wholly inside it, by the same number of ticks. Tempo, time
        // signature, markers, automation, takes and the loop stay where they are. Nothing outside the section is
        // touched: a clip or chord that crosses its edge, a group that reaches outside it, or a clip/chord in the way
        // where it lands refuses it. A copy (T2-04) leaves the section where it is and adds a new one with the same
        // name and colour where it lands, holding copies of those clips and chords; a copied placement clip shares its
        // notes, as Copy does.
        const bool copying = e.kind == Kind::copySection;
        const auto* s = song.findSection(e.section);
        if (s == nullptr) return refuse("There is no section " + juce::String(static_cast<juce::int64>(e.section)) + " in the song.");
        const auto delta = e.ticks - s->start, length = s->end - s->start;
        if (delta == 0 && !copying) return {};
        if (e.ticks < 0 || e.ticks > song.length() - length) return refuse("The section does not fit in the song there.");
        for (const auto& o : song.sections)
            if ((copying || o.id != s->id) && e.ticks < o.end && e.ticks + length > o.start)
                return refuse(o.id == s->id ? "A copy cannot overlap the section it copies. Put the playhead after it, or before it." : "Another section is in the way there.");
        if (copying && song.sections.size() >= timeline::maxSections) return refuse("The song already has as many sections as it can hold.");
        Ids ids;
        for (const auto& r : song.regions) {
            if (r.end() <= s->start || r.start >= s->end) continue;
            if (r.start < s->start || r.end() > s->end) return refuse("A clip crosses the section's edge. Trim or split it first.");
            ids.push_back(r.id);
        }
        if (song.expandGroups(ids).size() != ids.size()) return refuse("A clip in the section is grouped with a clip outside it. Ungroup them first.");
        for (const auto& o : song.regions) {
            if (contains(ids, o.id)) continue;
            for (const auto id : ids) {
                const auto& r = *song.find(id);
                if (r.row == o.row && r.start + delta < o.end() && r.end() + delta > o.start) return refuse("Clips outside the section are in the way there.");
            }
        }
        std::vector<timeline::SongChord> contained;
        for (const auto& chord : song.chords) {
            if (chord.end <= s->start || chord.start >= s->end) continue;
            if (chord.start < s->start || chord.end > s->end)
                return refuse("A chord crosses the section's edge. Trim or split it first.");
            contained.push_back(chord);
        }
        if (copying && song.chords.size() + contained.size() > timeline::maxChords)
            return refuse("The song already has as many chords as it can hold.");
        for (const auto& chord : song.chords) {
            if (!copying && std::any_of(contained.begin(), contained.end(), [&](const auto& c) { return c.id == chord.id; }))
                continue;
            for (const auto& moving : contained) {
                const auto start = moving.start + delta, end = moving.end + delta;
                if (start < chord.end && end > chord.start)
                    return refuse("Another chord is in the way there.");
            }
        }
        Timeline next = song;
        next.tempo = d.bpm;
        if (copying) {
            Ids made;
            if (!ids.empty()) {
                std::int64_t first = maxLength;
                for (const auto id : ids) first = std::min(first, song.find(id)->start);
                if (!next.paste(song.copy(ids), first + delta, 0, &made)) return refuse("The section's clips do not fit there.");
            }
            if (next.addSection(e.ticks, e.ticks + length, s->name, s->colour) == 0) return refuse("The section does not fit in the song there.");
            for (const auto& chord : contained) {
                if (!next.addChord(chord.start + delta, chord.end + delta, chord.root, chord.quality))
                    return refuse("The section's chords do not fit there.");
            }
            auto o = settle(std::move(next), true);
            if (o.next) o.made = std::move(made);
            return o;
        }
        if (!ids.empty() && !next.move(ids, delta)) return refuse("The section's clips do not fit there.");
        auto moved = *s;
        moved.start = e.ticks; moved.end = e.ticks + length;
        if (!next.setSection(moved)) return refuse("The section does not fit in the song there.");
        for (auto& chord : next.chords)
            if (std::any_of(contained.begin(), contained.end(), [&](const auto& c) { return c.id == chord.id; })) {
                chord.start += delta; chord.end += delta;
            }
        std::sort(next.chords.begin(), next.chords.end(), [](const timeline::SongChord& p, const timeline::SongChord& q) { return p.start < q.start; });
        return settle(std::move(next), true);
    }
    if (versionEdit(e.kind) || e.kind == Kind::compPlaylist) {
        if (e.row < 0 || e.row >= d.trackCount()) return refuse("That track does not exist.");
        const auto track = "track " + juce::String(e.row + 1);
        if (d.tracks[static_cast<std::size_t>(e.row)].settings.frozen()) return refuse("Unfreeze " + track + " before changing its playlists.");
        const auto count = static_cast<int>(song.versionsOf(e.row).size());
        if (e.kind != Kind::addVersion && (e.index < 1 || e.index > count)) return refuse("There is no playlist " + juce::String(e.index) + " on " + track + ".");
        Timeline next = song;
        next.tempo = d.bpm;
        if (e.kind == Kind::addVersion) {
            if (!next.newVersion(e.row)) return refuse("A track holds at most " + juce::String(static_cast<int>(timeline::maxVersionsPerTrack)) + " playlists.");
        } else if (e.kind == Kind::playVersion) {
            if (song.versionsOf(e.row)[static_cast<std::size_t>(e.index - 1)]->active) return {};
            if (!next.switchVersion(e.row, e.index)) return refuse("That playlist does not fit in the song.");
        } else if (e.kind == Kind::renameVersion) {
            if (juce::String::fromUTF8(e.name.c_str()).trim().isEmpty()) return refuse("A playlist name cannot be blank.");
            next.renameVersion(e.row, e.index, e.name);   // the same name again changes nothing
        } else if (e.kind == Kind::compPlaylist) {
            if (song.versionsOf(e.row)[static_cast<std::size_t>(e.index - 1)]->active)
                return refuse("Comp from an inactive playlist, not the one that is already playing.");
            if (e.ticks < 0 || e.end <= e.ticks || e.end > timeline::maxLength) return refuse("Choose a range inside the song.");
            if (!next.compPlaylist(e.row, e.index, e.ticks, e.end) || !next.valid(d.trackCount(), d.sceneCount(), d.channelRack.patternCount))
                return refuse("That playlist has no clips in that range.");
        } else if (!next.deleteVersion(e.row, e.index)) return refuse("That playlist cannot be deleted.");
        return settle(std::move(next), true);
    }
    if (e.clips.empty()) return refuse("Choose at least one Song clip.");
    if (oneClip(e.kind) && e.clips.size() != 1) return refuse("Choose one Song clip.");
    if (e.kind == Kind::crossfade && e.clips.size() != 2) return refuse("A crossfade needs a left and a right clip.");
    bool anyAudio = false;
    for (const auto id : e.clips) {
        const auto* r = song.find(id);
        if (r == nullptr) return refuse("There is no clip " + juce::String(static_cast<juce::int64>(id)) + " in the song.");
        anyAudio = anyAudio || !r->isPattern();
        if (!r->isPattern() && r->row >= 0 && r->row < d.trackCount() && d.tracks[static_cast<std::size_t>(r->row)].settings.frozen())
            return refuse("Unfreeze track " + juce::String(r->row + 1) + " before editing its clips.");
    }
    if (audioOnly(e.kind) && !anyAudio) return refuse("Select audio clips for that.");
    if (warpEdit(e.kind)) {
        // Warp markers pin a clip's source seconds to ticks of its content (Region::offset counts in them).
        const auto& r = *song.find(e.clips[0]);
        if (r.isPattern()) return refuse("Warp markers are for audio clips.");
        const auto count = static_cast<int>(r.warp.size());
        if (e.kind == Kind::setWarp) {
            if (!e.warp.empty() && (!d.isValidCell(r.row, r.source) || !d.clip(r.row, r.source).isAudioClip())) return refuse("Warp markers are for audio clips.");
            if (!validWarp(e.warp)) return refuse("Warp needs 2 to 256 markers, each later in the clip and in the source than the one before.");
            if (!e.warp.empty() && e.warpMode.value_or(r.warpMode) != WarpMode::pitchPreserving) {
                const auto& audio = d.clip(r.row, r.source).audio;
                const bool stretch = isLiveStretchMode(e.warpMode.value_or(r.warpMode));
                if (!audio || (audio->streamed() && !stretch)) return refuse("Live Re-Pitch needs decoded audio.");
            }
        } else if (r.warp.empty()) {
            return refuse("Turn on warp for that clip first.");
        } else if (e.kind == Kind::addWarp) {
            if (r.warp.size() >= maxWarpMarkers) return refuse("A clip has at most 256 warp markers.");
            if (e.ticks <= r.warp.front().tick || e.ticks >= r.warp.back().tick) return refuse("Put the warp marker between the clip's first and last markers.");
        } else {
            if (e.index < 0 || e.index >= count) return refuse("There is no warp marker " + juce::String(e.index) + " on that clip.");
            if (e.index == 0 || e.index == count - 1) return refuse("The first and last warp markers stay where they are.");
            const auto i = static_cast<std::size_t>(e.index);
            if (e.kind == Kind::moveWarp && (e.ticks <= r.warp[i - 1].tick || e.ticks >= r.warp[i + 1].tick))
                return refuse("A warp marker stays between the markers on either side of it.");
        }
    }
    if (e.kind == Kind::stretch) {
        const auto& r = *song.find(e.clips[0]);
        if (r.isPattern() || !d.isValidCell(r.row, r.source) || !d.clip(r.row, r.source).isAudioClip()) return refuse("Only audio clips can be stretched.");
        if (r.loopSource || r.reversed) return refuse("A looped or reversed clip cannot be stretched.");
    }
    switch (e.kind) {
    case Kind::pitch:
        if (!validClipPitch(e.semitones, e.cents)) return refuse("Transpose must be within 24 semitones and detune within 100 cents.");
        for (const auto id : e.clips) {
            const auto& r = *song.find(id);
            if (!r.playsCell() || !d.isValidCell(r.row, r.source) || !d.clip(r.row, r.source).isAudioClip())
                return refuse("Select only Song audio clips to change pitch.");
        }
        break;
    case Kind::gain:
        if (!std::isfinite(e.gain) || e.gain < 0.0 || e.gain > 64.0) return refuse("Clip gain must be from 0 to 64.");
        break;
    case Kind::fades: case Kind::fadeIn: case Kind::fadeOut: case Kind::crossfade:
        if (e.ticks < 0 || e.fadeOut < 0) return refuse("A fade cannot be negative.");
        break;
    case Kind::fadeShape:
        if (!validFadeCurve(e.curve) || static_cast<int>(e.edge) < 0 || static_cast<int>(e.edge) > static_cast<int>(FadeEdge::crossfade))
            return refuse("That is not a fade shape.");
        break;
    case Kind::group:
        if (e.group == 0 || std::any_of(song.regions.begin(), song.regions.end(), [&](const Region& r) { return r.group == e.group; }))
            return refuse("That group is already in the song.");
        if (song.expandGroups(e.clips).size() < 2) return refuse("Select two or more clips to group them.");
        break;
    default: break;
    }
    if (e.kind == Kind::envelope) {
        const auto& r = *song.find(e.clips[0]);
        if (r.isPattern()) return refuse("Rack patterns have no envelopes.");
        if ((e.target == timeline::ClipEnvelopeTarget::velocity || e.target == timeline::ClipEnvelopeTarget::cc)
            && d.placementContent(r).audio != nullptr)
            return refuse("Velocity and CC envelopes are for MIDI clips.");
        if (e.loop && (*e.loop < 0 || *e.loop > timeline::maxLength)) return refuse("An envelope loop is 0 (follow the clip) or a length in ticks.");
        if (e.controller && !timeline::validEnvelopeController(*e.controller))
            return refuse("A CC envelope drives a controller from 0 to 119.");
        if (!timeline::validEnvelope(e.points, e.target))
            return refuse("An envelope holds up to 64 points in time order; volume and velocity are 0 to 2, pan -1 to 1, and cc 0 to 1.");
    }
    if (e.kind == Kind::crossfade) {
        const auto* left = song.find(e.clips[0]); const auto* right = song.find(e.clips[1]);
        if (left->isPattern() || right->isPattern() || left->row != right->row || left->end() != right->start)
            return refuse("A crossfade needs two touching audio clips on the same track.");
    }
    if (e.kind == Kind::split && std::none_of(e.clips.begin(), e.clips.end(), [&](std::uint32_t id) { const auto* r = song.find(id); return e.ticks > r->start && e.ticks < r->end(); }))
        return refuse("Put the play position inside a clip to split it.");
    std::int64_t first = maxLength, last = 0;
    for (const auto id : e.clips) {
        const auto& clip = *song.find(id);
        first = std::min(first, clip.start);
        last = std::max(last, clip.end());
    }
    if (e.kind == Kind::copy && (e.ticks < -first || e.ticks > maxLength - first))
        return refuse("That does not fit there.");

    Timeline next = song;
    next.tempo = d.bpm;
    bool done = false;
    const auto& ids = e.clips;
    switch (e.kind) {
    case Kind::move: done = next.move(ids, e.ticks, e.lanes); break;
    case Kind::trimStart: done = next.trimStart(ids[0], e.ticks); break;
    case Kind::trimEnd: done = next.trimEnd(ids[0], e.ticks); break;
    case Kind::stretch:
        done = next.stretch(ids[0], e.ticks);
        // The range itself was checked above, so a refusal for a real move is the stretch limit.
        if (!done && e.ticks != song.find(ids[0])->end()) return refuse("Audio can be stretched to between 1/8 and 8 times its own length, up to the next clip.");
        break;
    case Kind::slip: done = next.slip(ids, e.ticks); break;
    case Kind::envelope: done = next.setEnvelope(ids[0], e.target, e.points, e.loop, e.controller); break;
    case Kind::remove: done = next.remove(ids); break;
    case Kind::mute: done = next.setMuted(ids, e.on); break;
    case Kind::pitch: done = next.setPitch(ids, e.semitones, e.cents); break;
    case Kind::gain: done = next.setGain(ids, e.gain); break;
    case Kind::fades: done = next.setFades(ids, e.ticks, e.fadeOut); break;
    case Kind::fadeIn: done = next.setFadeIn(ids[0], e.ticks); break;
    case Kind::fadeOut: done = next.setFadeOut(ids[0], e.ticks); break;
    case Kind::fadeShape: done = next.setFadeCurve(ids, e.edge, e.curve); break;
    case Kind::clearFades: done = next.clearFades(ids); break;
    case Kind::crossfade: done = next.crossfade(ids[0], ids[1], e.ticks); break;
    case Kind::group: done = next.groupAs(ids, e.group); break;
    case Kind::ungroup: done = next.ungroup(ids); break;
    case Kind::loopSource: done = next.setLoopSource(ids, e.on); break;
    case Kind::reverse: done = next.setReversed(ids, e.on); break;
    case Kind::split: done = next.split(ids, e.ticks); break;
    case Kind::duplicate: done = next.duplicate(ids); break;
    case Kind::copy: done = next.paste(song.copy(ids), first + e.ticks, e.lanes); break;
    case Kind::comp: case Kind::forget: break;   // handled above
    case Kind::setWarp: done = next.setWarp(ids[0], e.warp, e.warpMode); break;
    case Kind::addWarp: done = next.addWarpMarker(ids[0], e.ticks); break;
    case Kind::moveWarp: done = next.moveWarpMarker(ids[0], static_cast<std::size_t>(e.index), e.ticks); break;
    case Kind::removeWarp: done = next.removeWarpMarker(ids[0], static_cast<std::size_t>(e.index)); break;
    case Kind::place: case Kind::paste: case Kind::moveSection: case Kind::copySection: case Kind::swapSections:
    case Kind::addVersion: case Kind::playVersion: case Kind::renameVersion: case Kind::removeVersion: case Kind::compPlaylist: break;   // handled above
    }
    if (done && e.followAutomation && (e.kind == Kind::move || e.kind == Kind::copy || e.kind == Kind::duplicate
                                      || e.kind == Kind::trimStart || e.kind == Kind::trimEnd || e.kind == Kind::remove)) {
        auto delta = e.ticks;
        if (e.kind == Kind::duplicate) delta = last - first;
        if (e.kind == Kind::move) delta = next.find(ids.front())->start - song.find(ids.front())->start;
        if (!followClipAutomation(d, next, e, delta))
            return refuse("An automation lane has no room for the additional points.");
    }
    return settle(std::move(next), done);
}

// These two only ask, so the ids a new clip would take are handed back (the live edit takes them).
inline juce::String refusal(const ProjectDocument& d, const Edit& e) { timeline::id_stream::Scope asking; return outcome(d, e).why; }
// True when the edit would leave the document as it is. Only meaningful for an edit that is not refused.
inline bool changesNothing(const ProjectDocument& d, const Edit& e) { timeline::id_stream::Scope asking; return !outcome(d, e).next.has_value(); }

// The ids a paste gives the clips it pastes, which the live edit gives them too (what it lands on may be cut in two,
// and the cut-off part takes a new id as well), or none when it is refused.
inline timeline::Ids pastedClips(const ProjectDocument& d, const Edit& e) { timeline::id_stream::Scope asking; return outcome(d, e).made; }

inline juce::String apply(ProjectDocument& d, const Edit& e) {
    auto o = outcome(d, e);
    if (o.why.isNotEmpty()) return o.why;
    if (!o.next) return {};
    if (o.library) d.library = std::move(*o.library);
    d.timeline = std::move(*o.next);
    d.prune();   // a placement clip no region plays any more is gone (Undo keeps it)
    if (e.kind == Kind::paste && e.pasted->part) session_player::keep(d, *e.pasted->part, o.made);
    return {};
}
} // namespace alien::song_clip
