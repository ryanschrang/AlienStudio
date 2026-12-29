#pragma once
// REQ-46: names the chord a set of notes spells, with its Roman numeral when the chord belongs to the project's key.
// Only the chord types the app knows are named; any other set of notes reads as nothing.
#include "ChordIdeas.h"
#include "LiveChords.h"
#include <bit>
#include <cstdint>
#include <optional>
#include <string>

namespace alien::music {

struct NamedChord {
    int root{};   // pitch class
    ChordType type{ChordType::major};
    int bass{};   // pitch class of the lowest note
};

// The chord spelled by `classes` (one bit per pitch class) over the lowest pitch class `bass`. A chord on the bass is
// preferred, so C E G A is C6 while A C E G is Am7; otherwise it is an inversion of the first type that fits.
inline std::optional<NamedChord> readChord(std::uint16_t classes, int bass) noexcept {
    if (std::popcount(classes) < 3 || bass < 0 || bass > 11) return std::nullopt;
    constexpr int types = static_cast<int>(timeline::chordQualityCount);
    for (int t = 0; t < types; ++t)
        if (chordClasses(bass, static_cast<ChordType>(t)) == classes) return NamedChord{bass, static_cast<ChordType>(t), bass};
    for (int t = 0; t < types; ++t)
        for (int root = 0; root < 12; ++root)
            if (chordClasses(root, static_cast<ChordType>(t)) == classes) return NamedChord{root, static_cast<ChordType>(t), bass};
    return std::nullopt;
}

// "C/E (I)": the chord's symbol, the bass after a slash when it is not the root, and the numeral when every note of the
// chord is in the project's seven-note key.
inline std::string chordReading(const NamedChord& chord, const ProjectMusicalScale& scale) {
    std::string out = chordSymbol(chord.root, chord.type);
    if (chord.bass != chord.root) out += std::string("/") + timeline::chordRootName(chord.bass);
    if (!scale.defined || !scale.valid() || std::popcount(scaleMask(scale.type)) != 7) return out;
    if ((chordClasses(chord.root, chord.type) & ~scaleClasses(scale)) != 0) return out;
    const int relative = (chord.root - scale.rootPitchClass + 12) % 12;
    for (int degree = 0; degree < 7; ++degree)
        if (degreeSemitone(scale, degree) == relative) return out + " (" + romanNumeral(degree, chord.type) + ")";
    return out;
}

// Collects notes one at a time, then reads them.
class ChordNotes {
public:
    void add(int pitch) noexcept {
        if (pitch < 0 || pitch > 127) return;
        classes |= static_cast<std::uint16_t>(1u << (pitch % 12));
        if (lowest < 0 || pitch < lowest) lowest = pitch;
    }
    // Empty when the notes are no chord the app knows.
    std::string reading(const ProjectMusicalScale& scale) const {
        const auto chord = lowest < 0 ? std::nullopt : readChord(classes, lowest % 12);
        return chord ? chordReading(*chord, scale) : std::string();
    }

private:
    std::uint16_t classes{};
    int lowest{-1};
};
}
