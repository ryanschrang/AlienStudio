#pragma once
// WARP-04: two live warp modes that keep the pitch without a stretcher, by cutting the source into short pieces that each
// play at their own speed, starting where the warp map says. Both are a function of the Song position alone, so there is
// nothing to prepare, allocate or reset, a loop or a locate is exact at once, and any number of them can play on a track.
// At the clip's own tempo the pieces join up and the source comes out unchanged.
//
// slices: one piece to a sixteenth note. It plays once, so its attack is exactly the source's; where the Song gives it
// more time than it has audio, its second half plays back and forth until the next one. For drums and percussion.
// cycles: grains of about 40 ms, a whole number to a sixteenth, each fading out under the next. The grainy, ringing
// stretch of a hardware sampler, more audible the further the tempo is from the clip's own.
#include "LiveRepitch.h"
#include <cmath>

namespace alien {

inline constexpr std::int64_t liveSliceTicks = timeline::ticksPerBeat / 4;
inline constexpr double liveSliceFadeSeconds = 0.002;   // slices: how long the last piece fades under the next
inline constexpr double liveCycleSeconds = 0.04;

// What a slices or cycles region plays at `tick`. `read(frame)` gives the audio at a fractional frame of the file that
// lies inside it (memoryFrame or streamedFrame in LiveRepitch.h).
template <class Read>
std::array<float, 2> liveSliceSample(const SessionAudioClip& clip, const timeline::Region& region,
                                     const timeline::TempoMap& tempo, double tick, Read&& read) noexcept {
    if (clip.frames == 0 || !region.liveSlice()) return {};
    const double content = static_cast<double>(region.offset) + tick - static_cast<double>(region.start);
    if (!std::isfinite(content)) return {};
    const double rate = clip.sampleRate, slot = static_cast<double>(liveSliceTicks);
    const double speed = std::exp2((region.transpose + region.detune / 100.0) / 12.0);   // a transpose resamples each piece
    const double first = std::floor(content / slot) * slot;   // the content tick this sixteenth starts on
    const double songFirst = tick - (content - first);
    const double part = (content - first) / slot;
    const double seconds = tempo.secondsBetween(songFirst, songFirst + slot);
    const double earlier = tempo.secondsBetween(songFirst - slot, songFirst);
    if (!(seconds > 0.0) || !(earlier > 0.0)) return {};
    const auto sourceAt = [&](double at) noexcept { return timeline::warpSeconds(region.warp, at) * rate; };
    const auto heard = [&](double frame) noexcept -> std::array<float, 2> {
        frame = liveWrapFrame(clip, region, frame);
        const double frames = static_cast<double>(clip.frames);
        if (!(frame >= 0.0) || frame >= frames) return {};
        if (region.reversed) frame = frames - 1.0 - frame;
        return frame >= 0.0 ? read(frame) : std::array<float, 2>{};
    };
    const auto mix = [](std::array<float, 2> from, std::array<float, 2> to, double amount) noexcept {
        const float a = static_cast<float>(std::clamp(amount, 0.0, 1.0));
        return std::array<float, 2>{std::lerp(from[0], to[0], a), std::lerp(from[1], to[1], a)};
    };

    if (region.warpMode == timeline::WarpMode::slices) {
        // The frame `elapsed` source frames into the slice that starts at content tick `at` and lasts `lasts` seconds.
        const auto sliceFrame = [&](double at, double lasts, double elapsed) noexcept {
            const double start = sourceAt(at), length = sourceAt(at + slot) - start, half = 0.5 * length;
            const bool fits = lasts * rate * speed <= length + liveSliceFadeSeconds * rate * speed;
            if (fits || elapsed <= length || !(half >= 1.0)) return start + elapsed;
            const double back = std::fmod(elapsed - length, 2.0 * half);
            return start + (back < half ? length - back : length - half + (back - half));
        };
        const double since = part * seconds;
        const auto now = heard(sliceFrame(first, seconds, since * rate * speed));
        if (since >= liveSliceFadeSeconds || first <= static_cast<double>(region.offset)) return now;
        return mix(heard(sliceFrame(first - slot, earlier, (earlier + since) * rate * speed)), now, since / liveSliceFadeSeconds);
    }

    const auto grains = [](double lasts) noexcept { return std::max(1.0, std::floor(lasts / liveCycleSeconds + 0.5)); };
    const double count = grains(seconds), index = std::min(std::floor(part * count), count - 1.0);
    const double along = part * count - index, start = first + index * slot / count, length = seconds / count;
    const auto now = heard(sourceAt(start) + along * length * rate * speed);
    double before = start - slot / count, beforeLength = length;
    if (index < 1.0) {   // the last grain of the sixteenth before
        const double previous = grains(earlier);
        before = first - slot / previous; beforeLength = earlier / previous;
    }
    if (before < static_cast<double>(region.offset)) return now;
    return mix(heard(sourceAt(before) + (beforeLength + along * length) * rate * speed), now, along);
}

} // namespace alien
