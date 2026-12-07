#pragma once
// MIDI-05 Seed melody: a generated melody from a random seed (the same seed gives the same melody), written into a
// Piano Roll clip at the cursor as one undoable edit, keeping the notes already there.
//
// One cell per sixteenth. Each cell starts a note with the chance `density` (the first always does, so a melody has
// a start). A note lasts until the next one starts (at most four cells) less a short gap. Its pitch takes a small
// step from the one before (mostly one or two places in the allowed set, sometimes a leap of up to four) within the
// octave and a fifth above `lowest`; the allowed set is every pitch, the project scale's, or the tones of the Song
// chord at the note's step (INTEL-01; the project scale, or every pitch, where there is no chord). Notes on a beat
// are accented. Deterministic: no clock, no global random state.
#include "PianoRollProcessing.h"
#include "PianoRollScale.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace alien {

enum class SeedMelodyPitches { chromatic, projectScale, songChords };
struct SeedMelodySettings {
    int steps{16}, density{60}, lowest{60};
    std::uint32_t seed{1};
    SeedMelodyPitches pitches{SeedMelodyPitches::chromatic};
};
enum class SeedMelodyStatus { generated, unchanged, invalidInput, capacityExceeded, outOfBounds, noScale };
struct SeedMelodyResult {
    SeedMelodyStatus status{SeedMelodyStatus::invalidInput};
    PianoRollSelection selection;
    bool changed() const noexcept { return status == SeedMelodyStatus::generated; }
};

inline constexpr int seedMelodySpan = 19;   // semitones above `lowest`: an octave and a fifth

// The pitch classes of a defined project scale, as a 12-bit set (bit 0 = C).
inline std::uint16_t seedMelodyScaleClasses(const ProjectMusicalScale& context) noexcept {
    if (!context.defined || !context.valid()) return 0;
    const auto mask = scaleMask(context.type);
    std::uint16_t classes = 0;
    for (int interval = 0; interval < 12; ++interval)
        if (mask & (1u << interval)) classes = static_cast<std::uint16_t>(classes | (1u << ((context.rootPitchClass + interval) % 12)));
    return classes;
}

inline SeedMelodyResult insertSeedMelody(PianoRollPattern& pattern, double start, const SeedMelodySettings& settings,
                                         const ProjectMusicalScale& context = {},
                                         const std::vector<std::uint16_t>* stepClasses = nullptr) noexcept {
    SeedMelodyResult result;
    if (!pattern.valid() || !std::isfinite(start) || start < 0 || start > pattern.loopSteps || settings.steps < 1
        || settings.steps > 64 || settings.density < 0 || settings.density > 100 || settings.lowest < 0
        || settings.lowest + seedMelodySpan > 127) return result;
    const std::uint16_t scale = seedMelodyScaleClasses(context);
    if (settings.pitches == SeedMelodyPitches::projectScale && scale == 0) { result.status = SeedMelodyStatus::noScale; return result; }
    if (settings.density == 0) { result.status = SeedMelodyStatus::unchanged; return result; }
    const int firstTick = PianoRollPattern::toTicks(start);
    if (firstTick + settings.steps * PianoRollPattern::ticksPerStep > pattern.loopSteps * PianoRollPattern::ticksPerStep) {
        result.status = SeedMelodyStatus::outOfBounds; return result;
    }
    std::uint32_t state = settings.seed == 0 ? 0x6D2B79F5u : settings.seed;
    auto next = [&state]() noexcept { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; };
    for (int i = 0; i < 4; ++i) next();   // nearby seeds start far apart
    // The rhythm first: which cells start a note.
    std::array<bool, 64> starts{};
    int count = 0;
    for (int cell = 0; cell < settings.steps; ++cell) {
        starts[static_cast<std::size_t>(cell)] = cell == 0 || static_cast<int>(next() % 100u) < settings.density;
        count += starts[static_cast<std::size_t>(cell)] ? 1 : 0;
    }
    if (pattern.notes.size() + static_cast<std::size_t>(count) > PianoRollPattern::maxNotes) {
        result.status = SeedMelodyStatus::capacityExceeded; return result;
    }
    auto candidate = pattern;
    int previous = -1;   // the last pitch, as a MIDI note
    for (int cell = 0; cell < settings.steps; ++cell) {
        if (!starts[static_cast<std::size_t>(cell)]) continue;
        int gap = 1;
        while (cell + gap < settings.steps && gap < 4 && !starts[static_cast<std::size_t>(cell + gap)]) ++gap;
        const int tick = firstTick + cell * PianoRollPattern::ticksPerStep;
        const auto step = static_cast<std::size_t>(tick / PianoRollPattern::ticksPerStep);
        std::uint16_t classes = 0x0fff;
        if (settings.pitches == SeedMelodyPitches::projectScale) classes = scale;
        if (settings.pitches == SeedMelodyPitches::songChords) {
            const std::uint16_t chord = stepClasses != nullptr && step < stepClasses->size() ? (*stepClasses)[step] : 0;
            classes = chord != 0 ? chord : scale != 0 ? scale : 0x0fff;
        }
        std::array<int, seedMelodySpan + 1> allowed{};
        int choices = 0;
        for (int p = settings.lowest; p <= settings.lowest + seedMelodySpan; ++p)
            if ((classes >> (p % 12)) & 1u) allowed[static_cast<std::size_t>(choices++)] = p;
        if (choices == 0) return {};
        // Where the last pitch sits in this set (the nearest at or below it), then a small step from there.
        int at = choices / 3;
        if (previous >= 0) {
            at = 0;
            for (int i = 0; i < choices; ++i) if (allowed[static_cast<std::size_t>(i)] <= previous) at = i;
            const int roll = static_cast<int>(next() % 100u);
            const int size = roll < 15 ? 0 : roll < 60 ? 1 : roll < 88 ? 2 : 3 + static_cast<int>(next() % 2u);
            const int direction = (next() & 1u) != 0 ? 1 : -1;
            at += direction * size;
            if (at < 0) at = -at;                          // bounce off the bottom
            if (at >= choices) at = 2 * (choices - 1) - at; // and the top
            at = std::clamp(at, 0, choices - 1);
        }
        const int pitch = allowed[static_cast<std::size_t>(at)];
        previous = pitch;
        const bool onBeat = cell % 4 == 0;
        const int velocity = (onBeat ? 108 : 92) + static_cast<int>(next() % 13u) - 6;
        const double length = gap - 0.1;
        const auto id = candidate.add(pitch, PianoRollPattern::fromTicks(tick), length, static_cast<float>(velocity) / 127.0f);
        if (!id || !result.selection.add(id)) return {};
    }
    if (!candidate.valid()) return {};
    pattern = candidate; result.status = SeedMelodyStatus::generated;
    return result;
}

} // namespace alien
