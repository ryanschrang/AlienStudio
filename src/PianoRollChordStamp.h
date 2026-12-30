#pragma once

#include "PianoRollProcessing.h"
#include "PianoRollScale.h"
#include <bit>
#include <optional>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>

namespace alien {

enum class ChordType { major, minor, diminished, augmented, suspended2, suspended4,
                       dominant7, major7, minor7,
                       major6, minor6, diminished7, halfDiminished7, minorMajor7, dominant7sus4,
                       // REQ-43: extended and altered chords. Only append: the value is stored in projects.
                       dominant9, major9, minor9, addNine, sixNine, dominant11, minor11, dominant13, major13,
                       dominant7flat9, dominant7sharp9, dominant7flat5, dominant7sharp5, major7sharp11 };

// REQ-43: how a chord's notes are spread. Close keeps them inside the chord's own span; open raises the second note
// from the bottom an octave; drop 2 and drop 3 lower the second or third note from the top an octave.
enum class ChordVoicing { close, open, drop2, drop3 };
inline constexpr int chordVoicingCount = 4;

// How a chord is played: which note is at the bottom (inversion), how it is spread, and a slash bass under it.
struct ChordShape {
    int inversion {};
    ChordVoicing voicing { ChordVoicing::close };
    int bass { -1 };   // pitch class of the note under the chord, or -1 for none
    bool operator==(const ChordShape&) const = default;
    bool valid() const noexcept {
        return inversion >= 0 && inversion < 7 && static_cast<int>(voicing) >= 0 && static_cast<int>(voicing) < chordVoicingCount
               && bass >= -1 && bass < 12;
    }
};

struct ChordStampSettings {
    int root { 60 };
    ChordType type { ChordType::major };
    int inversion {};
    double lengthSteps { 4.0 };
    float velocity { 0.8f };
    ChordVoicing voicing { ChordVoicing::close };
    int bass { -1 };
};

enum class ChordStampStatus { stamped, invalidInput, capacityExceeded, outOfBounds };

struct ChordPitches {
    std::array<int, 8> values {};   // lowest first
    std::size_t count {};
};

struct ChordStampResult {
    ChordStampStatus status { ChordStampStatus::invalidInput };
    PianoRollSelection selection;
    bool changed() const noexcept { return status == ChordStampStatus::stamped; }
};

// MIDI-06: the triad the project scale gives the note `rootPitch`, stacking thirds within the scale (C in C major is major, D is
// minor, B is diminished; harmonic minor's third degree is augmented). Only for a defined seven-note scale; empty when the project
// has none or the note is not in it.
inline std::optional<ChordType> scaleChordType(const ProjectMusicalScale& scale, int rootPitch) noexcept {
    if (!scale.defined || !scale.valid() || rootPitch < 0 || rootPitch > 127) return std::nullopt;
    const auto mask = scaleMask(scale.type);
    if (std::popcount(mask) != 7) return std::nullopt;
    std::array<int, 7> degrees{};
    int count = 0;
    for (int semitone = 0; semitone < 12; ++semitone) if (mask & (1u << semitone)) degrees[static_cast<std::size_t>(count++)] = semitone;
    const int relative = ((rootPitch - scale.rootPitchClass) % 12 + 12) % 12;
    int degree = -1;
    for (int i = 0; i < 7; ++i) if (degrees[static_cast<std::size_t>(i)] == relative) degree = i;
    if (degree < 0) return std::nullopt;
    const auto at = [&](int index) { return degrees[static_cast<std::size_t>(index % 7)] + (index / 7) * 12; };
    const int third = at(degree + 2) - at(degree), fifth = at(degree + 4) - at(degree);
    return fifth == 8 ? ChordType::augmented : fifth == 6 ? ChordType::diminished : third == 3 ? ChordType::minor : ChordType::major;
}

// The semitones above the root of each chord tone, lowest first.
inline ChordPitches chordIntervals(ChordType type) noexcept {
    const auto make = [](std::initializer_list<int> list) {
        ChordPitches out;
        for (const int v : list) out.values[out.count++] = v;
        return out;
    };
    switch (type) {
        case ChordType::major:      return make({ 0, 4, 7 });
        case ChordType::minor:      return make({ 0, 3, 7 });
        case ChordType::diminished: return make({ 0, 3, 6 });
        case ChordType::augmented:  return make({ 0, 4, 8 });
        case ChordType::suspended2: return make({ 0, 2, 7 });
        case ChordType::suspended4: return make({ 0, 5, 7 });
        case ChordType::dominant7:  return make({ 0, 4, 7, 10 });
        case ChordType::major7:     return make({ 0, 4, 7, 11 });
        case ChordType::minor7:     return make({ 0, 3, 7, 10 });
        case ChordType::major6:     return make({ 0, 4, 7, 9 });
        case ChordType::minor6:     return make({ 0, 3, 7, 9 });
        case ChordType::diminished7: return make({ 0, 3, 6, 9 });
        case ChordType::halfDiminished7: return make({ 0, 3, 6, 10 });
        case ChordType::minorMajor7: return make({ 0, 3, 7, 11 });
        case ChordType::dominant7sus4: return make({ 0, 5, 7, 10 });
        case ChordType::dominant9:  return make({ 0, 4, 7, 10, 14 });
        case ChordType::major9:     return make({ 0, 4, 7, 11, 14 });
        case ChordType::minor9:     return make({ 0, 3, 7, 10, 14 });
        case ChordType::addNine:    return make({ 0, 4, 7, 14 });
        case ChordType::sixNine:    return make({ 0, 4, 7, 9, 14 });
        case ChordType::dominant11: return make({ 0, 7, 10, 14, 17 });   // the third clashes with the 11th, so it is left out
        case ChordType::minor11:    return make({ 0, 3, 7, 10, 14, 17 });
        case ChordType::dominant13: return make({ 0, 4, 7, 10, 14, 21 });
        case ChordType::major13:    return make({ 0, 4, 7, 11, 14, 21 });
        case ChordType::dominant7flat9:  return make({ 0, 4, 7, 10, 13 });
        case ChordType::dominant7sharp9: return make({ 0, 4, 7, 10, 15 });
        case ChordType::dominant7flat5:  return make({ 0, 4, 6, 10 });
        case ChordType::dominant7sharp5: return make({ 0, 4, 8, 10 });
        case ChordType::major7sharp11:   return make({ 0, 4, 7, 11, 18 });
    }
    return {};
}

inline ChordPitches chordPitches(const ChordStampSettings& settings) noexcept {
    ChordPitches result = chordIntervals(settings.type);
    if (result.count == 0 || settings.root < 0 || settings.root > 127 || settings.inversion < 0
        || settings.inversion >= static_cast<int>(result.count) || settings.bass < -1 || settings.bass > 11) return {};
    const auto begin = result.values.begin();
    const auto sort = [&] { std::sort(begin, begin + static_cast<std::ptrdiff_t>(result.count)); };
    for (std::size_t i = 0; i < result.count; ++i) result.values[i] += settings.root;
    for (int inversion = 0; inversion < settings.inversion; ++inversion) {
        result.values[0] += 12;
        sort();
    }
    switch (settings.voicing) {
        case ChordVoicing::close: break;
        case ChordVoicing::open:  result.values[1] += 12; break;
        case ChordVoicing::drop2: result.values[result.count - 2] -= 12; break;
        case ChordVoicing::drop3: result.values[result.count - 3] -= 12; break;
    }
    sort();
    // A slash bass goes under the lowest note, unless that note already is it.
    if (settings.bass >= 0 && ((result.values[0] % 12) + 12) % 12 != settings.bass) {
        const int below = result.values[0] - ((result.values[0] - settings.bass) % 12 + 12) % 12;
        for (std::size_t i = result.count; i > 0; --i) result.values[i] = result.values[i - 1];
        result.values[0] = below;
        ++result.count;
    }
    for (std::size_t i = 0; i < result.count; ++i)
        if (result.values[i] < 0 || result.values[i] > 127) return {};
    return result;
}

// The chord's tones at `root` (a MIDI note) played as `shape` says. An inversion past the chord's last note (left over
// from a bigger chord) becomes the last one.
inline ChordPitches shapedChord(int root, ChordType type, const ChordShape& shape) noexcept {
    const int count = static_cast<int>(chordIntervals(type).count);
    ChordStampSettings settings;
    settings.root = root;
    settings.type = type;
    settings.inversion = std::clamp(shape.inversion, 0, std::max(0, count - 1));
    settings.voicing = shape.voicing;
    settings.bass = shape.bass;
    return chordPitches(settings);
}

inline ChordStampResult stampChord(PianoRollPattern& pattern, double start,
                                   const ChordStampSettings& settings) noexcept {
    ChordStampResult result;
    const auto pitches = chordPitches(settings);
    if (!pattern.valid() || pitches.count == 0 || !std::isfinite(start)
        || !std::isfinite(settings.lengthSteps) || !std::isfinite(settings.velocity)
        || settings.lengthSteps < PianoRollPattern::minLength || settings.velocity <= 0.0f
        || settings.velocity > 1.0f) return result;
    const int startTicks = PianoRollPattern::toTicks(start);
    const int lengthTicks = PianoRollPattern::toTicks(settings.lengthSteps);
    if (startTicks < 0 || startTicks >= pattern.loopSteps * PianoRollPattern::ticksPerStep
        || lengthTicks < 1 || startTicks + lengthTicks > pattern.loopSteps * PianoRollPattern::ticksPerStep) {
        result.status = ChordStampStatus::outOfBounds;
        return result;
    }
    if (pattern.notes.size() + pitches.count > PianoRollPattern::maxNotes) {
        result.status = ChordStampStatus::capacityExceeded;
        return result;
    }
    auto candidate = pattern;
    for (std::size_t i = 0; i < pitches.count; ++i) {
        const auto id = candidate.add(pitches.values[i], start, settings.lengthSteps, settings.velocity);
        if (id == 0 || !result.selection.add(id)) return {};
    }
    pattern = candidate;
    result.status = ChordStampStatus::stamped;
    return result;
}

} // namespace alien
