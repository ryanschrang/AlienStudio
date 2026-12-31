#include "PianoRollChordStamp.h"
#include <cstdlib>
#include <iostream>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    using namespace alien;
    PianoRollPattern pattern;
    ChordStampSettings settings;
    settings.root = 60;
    settings.lengthSteps = 3.5;
    settings.velocity = 64.0f / 127.0f;
    auto result = stampChord(pattern, 4.25, settings);
    require(result.changed() && result.selection.count == 3 && pattern.notes.size() == 3,
            "major triad stamps transactionally and selects its notes");
    require(pattern.notes[0].pitch == 60 && pattern.notes[1].pitch == 64 && pattern.notes[2].pitch == 67,
            "major stamp uses root, third and fifth");
    for (std::size_t i = 0; i < result.selection.count; ++i) {
        const auto id = result.selection.ids[i];
        const auto* note = pattern.find(id);
        require(note != nullptr && note->startStep == 4.25 && note->lengthSteps == 3.5
                && note->velocity == settings.velocity, "stamp preserves shared timing, length and velocity");
    }

    settings.type = ChordType::minor7;
    settings.inversion = 2;
    const auto pitches = chordPitches(settings);
    require(pitches.count == 4 && pitches.values[0] == 67 && pitches.values[1] == 70 && pitches.values[2] == 72 && pitches.values[3] == 75,
            "second inversion raises the two lowest minor seventh tones");
    settings.type = ChordType::suspended4;
    settings.inversion = 0;
    require(chordPitches(settings).values[1] == 65, "suspended fourth replaces the third");

    const auto unchanged = pattern;
    settings.root = 127;
    require(stampChord(pattern, 8, settings).status == ChordStampStatus::invalidInput
            && samePianoRollPattern(pattern, unchanged), "out-of-range chord pitches leave pattern unchanged");
    settings.root = 60;
    settings.lengthSteps = 4;
    require(stampChord(pattern, 62, settings).status == ChordStampStatus::outOfBounds
            && samePianoRollPattern(pattern, unchanged), "clip-boundary failure is transactional");

    PianoRollPattern full;
    for (std::size_t i = 0; i + 2 < PianoRollPattern::maxNotes; ++i) full.add(static_cast<int>(i % 128), 0, 1);
    const auto fullBefore = full;
    require(stampChord(full, 4, settings).status == ChordStampStatus::capacityExceeded
            && samePianoRollPattern(full, fullBefore), "capacity failure adds no partial chord");

    for (const auto type : { ChordType::major, ChordType::minor, ChordType::diminished,
                            ChordType::augmented, ChordType::suspended2, ChordType::suspended4,
                            ChordType::dominant7, ChordType::major7, ChordType::minor7,
                            ChordType::major6, ChordType::minor6, ChordType::diminished7,
                            ChordType::halfDiminished7, ChordType::minorMajor7, ChordType::dominant7sus4 }) {
        settings.type = type;
        settings.inversion = 0;
        require(chordPitches(settings).count >= 3, "every exposed chord type generates pitches");
    }
    {   // MIDI-06: the triad the project scale gives a root.
        const ProjectMusicalScale cMajor{true, 0, ScaleType::major};
        const auto name = [&](const ProjectMusicalScale& scale, int pitch) { return scaleChordType(scale, pitch); };
        require(name(cMajor, 60) == ChordType::major && name(cMajor, 62) == ChordType::minor && name(cMajor, 64) == ChordType::minor
                && name(cMajor, 65) == ChordType::major && name(cMajor, 67) == ChordType::major && name(cMajor, 69) == ChordType::minor
                && name(cMajor, 71) == ChordType::diminished, "C major gives I ii iii IV V vi vii-dim");
        require(name(cMajor, 61) == std::nullopt && name(cMajor, 66) == std::nullopt, "a root outside the scale gives none");
        require(name(cMajor, 72) == ChordType::major && name(cMajor, 12) == ChordType::major, "the octave does not matter");
        const ProjectMusicalScale aMinor{true, 9, ScaleType::naturalMinor};
        require(name(aMinor, 69) == ChordType::minor && name(aMinor, 72) == ChordType::major && name(aMinor, 74) == ChordType::minor
                && name(aMinor, 71) == ChordType::diminished && name(aMinor, 76) == ChordType::minor, "A natural minor gives i III iv v and ii-dim");
        const ProjectMusicalScale aHarmonic{true, 9, ScaleType::harmonicMinor};
        require(name(aHarmonic, 72) == ChordType::augmented && name(aHarmonic, 76) == ChordType::major, "harmonic minor gives III augmented and V major");
        const ProjectMusicalScale dDorian{true, 2, ScaleType::dorian};
        require(name(dDorian, 62) == ChordType::minor && name(dDorian, 67) == ChordType::major && name(dDorian, 71) == ChordType::diminished, "D dorian gives i IV and vi-dim");
        require(name({false, 0, ScaleType::major}, 60) == std::nullopt, "no project scale gives none");
        require(name({true, 0, ScaleType::majorPentatonic}, 60) == std::nullopt && name({true, 0, ScaleType::chromatic}, 60) == std::nullopt
                && name({true, 0, ScaleType::blues}, 60) == std::nullopt, "scales without seven notes give none");
        require(name(cMajor, -1) == std::nullopt && name(cMajor, 128) == std::nullopt, "a pitch outside MIDI gives none");
        ChordStampSettings stamp;
        stamp.root = 62; stamp.type = *name(cMajor, 62);
        require(chordPitches(stamp).values[1] == 65, "D in C major stamps D F A");
    }
    std::cout << "PASS: chord types, inversions, stamping and transactional limits\n";
}
