#pragma once
// The project's musical context (INTEL-01, Tier 3): one place that turns the project scale and the Song chord track
// into the pitches that fit, so every smart feature reads the same answer instead of each working it out its own way.
// A context is the project scale (or none) and, at a Song position, the chord the chord track holds there (or none).
// Pure functions; LiveKeyLock is allocation-free and may run on the audio thread.
#include "PianoRollChordStamp.h"
#include "PianoRollScale.h"
#include "SongChord.h"
#include "Timeline.h"
#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>

namespace alien::music {

inline constexpr std::uint16_t allClasses = 0x0fff;

// Rotates a mask of intervals above a root into a mask of pitch classes (bit 0 is C).
inline std::uint16_t fromRoot(std::uint16_t intervals, int root) noexcept {
    std::uint16_t classes = 0;
    for (int i = 0; i < 12; ++i)
        if ((intervals >> i) & 1u) classes |= static_cast<std::uint16_t>(1u << ((i + root % 12 + 12) % 12));
    return classes;
}
// The pitch classes of the project scale; every class when no scale is set.
inline std::uint16_t scaleClasses(const ProjectMusicalScale& scale) noexcept {
    if (!scale.defined || !scale.valid()) return allClasses;
    const auto mask = scaleMask(scale.type);
    return mask == 0 ? allClasses : fromRoot(mask, scale.rootPitchClass);
}
// The pitch classes of a chord (its root a pitch class), in the Piano Roll's chord vocabulary.
inline std::uint16_t chordClasses(int root, ChordType quality) noexcept {
    ChordStampSettings settings; settings.root = 60; settings.type = quality;
    const auto pitches = chordPitches(settings);
    std::uint16_t intervals = 0;
    for (std::size_t i = 0; i < pitches.count; ++i) intervals |= static_cast<std::uint16_t>(1u << ((pitches.values[i] - 60 + 120) % 12));
    return fromRoot(intervals, root);
}

// The context at one moment.
struct Context {
    ProjectMusicalScale scale;
    std::optional<timeline::SongChord> chord;

    std::uint16_t scaleMask() const noexcept { return scaleClasses(scale); }
    std::uint16_t chordMask() const noexcept { return chord ? chordClasses(chord->root, chord->quality) : std::uint16_t{0}; }
    // The pitch classes to prefer: the chord's when there is one, otherwise the scale's.
    std::uint16_t preferred() const noexcept { return chord ? chordMask() : scaleMask(); }
    enum class Role { chordTone, scaleTone, outside };
    Role roleOf(int pitch) const noexcept {
        const auto bit = static_cast<std::uint16_t>(1u << ((pitch % 12 + 12) % 12));
        if ((chordMask() & bit) != 0) return Role::chordTone;
        if ((scaleMask() & bit) != 0) return Role::scaleTone;
        return Role::outside;
    }
};
// The context at Song tick `tick`: the project scale and the chord there (none in a gap).
inline Context contextAt(const ProjectMusicalScale& scale, const timeline::Timeline& song, std::int64_t tick) {
    Context context{scale, std::nullopt};
    if (const auto* chord = song.chordAt(tick)) context.chord = *chord;
    return context;
}

// The MIDI pitch nearest `pitch` whose class is in `mask` (ties go down), within 0 to 127; `pitch` itself when it fits
// or the mask is empty.
inline int nearestIn(int pitch, std::uint16_t mask) noexcept {
    if (pitch < 0 || pitch > 127 || (mask & allClasses) == 0) return pitch;
    for (int distance = 0; distance < 12; ++distance) {
        for (const int candidate : {pitch - distance, pitch + distance}) {
            if (candidate < 0 || candidate > 127) continue;
            if ((mask >> (candidate % 12)) & 1u) return candidate;
        }
    }
    return pitch;
}

// The first pitch from `pitch` in `direction` (+1 up, -1 down) whose class is in `mask`, or the nearest either way when
// there is none that way; `pitch` itself when it fits or the mask is empty. For moving notes: a drag up never lands lower.
inline int nextIn(int pitch, std::uint16_t mask, int direction) noexcept {
    if (pitch < 0 || pitch > 127 || (mask & allClasses) == 0 || direction == 0) return nearestIn(pitch, mask);
    for (int candidate = pitch; candidate >= 0 && candidate <= 127 && std::abs(candidate - pitch) < 12; candidate += direction > 0 ? 1 : -1)
        if ((mask >> (candidate % 12)) & 1u) return candidate;
    return nearestIn(pitch, mask);
}

// Play in key: live notes snapped to the context. Off plays them as they are; scale snaps to the project scale; chord
// snaps to the Song chord at the playhead (the scale where there is none).
enum class KeyLock : int { off, scale, chord };

// Remembers which pitch each held key was snapped to, so its release ends that pitch even if the context changed
// while it was held. Channel 0 is the typing keyboard, 1 to 16 MIDI channels. No allocation.
class LiveKeyLock {
public:
    LiveKeyLock() { for (auto& channel : held) channel.fill(-1); }
    // The pitch to play for key `note` (velocity 0 is a release); a negative note (a silence) passes through.
    int map(int note, float velocity, int channel, std::uint16_t mask) noexcept {
        if (note < 0 || note > 127) return note;
        auto& slot = held[static_cast<std::size_t>(std::clamp(channel, 0, 16))][static_cast<std::size_t>(note)];
        if (velocity > 0.0f) {
            const int mapped = nearestIn(note, mask);
            slot = static_cast<std::int8_t>(mapped);
            return mapped;
        }
        const int mapped = slot >= 0 ? slot : note;
        slot = -1;
        return mapped;
    }
    void reset() noexcept { for (auto& channel : held) channel.fill(-1); }
private:
    std::array<std::array<std::int8_t, 128>, 17> held{};
};

} // namespace alien::music
