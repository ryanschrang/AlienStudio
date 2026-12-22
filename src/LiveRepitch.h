#pragma once
#include "SessionAudioClip.h"
#include "Timeline.h"
#include <limits>

namespace alien {

// The source frame a warped region plays at a Song position (a fractional frame, before any reversal), or NaN when
// there is none. It runs past the end of the source when the region does not loop. Live Re-Pitch reads it directly and
// Live Stretch (LiveStretch.h) feeds it to the stretcher as its map, so tempo and marker edits change the source
// cursor without rebuilding a clip or accumulating cursor error.
inline double liveSourceFrame(const SessionAudioClip& clip, const timeline::Region& region, double tick) noexcept {
    if (clip.frames == 0 || !region.liveWarp()) return std::numeric_limits<double>::quiet_NaN();   // streamed clips included: Live Stretch reads them through a window (PARITY-16)
    const double frames = static_cast<double>(clip.frames);
    double frame = timeline::warpSeconds(region.warp, region.offset + tick - region.start) * clip.sampleRate;
    if (!std::isfinite(frame)) return std::numeric_limits<double>::quiet_NaN();
    if (region.loopSource && frame >= frames) {
        const auto origin = std::min(region.offset, region.warp.front().tick);
        const double start = std::clamp(timeline::warpSeconds(region.warp, static_cast<double>(origin)) * clip.sampleRate,
                                        0.0, frames - 1.0);
        frame = start + std::fmod(frame - start, frames - start);
    }
    return frame;
}

// Render from the Song's musical position, so tempo and marker edits change
// the source cursor without rebuilding a clip or accumulating cursor error.
inline std::array<float, 2> liveRepitchSample(const SessionAudioClip& clip,
                                              const timeline::Region& region, double tick) noexcept {
    if (clip.streamed() || clip.frames == 0 || !region.liveWarp()) return {};
    const double frames = static_cast<double>(clip.frames);
    double frame = liveSourceFrame(clip, region, tick);
    if (!std::isfinite(frame) || frame < 0.0) return {};
    if (region.reversed) frame = frames - 1.0 - frame;
    if (frame < 0.0 || frame >= frames) return {};
    const auto first = static_cast<std::size_t>(frame);
    const auto second = std::min(first + 1, clip.frames - 1);
    const float fraction = static_cast<float>(frame - first);
    const float left = std::lerp(clip.sampleAt(0, first), clip.sampleAt(0, second), fraction);
    const float right = clip.channels == 2
        ? std::lerp(clip.sampleAt(1, first), clip.sampleAt(1, second), fraction) : left;
    return {left, right};
}

} // namespace alien
