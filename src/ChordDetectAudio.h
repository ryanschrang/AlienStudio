#pragma once
// Chord detection from audio (CONV-03, part 2): the same chord naming as from MIDI (ChordDetect.h), fed with what an
// audio region plays instead of a MIDI clip's notes. Every sixteenth of the region, the audio heard there (about a
// third of a second, mixed to mono at about 12 kHz, Hann-windowed) is measured at each semitone from E2 to B6; the
// pitches that stand out (a local peak at least a sixth of the loudest) become short notes for that sixteenth, louder
// ones heavier. Overtones add some false tones, which the chord scoring tolerates (chord tones count for a chord,
// others against it). Audio that streams from disk is read a few seconds at a time. Message thread only; it allocates.
#include "ChordDetect.h"
#include "ClipMono.h"
#include "SessionAudioClip.h"
#include "Timeline.h"
#include <cmath>
#include <optional>
#include <vector>

namespace alien::chord_detect {

inline constexpr int audioLowest = 40, audioHighest = 95;   // E2 to B6
inline constexpr double audioWindowSeconds = 0.34, audioQuietRms = 0.003;
inline constexpr double audioMaxStreamedSeconds = 600.0;   // the most of a streamed clip one region reads: the user waits for it

// The notes an unwarped, forward audio region plays, in song ticks, or nothing when it cannot be read (a file
// that fails, a reversed or warped region, a streamed one that is too long, nothing heard).
inline std::optional<std::vector<TimedNote>> audioRegionNotes(const timeline::Region& region, const SessionAudioClip& clip,
                                                               const timeline::Timeline& song) {
    if (clip.frames < 1024 || !(clip.sampleRate > 0.0) || region.reversed || !region.warp.empty()) return std::nullopt;
    const int factor = std::max(1, static_cast<int>(std::lround(clip.sampleRate / 12000.0)));
    const double rate = clip.sampleRate / factor;
    const auto total = static_cast<std::int64_t>(clip.frames / static_cast<std::size_t>(factor));
    const auto length = std::min(static_cast<std::size_t>(total), static_cast<std::size_t>(audioWindowSeconds * rate));
    if (length < 256) return std::nullopt;
    // The part of the clip held at the lower rate: `mono` starts at `base`, and moves on when a sixteenth needs more.
    ClipMono source(clip);
    if (!source.ok()) return std::nullopt;
    const auto held = std::max(static_cast<std::int64_t>(length), static_cast<std::int64_t>(8.0 * rate));
    std::int64_t base = 0;
    std::vector<float> mono, raw;
    const auto hold = [&](std::int64_t from, std::int64_t to) {
        from = std::clamp<std::int64_t>(from, 0, total); to = std::clamp<std::int64_t>(to, from, total);
        if (from >= base && to <= base + static_cast<std::int64_t>(mono.size())) return true;
        const auto count = static_cast<std::size_t>(std::min(std::max(held, to - from), total - from));
        raw.resize(count * static_cast<std::size_t>(factor));
        if (!source.read(static_cast<std::size_t>(from) * static_cast<std::size_t>(factor), raw.data(), raw.size())) return false;
        mono.resize(count); base = from;
        for (std::size_t i = 0; i < count; ++i) {
            float sum = 0.0f;
            for (int k = 0; k < factor; ++k) sum += raw[i * static_cast<std::size_t>(factor) + static_cast<std::size_t>(k)];
            mono[i] = sum / static_cast<float>(factor);
        }
        return true;
    };
    std::vector<double> window(length);
    for (std::size_t n = 0; n < length; ++n) window[n] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * static_cast<double>(n) / static_cast<double>(length - 1));
    constexpr int count = audioHighest - audioLowest + 1;
    std::array<double, count> turnCos{}, turnSin{};
    for (int p = 0; p < count; ++p) {
        const double step = 2.0 * 3.141592653589793 * 440.0 * std::exp2((audioLowest + p - 69) / 12.0) / rate;
        turnCos[static_cast<std::size_t>(p)] = std::cos(step); turnSin[static_cast<std::size_t>(p)] = std::sin(step);
    }
    std::vector<TimedNote> notes;
    const double sourceSeconds = static_cast<double>(clip.frames) / clip.sampleRate;
    const auto end = std::min(region.end(), song.length());
    if (clip.streamed() && song.secondsBetween(static_cast<double>(region.start), static_cast<double>(end)) > audioMaxStreamedSeconds) return std::nullopt;
    for (std::int64_t tick = region.start; tick < end; tick += timeline::ticksPerStep) {
        double seconds = region.audioOffset + song.secondsBetween(static_cast<double>(region.start), static_cast<double>(tick));
        if (region.loopSource && sourceSeconds > 0.0) seconds = std::fmod(seconds, sourceSeconds);
        const auto centre = static_cast<std::int64_t>(seconds * rate);
        const auto first = centre - static_cast<std::int64_t>(length / 2);
        if (centre < 0 || centre >= total) continue;
        if (!hold(first, first + static_cast<std::int64_t>(length))) return std::nullopt;
        const auto at = [&](std::int64_t i) { return i >= 0 && i < total ? static_cast<double>(mono[static_cast<std::size_t>(i - base)]) : 0.0; };
        double energy = 0.0;
        for (std::size_t n = 0; n < length; ++n) { const double v = at(first + static_cast<std::int64_t>(n)); energy += v * v; }
        if (std::sqrt(energy / static_cast<double>(length)) < audioQuietRms) continue;
        std::array<double, count> level{};
        for (int p = 0; p < count; ++p) {
            double c = 1.0, s = 0.0, re = 0.0, im = 0.0;
            const double tc = turnCos[static_cast<std::size_t>(p)], ts = turnSin[static_cast<std::size_t>(p)];
            for (std::size_t n = 0; n < length; ++n) {
                const double v = window[n] * at(first + static_cast<std::int64_t>(n));
                re += v * c; im -= v * s;
                const double nc = c * tc - s * ts; s = c * ts + s * tc; c = nc;
            }
            level[static_cast<std::size_t>(p)] = re * re + im * im;
        }
        double loudest = 0.0;
        for (const double v : level) loudest = std::max(loudest, v);
        if (!(loudest > 0.0)) continue;
        for (int p = 0; p < count; ++p) {
            const double v = level[static_cast<std::size_t>(p)];
            const bool peak = (p == 0 || v >= level[static_cast<std::size_t>(p - 1)]) && (p == count - 1 || v >= level[static_cast<std::size_t>(p + 1)]);
            if (!peak || v < loudest / 6.0) continue;
            notes.push_back({tick, std::min(end, tick + timeline::ticksPerStep), audioLowest + p, static_cast<float>(std::sqrt(v / loudest))});
        }
    }
    if (notes.empty()) return std::nullopt;
    return notes;
}

} // namespace alien::chord_detect
