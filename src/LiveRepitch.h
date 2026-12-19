#pragma once
#include "SessionAudioClip.h"
#include "Timeline.h"

namespace alien {

// A logical source position shared by live warp modes. Reverse and loop are
// evaluated in source frames so a re-anchoring grain uses the same content.
inline double liveWarpLoopStart(const SessionAudioClip& clip, const timeline::Region& region) noexcept {
    if (!region.loopSource || region.warp.empty() || clip.frames == 0) return 0.0;
    const auto origin = std::min(region.offset, region.warp.front().tick);
    return std::clamp(timeline::warpSeconds(region.warp, static_cast<double>(origin)) * clip.sampleRate,
                      0.0, static_cast<double>(clip.frames - 1));
}

inline std::array<float, 2> liveWarpSourceSample(const SessionAudioClip& clip,
    const timeline::Region& region, double frame, double loopStart) noexcept {
    const double frames = static_cast<double>(clip.frames);
    if (!std::isfinite(frame) || frame < 0.0 || clip.frames == 0) return {};
    if (region.loopSource && frame >= frames)
        frame = loopStart + std::fmod(frame - loopStart, frames - loopStart);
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

inline double liveWarpSourceFrame(const SessionAudioClip& clip,
    const timeline::Region& region, double tick) noexcept {
    return timeline::warpSeconds(region.warp, region.offset + tick - region.start) * clip.sampleRate;
}

// Render directly from the Song position with variable pitch.
inline std::array<float, 2> liveRepitchSample(const SessionAudioClip& clip,
    const timeline::Region& region, double tick) noexcept {
    if (clip.streamed() || clip.keyZones || clip.frames == 0 || !region.liveWarp()) return {};
    return liveWarpSourceSample(clip, region, liveWarpSourceFrame(clip, region, tick),
                                liveWarpLoopStart(clip, region));
}

// Live, stereo-linked waveform-similarity overlap-add. Two overlapping
// grains read at the original pitch. At each hop a bounded correlation search
// selects the new grain around the requested musical source position.
// No buffers or worker cache are needed; a lane or tail owns its cursors.
struct LivePitchPreservingWarp {
    std::array<float, 2> next(const SessionAudioClip& clip, const timeline::Region& region,
                              double tick, double outputRate) noexcept {
        if (clip.streamed() || clip.keyZones || clip.frames == 0 || !region.liveWarp() || !std::isfinite(outputRate) || outputRate <= 0.0) return {};
        const double step = clip.sampleRate / outputRate;
        if (hop == 0) {
            hop = static_cast<int>(std::clamp(outputRate * .02, 64.0, 4096.0));
            anchor = liveWarpSourceFrame(clip, region, tick);
            previous = anchor - hop * step;
            loopStart = liveWarpLoopStart(clip, region);
        } else if (phase == hop) {
            previous = anchor;
            const double expected = liveWarpSourceFrame(clip, region, tick);
            loopStart = liveWarpLoopStart(clip, region);
            anchor = alignedStart(clip, region, expected, step);
            phase = 0;
        }

        const auto a = liveWarpSourceSample(clip, region, previous + (hop + phase) * step, loopStart);
        const auto b = liveWarpSourceSample(clip, region, anchor + phase * step, loopStart);
        const float mix = static_cast<float>(phase++) / static_cast<float>(hop);
        return {std::lerp(a[0], b[0], mix), std::lerp(a[1], b[1], mix)};
    }

private:
    double alignedStart(const SessionAudioClip& clip, const timeline::Region& region,
                        double expected, double step) const noexcept {
        const double continuation = previous + hop * step;
        if (!std::isfinite(expected) || std::abs(expected - continuation) < .25) return expected;
        // At most 31 coarse/refined candidates, each sampled at 24 points. Both channels
        // participate in the same match, including anti-phase stereo.
        constexpr int halfSearch = 12, comparisons = 24;
        const double spacing = std::max(1.0, clip.sampleRate * .006 / halfSearch);
        std::array<std::array<float, 2>, comparisons> reference{};
        for (int i = 0; i < comparisons; ++i)
            reference[static_cast<std::size_t>(i)] = liveWarpSourceSample(clip, region,
                continuation + (i * hop / comparisons) * step, loopStart);

        double best = expected, bestScore = -2.0;
        const auto evaluate = [&](double start) {
            double dot = 0, aa = 0, bb = 0;
            for (int i = 0; i < comparisons; ++i) {
                const auto& a = reference[static_cast<std::size_t>(i)];
                const auto b = liveWarpSourceSample(clip, region, start + (i * hop / comparisons) * step, loopStart);
                for (int c = 0; c < clip.channels; ++c) {
                    const double x = a[static_cast<std::size_t>(c)], y = b[static_cast<std::size_t>(c)];
                    dot += x * y; aa += x * x; bb += y * y;
                }
            }
            const double score = dot / std::sqrt(aa * bb + 1e-20) - .0001 * std::abs(start - expected) / spacing;
            if (score > bestScore) { bestScore = score; best = start; }
        };
        for (int candidate = -halfSearch; candidate <= halfSearch; ++candidate)
            evaluate(expected + candidate * spacing);
        const double coarse = best;
        for (int i = -3; i <= 3; ++i)
            if (i != 0) evaluate(coarse + i * spacing / 4.0);
        return best;
    }

    int hop{}, phase{};
    double previous{}, anchor{}, loopStart{};
};

inline std::array<float, 2> liveWarpSample(const SessionAudioClip& clip, const timeline::Region& region,
    double tick, double outputRate, LivePitchPreservingWarp& stretch) noexcept {
    if (region.warpMode == timeline::WarpMode::livePitchPreserving)
        return stretch.next(clip, region, tick, outputRate);
    stretch = {};
    return liveRepitchSample(clip, region, tick);
}

} // namespace alien
