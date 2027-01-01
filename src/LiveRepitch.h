#pragma once
#include "SessionAudioClip.h"
#include "Timeline.h"
#include <limits>

namespace alien {

// `frame` folded back into the looping part of the source once it has run past the end.
inline double liveWrapFrame(const SessionAudioClip& clip, const timeline::Region& region, double frame) noexcept {
    const double frames = static_cast<double>(clip.frames);
    if (!region.loopSource || !(frame >= frames)) return frame;
    const auto origin = std::min(region.offset, region.warp.front().tick);
    const double start = std::clamp(timeline::warpSeconds(region.warp, static_cast<double>(origin)) * clip.sampleRate,
                                    0.0, frames - 1.0);
    return start + std::fmod(frame - start, frames - start);
}

// The source frame a warped region plays at a Song position (a fractional frame, before any reversal), or NaN when
// there is none. It runs past the end of the source when the region does not loop. Live Re-Pitch reads it directly and
// Live Stretch (LiveStretch.h) feeds it to the stretcher as its map, so tempo and marker edits change the source
// cursor without rebuilding a clip or accumulating cursor error.
inline double liveSourceFrame(const SessionAudioClip& clip, const timeline::Region& region, double tick) noexcept {
    if (clip.frames == 0 || !region.liveWarp()) return std::numeric_limits<double>::quiet_NaN();   // streamed clips included: Live Stretch reads them through a window (PARITY-16)
    const double frames = static_cast<double>(clip.frames);
    double frame = timeline::warpSeconds(region.warp, region.offset + tick - region.start) * clip.sampleRate;
    if (!std::isfinite(frame)) return std::numeric_limits<double>::quiet_NaN();
    return liveWrapFrame(clip, region, frame);
}

// The fractional frame of the file Live Re-Pitch plays at a Song position, or a negative number when there is none.
inline double liveRepitchFrame(const SessionAudioClip& clip, const timeline::Region& region, double tick) noexcept {
    const double frames = static_cast<double>(clip.frames);
    double frame = liveSourceFrame(clip, region, tick);
    if (!std::isfinite(frame) || frame < 0.0) return -1.0;
    if (region.reversed) frame = frames - 1.0 - frame;
    return frame < frames ? frame : -1.0;
}

// Where the disk window of a live-warped region has to be for the region to play from `tick`.
inline std::int64_t liveWindowFrame(const SessionAudioClip& clip, const timeline::Region& region, double tick) noexcept {
    const double frames = static_cast<double>(clip.frames);
    double frame = liveSourceFrame(clip, region, tick);
    if (!std::isfinite(frame)) frame = 0.0;
    if (region.reversed) frame = frames - 1.0 - frame;
    return static_cast<std::int64_t>(std::clamp(frame, 0.0, frames));
}

// The clip's audio at a fractional frame of the file, which must lie inside it.
inline std::array<float, 2> memoryFrame(const SessionAudioClip& clip, double frame) noexcept {
    const auto first = static_cast<std::size_t>(frame);
    const auto second = std::min(first + 1, clip.frames - 1);
    const float fraction = static_cast<float>(frame - first);
    const float left = std::lerp(clip.sampleAt(0, first), clip.sampleAt(0, second), fraction);
    const float right = clip.channels == 2
        ? std::lerp(clip.sampleAt(1, first), clip.sampleAt(1, second), fraction) : left;
    return {left, right};
}

// The same for a clip that streams from disk, read through the window the engine keeps loaded for the region
// (StreamWindow.h). A frame the window does not hold yet is silent.
template <typename Window>
inline std::array<float, 2> streamedFrame(Window& window, const SessionAudioClip& clip, double frame, bool reversed) noexcept {
    const auto first = static_cast<std::int64_t>(frame);
    const int count = first + 1 < static_cast<std::int64_t>(clip.frames) ? 2 : 1;
    std::array<float, 2> left{}, right{};
    window.read(first, count, left.data(), right.data(), reversed);
    if (count == 1) { left[1] = left[0]; right[1] = right[0]; }
    const float fraction = static_cast<float>(frame - static_cast<double>(first));
    return {std::lerp(left[0], left[1], fraction), std::lerp(right[0], right[1], fraction)};
}

// Render from the Song's musical position, so tempo and marker edits change
// the source cursor without rebuilding a clip or accumulating cursor error.
inline std::array<float, 2> liveRepitchSample(const SessionAudioClip& clip,
                                              const timeline::Region& region, double tick) noexcept {
    if (clip.streamed() || clip.frames == 0 || !region.liveWarp()) return {};
    const double frame = liveRepitchFrame(clip, region, tick);
    return frame < 0.0 ? std::array<float, 2>{} : memoryFrame(clip, frame);
}

template <typename Window>
inline std::array<float, 2> streamedRepitchSample(Window& window, const SessionAudioClip& clip,
                                                  const timeline::Region& region, double tick) noexcept {
    if (clip.frames == 0 || !region.liveWarp()) return {};
    const double frame = liveRepitchFrame(clip, region, tick);
    return frame < 0.0 ? std::array<float, 2>{} : streamedFrame(window, clip, frame, region.reversed);
}

} // namespace alien
