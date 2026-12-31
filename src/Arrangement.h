#pragma once
#include "ChordFollow.h"
#include "StreamWindow.h"
#include "RetiringMailbox.h"
#include "SessionAudioClip.h"
#include "SessionCapacity.h"
#include "Timeline.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace alien {
// One Session clip as the song plays it: its notes (shared with the document, never
// copied) and its decoded audio, or nothing.
struct ArrangementClip {
    SharedPianoRoll pattern;
    const SessionAudioClip* audio{};
};

// Silence, for a region whose placement clip is missing (never in a validated snapshot).
inline const ArrangementClip silentArrangementClip{};

// A placement clip as the song plays it (Region::clip): MIDI only.
struct ArrangementPlacement {
    std::uint64_t clip{};
    ArrangementClip content;
};

// What the audio thread plays in the Arrangement view: the timeline (where
// everything sits) plus every Session clip and placement clip it can refer to.
// Clips point at shared, immutable notes, so a snapshot is a few KiB however
// many notes the song holds.
struct ArrangementPlayback {
    alien::timeline::Timeline timeline;
    std::array<std::array<ArrangementClip, maxSessionTracks>, maxSessionScenes> clips{};
    std::vector<ArrangementPlacement> placements;   // ascending by clip id
    // The Song's macro lanes with the parameters each macro moves (RACK-01 part 2): timeline.macroLanes name racks,
    // which the audio thread cannot look up, so the message thread resolves them when it publishes.
    std::vector<automation::MacroPlayback> macros;
    // The Channel Rack's volume, pan and mute lanes (PARITY-33), each with the row its channel is on.
    std::vector<automation::ChannelPlayback> channelLanes;
    // The macros whose LFO is on (PARITY-34 part 1), with the parameters each moves; played in every view.
    std::vector<automation::MacroLfoPlayback> lfos;
    // REQ-41: for each track that follows the chord track, the chords its part was written against.
    std::array<chord_follow::Written, maxSessionTracks> follow{};
    struct WarpedRegion {
        std::uint32_t id{};
        std::shared_ptr<const SessionAudioClip> owner;
        ArrangementClip content;
        WarpedRegion(std::uint32_t region, std::shared_ptr<const SessionAudioClip> clip) : id(region), owner(std::move(clip)), content{{},owner.get()} {}
    };
    std::vector<WarpedRegion> warped; // playback-only cache ownership
    // PARITY-16: the disk window each live-warped region (Live Stretch or Live Re-Pitch) of a streamed clip reads, ascending by region id. The message thread
    // fills it as the snapshot is published (the snapshot is otherwise immutable); the audio thread only looks one up.
    mutable std::vector<std::pair<std::uint32_t, std::shared_ptr<StreamWindow>>> streamWindows;
    StreamWindow* windowFor(std::uint32_t region) const noexcept {
        const auto found = std::lower_bound(streamWindows.begin(), streamWindows.end(), region,
                                            [](const auto& entry, std::uint32_t id) { return entry.first < id; });
        return found != streamWindows.end() && found->first == region ? found->second.get() : nullptr;
    }
    // What a track's region plays. Audio thread safe: a binary search, no allocation.
    const ArrangementClip& clipFor(const alien::timeline::Region& region, std::size_t track) const noexcept {
        const auto warp = std::lower_bound(warped.begin(), warped.end(), region.id, [](const WarpedRegion& w, std::uint32_t id) { return w.id < id; });
        if (warp != warped.end() && warp->id == region.id) return warp->content;
        if (region.clip == 0) return clips[static_cast<std::size_t>(region.source)][track];
        const auto found = std::lower_bound(placements.begin(), placements.end(), region.clip,
                                            [](const ArrangementPlacement& p, std::uint64_t id) { return p.clip < id; });
        return found != placements.end() && found->clip == region.clip ? found->content : silentArrangementClip;
    }
};

// Hands complete, immutable song snapshots from the message thread to the audio
// thread (a RetiringMailbox): only a pointer ever crosses threads, and an old
// snapshot (and with it any clip notes nothing else holds) is released on the
// message thread once the audio thread has begun a block after leaving it.
class ArrangementMailbox {
public:
    ArrangementMailbox() : box(std::make_shared<const Snapshot>(std::make_shared<const ArrangementPlayback>())) {}

    struct RegionsAtTick {
        const timeline::Region* current{};
        const timeline::Region* upcoming{};
    };
    static bool validSnapshot(const ArrangementPlayback& value) {
        if (!value.timeline.valid()) return false;
        for (const auto& r : value.timeline.regions) if (r.needsWarpCache()) return false; // pitch-preserving warps and transposed clips need their worker caches
        for (std::size_t i=0;i<value.warped.size();++i) {
            const auto& w=value.warped[i];
            if (!w.owner || w.content.audio!=w.owner.get() || !w.owner->valid() || w.id==0
                || (i && value.warped[i-1].id>=w.id)) return false;
        }
        for (const auto& scene : value.clips) for (const auto& clip : scene)
            if (!clip.pattern->valid()) return false;
        for (std::size_t i = 0; i < value.placements.size(); ++i) {
            const auto& p = value.placements[i];
            if (p.clip == 0 || p.content.audio != nullptr || !p.content.pattern->valid()
                || (i > 0 && value.placements[i - 1].clip >= p.clip)) return false;
        }
        for (const auto& r : value.timeline.regions)
            if (r.clip != 0 && &value.clipFor(r, 0) == &silentArrangementClip) return false;   // every placement clip is there
        return true;
    }
    // Message thread. Copies the value into a fresh snapshot.
    bool publish(const ArrangementPlayback& value) {
        if (!validSnapshot(value)) return false;
        return publishValidated(std::make_shared<const ArrangementPlayback>(value));
    }
    // Message thread. Takes ownership without copying the snapshot.
    bool publish(std::shared_ptr<const ArrangementPlayback> value) {
        if (value == nullptr || !validSnapshot(*value)) return false;
        return publishValidated(std::move(value));
    }
    // Audio thread. Returns the newest snapshot if one arrived since the last
    // call, otherwise nullptr. The pointer stays valid until a later consume()
    // returns non-null and one more has begun. Wait-free, no allocation, no copy.
    const ArrangementPlayback* consume() noexcept {
        const auto* snapshot = box.consume();
        return snapshot != nullptr ? snapshot->song.get() : nullptr;
    }
    // Audio thread (or any thread while no consume() runs concurrently): the
    // snapshot most recently returned by consume(), or the initial empty one.
    const ArrangementPlayback* current() const noexcept { return box.current()->song.get(); }

    // Uses the same retired snapshot as current(). Regions on a row cannot overlap.
    RegionsAtTick regionsAt(int row, double tick) const noexcept {
        const auto& ordered = box.current()->orderedRegions;
        const auto next = std::upper_bound(ordered.begin(), ordered.end(), std::pair{row, tick},
            [](const auto& position, const auto* region) {
                return position.first != region->row ? position.first < region->row
                                                     : position.second < static_cast<double>(region->start);
            });
        RegionsAtTick result;
        if (next != ordered.end() && (*next)->row == row) result.upcoming = *next;
        if (next != ordered.begin()) {
            const auto* previous = *(next - 1);
            if (previous->row == row && tick < static_cast<double>(previous->end())) result.current = previous;
        }
        return result;
    }
    // Message thread: releases snapshots the audio thread has finished with (T1-04 D6).
    // Returns how many old snapshots are still held.
    std::size_t collect() { return box.collect(); }
    // Message thread: runs on every snapshot about to be published, before the audio thread can see it (WARP-04: the engine
    // makes the stretchers its Live Stretch regions need, which are too large to make in the callback).
    std::function<void(const ArrangementPlayback&)> beforePublish;
    // Number of snapshots accepted so far (diagnostics and tests).
    unsigned publishedCount() const noexcept { return published.load(std::memory_order_relaxed); }
private:
    struct Snapshot {
        explicit Snapshot(std::shared_ptr<const ArrangementPlayback> value) : song(std::move(value)) {
            orderedRegions.reserve(song->timeline.regions.size());
            for (const auto& region : song->timeline.regions) orderedRegions.push_back(&region);
            std::sort(orderedRegions.begin(), orderedRegions.end(), [](const auto* left, const auto* right) {
                return left->row != right->row ? left->row < right->row : left->start < right->start;
            });
        }

        std::shared_ptr<const ArrangementPlayback> song;
        std::vector<const timeline::Region*> orderedRegions;
    };

    bool publishValidated(std::shared_ptr<const ArrangementPlayback> value) {
        if (beforePublish) beforePublish(*value);
        if (!box.publish(std::make_shared<const Snapshot>(std::move(value)))) return false;
        published.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    RetiringMailbox<Snapshot> box;
    std::atomic<unsigned> published{0};
};
} // namespace alien
