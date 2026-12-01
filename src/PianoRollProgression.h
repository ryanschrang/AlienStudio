#pragma once
#include "PianoRollChordStamp.h"
#include "PianoRollScale.h"
#include <bit>
#include <optional>
#include <vector>

namespace alien {

struct ProgressionSettings {
    int tonic { 48 }; // MIDI tonic also chooses the register.
    bool minor {};
    std::array<int, 4> degrees { 1, 5, 6, 4 };
    double chordSteps { 16.0 }; // One 4/4 bar, on the sixteenth-note grid.
    float velocity { 0.8f };
};

// INTEL-01: a chord the chord track holds over part of a clip's loop (steps).
struct ClipChord { double start{}, length{}; int root{}; ChordType quality{ChordType::major}; };

// Writes each chord as a root-position block chord, its root in the octave of `registerBase` (the C at or below it),
// for as long as it lasts. Built on a copy: nothing changes unless every chord fits.
inline ChordStampResult insertClipChords(PianoRollPattern& pattern, const std::vector<ClipChord>& chords, int registerBase, float velocity) noexcept {
    ChordStampResult result;
    if (!pattern.valid() || chords.empty() || registerBase < 0 || registerBase > 127 || !std::isfinite(velocity)) return result;
    auto candidate = pattern;
    const int octave = registerBase - registerBase % 12;
    for (const auto& c : chords) {
        if (!(c.length >= PianoRollPattern::minLength) || c.start < 0 || c.start + c.length > pattern.loopSteps + 1e-9) { result.status = ChordStampStatus::outOfBounds; return result; }
        ChordStampSettings voicing; voicing.root = octave + c.root; voicing.type = c.quality;
        const auto pitches = chordPitches(voicing);
        if (voicing.root > 127 || pitches.count == 0) { result.status = ChordStampStatus::outOfBounds; return result; }
        for (std::size_t i = 0; i < pitches.count; ++i) {
            // Every note above the root and within the MIDI range (the chord helper folds notes that would not fit).
            if (voicing.root > 127 || pitches.values[i] < voicing.root || pitches.values[i] > 127) { result.status = ChordStampStatus::outOfBounds; return result; }
            const auto id = candidate.add(pitches.values[i], c.start, c.length, std::clamp(velocity, 1.0f / 127.0f, 1.0f));
            if (id == 0) { result.status = ChordStampStatus::capacityExceeded; return result; }
            result.selection.add(id);
        }
    }
    pattern = candidate;
    result.status = ChordStampStatus::stamped;
    return result;
}

inline bool supportsProgressionScale(ProjectMusicalScale scale) noexcept {
    return scale.defined && scale.valid() && std::popcount(scaleMask(scale.type)) == 7;
}

// Message-thread operation. Build on a copy so a failed final chord cannot leave
// a partial progression, consume IDs, or alter any existing notes.
inline ChordStampResult insertProgression(PianoRollPattern& pattern, double start,
                                         const ProgressionSettings& settings,
                                         std::optional<ProjectMusicalScale> projectScale = {}) noexcept {
    ChordStampResult result;
    if (!pattern.valid() || settings.tonic < 0 || settings.tonic > 127
        || !std::isfinite(start) || !std::isfinite(settings.chordSteps)
        || settings.chordSteps < PianoRollPattern::minLength
        || settings.chordSteps > pattern.loopSteps || start < 0 || start > pattern.loopSteps)
        return result;
    if (projectScale && !supportsProgressionScale(*projectScale)) return result;
    const auto mode = projectScale ? projectScale->type : settings.minor ? ScaleType::naturalMinor : ScaleType::major;
    const auto mask = scaleMask(mode);
    std::array<int, 7> scale{};
    int index = 0;
    for (int semitone = 0; semitone < 12; ++semitone)
        if (mask & (1u << semitone)) scale[index++] = semitone;
    const int tonic = projectScale ? settings.tonic / 12 * 12 + projectScale->rootPitchClass : settings.tonic;
    const int lengthTicks = PianoRollPattern::toTicks(settings.chordSteps);
    const int startTicks = PianoRollPattern::toTicks(start);
    if (startTicks + 4 * lengthTicks > pattern.loopSteps * PianoRollPattern::ticksPerStep) {
        result.status = ChordStampStatus::outOfBounds;
        return result;
    }
    auto candidate = pattern;
    for (std::size_t chord = 0; chord < settings.degrees.size(); ++chord) {
        const int degree = settings.degrees[chord] - 1;
        if (degree < 0 || degree >= 7) return {};
        const int third = scale[(degree + 2) % 7] + ((degree + 2) / 7) * 12 - scale[degree];
        const int fifth = scale[(degree + 4) % 7] + ((degree + 4) / 7) * 12 - scale[degree];
        ChordStampSettings stamp;
        stamp.root = tonic + scale[degree];
        stamp.type = fifth == 8 ? ChordType::augmented : fifth == 6 ? ChordType::diminished
                              : third == 3 ? ChordType::minor : ChordType::major;
        stamp.lengthSteps = static_cast<double>(lengthTicks) / PianoRollPattern::ticksPerStep;
        stamp.velocity = settings.velocity;
        const auto added = stampChord(candidate,
            static_cast<double>(startTicks + static_cast<int>(chord) * lengthTicks) / PianoRollPattern::ticksPerStep, stamp);
        if (!added.changed()) return { added.status, {} };
        for (std::size_t i = 0; i < added.selection.count; ++i) result.selection.add(added.selection.ids[i]);
    }
    pattern = candidate;
    result.status = ChordStampStatus::stamped;
    return result;
}
} // namespace alien
