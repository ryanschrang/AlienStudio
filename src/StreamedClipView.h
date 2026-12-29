#pragma once
#include "Arrangement.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

// WARP-04: a Song clip that plays from disk, reversed and/or with its source looped. The stream service reads
// forwards only, so the playback snapshot gives such a region a stand-in clip whose "file" is the same audio in the
// order the region plays it. The engine then streams it like any other clip: prefetch, crossfades and exports included.
namespace alien {

// Which source frame a region plays `forward` frames after the start of its source (its audio offset included).
// The same rule for clips in memory and on disk:
//   forward, looped    the clip to its end, then round and round from `loopStart` to the end;
//   reversed           from the last frame to the first;
//   reversed, looped   round and round from the last frame down to `loopStart`.
// Outside 0..frames-1 there is nothing to play.
template <class Number, class Remainder>
Number playedSourceFrame(Number forward, Number frames, Number loopStart, bool reversed, bool looped, Remainder remainder) noexcept {
    if (looped && frames > loopStart) {
        if (reversed) forward = remainder(forward, frames - loopStart);
        else if (forward >= frames) forward = loopStart + remainder(forward - loopStart, frames - loopStart);
    }
    return reversed ? frames - 1 - forward : forward;
}

class StreamedClipView final : public DiskAudioFile {
public:
    // How long a looped view says it is: longer than any song (over 60 days at 192 kHz).
    static constexpr std::int64_t loopedFrames = std::int64_t{1} << 40;

    StreamedClipView(std::shared_ptr<const DiskAudioFile> file, bool reverse, bool loop, std::int64_t loopFrom)
        : DiskAudioFile(file->sampleRate, file->channels, loop ? std::max(loopedFrames, file->frames) : file->frames),
          source(std::move(file)), reversed(reverse), looped(loop),
          loopStart(loop ? std::clamp<std::int64_t>(loopFrom, 0, source->frames - 1) : 0) {}

    std::unique_ptr<DiskAudioReader> open() const override {
        auto reader = source->open();
        if (!reader) return {};
        return std::make_unique<Reader>(*this, std::move(reader));
    }
    std::int64_t sourceFrame(std::int64_t frame) const noexcept {
        return playedSourceFrame(frame, source->frames, loopStart, reversed, looped,
                                 [](std::int64_t a, std::int64_t b) { return a % b; });
    }

    const std::shared_ptr<const DiskAudioFile> source;
    const bool reversed, looped;
    const std::int64_t loopStart;

private:
    // The stream worker's (or a render's) own reader; the service keeps the view alive for as long as it plays.
    struct Reader final : DiskAudioReader {
        Reader(const StreamedClipView& owner, std::unique_ptr<DiskAudioReader> file) : view(owner), input(std::move(file)) {}
        bool read(std::int64_t start, float* left, float* right, int count) override {
            if (start < 0 || start > view.frames - count) return false;
            for (int done = 0; done < count;) {
                const auto first = view.sourceFrame(start + done);
                // As far as the source goes on in one direction.
                const auto room = view.reversed ? first - (view.looped ? view.loopStart : 0) + 1 : view.source->frames - first;
                const int span = static_cast<int>(std::min<std::int64_t>(room, count - done));
                if (span <= 0) return false;
                float* const l = left + done;
                float* const r = right != nullptr ? right + done : nullptr;
                if (!input->read(view.reversed ? first - span + 1 : first, l, r, span)) return false;
                if (view.reversed) {
                    std::reverse(l, l + span);
                    if (r != nullptr) std::reverse(r, r + span);
                }
                done += span;
            }
            return true;
        }
        const StreamedClipView& view;
        std::unique_ptr<DiskAudioReader> input;
    };
};

// Message thread. The stand-ins of the last published song. A region keeps the same one from publish to publish, so an
// edit elsewhere does not restart it: the engine knows a playing clip by its address.
class StreamedClipViews {
public:
    // Gives every region that plays a disk clip reversed or looped its stand-in, in the snapshot only: the project keeps
    // its flags. Call after prepareArrangementWarps, whose caches already have both applied. A region read live (Live
    // Stretch) turns round and loops by itself. Answers the newly made files, for the engine to keep before it publishes.
    std::vector<std::shared_ptr<const DiskAudioFile>> apply(ArrangementPlayback& song) {
        std::vector<std::shared_ptr<const DiskAudioFile>> made;
        std::vector<std::shared_ptr<const SessionAudioClip>> used;
        for (auto& region : song.timeline.regions) {
            if ((!region.reversed && !region.loopSource) || region.liveWarp() || region.needsWarpCache() || region.isPattern() || region.row < 0) continue;
            const auto* clip = song.clipFor(region, static_cast<std::size_t>(region.row)).audio;
            if (clip == nullptr || !clip->streamed() || !clip->valid()) continue;
            const auto last = static_cast<double>(clip->frames - 1);
            const auto loopStart = region.loopSource
                ? static_cast<std::int64_t>(std::llround(std::clamp(region.audioOffset * clip->sampleRate, 0.0, last))) : std::int64_t{0};
            const auto matches = [&](const std::shared_ptr<const SessionAudioClip>& held) {
                const auto& view = static_cast<const StreamedClipView&>(*held->streamSource);
                return view.source == clip->streamSource && view.reversed == region.reversed
                    && view.looped == region.loopSource && view.loopStart == loopStart;
            };
            auto found = std::find_if(used.begin(), used.end(), matches);
            std::shared_ptr<const SessionAudioClip> standIn;
            if (found != used.end()) standIn = *found;
            else {
                found = std::find_if(clips.begin(), clips.end(), matches);
                if (found != clips.end()) standIn = *found;
                else {
                    auto view = std::make_shared<const StreamedClipView>(clip->streamSource, region.reversed, region.loopSource, loopStart);
                    auto fresh = std::make_shared<SessionAudioClip>();
                    fresh->sampleRate = view->sampleRate; fresh->channels = view->channels;
                    fresh->frames = static_cast<std::size_t>(view->frames);
                    fresh->streamSource = view;
                    made.push_back(view);
                    standIn = std::move(fresh);
                }
                used.push_back(standIn);
            }
            const auto at = std::lower_bound(song.warped.begin(), song.warped.end(), region.id,
                                             [](const auto& entry, std::uint32_t id) { return entry.id < id; });
            song.warped.insert(at, ArrangementPlayback::WarpedRegion{region.id, std::move(standIn)});
            region.reversed = region.loopSource = false;
        }
        clips = std::move(used);
        return made;
    }

private:
    std::vector<std::shared_ptr<const SessionAudioClip>> clips;
};

} // namespace alien
