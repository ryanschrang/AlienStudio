#include "PianoRollProgression.h"
#include <cstdlib>
#include <iostream>
#include <limits>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
int main() {
    using namespace alien;
    PianoRollPattern pattern;
    ProgressionSettings settings;
    auto result = insertProgression(pattern, 0, settings);
    require(result.changed() && pattern.notes.size() == 12 && result.selection.count == 12,
            "four triads are inserted and selected");
    const std::array<int, 12> expected {48,52,55,55,59,62,57,60,64,53,57,60};
    for (std::size_t i = 0; i < expected.size(); ++i)
        require(pattern.notes[i].pitch == expected[i] && pattern.notes[i].startStep == (i / 3) * 16
                && pattern.notes[i].lengthSteps == 16, "major I V vi IV has diatonic quality and contiguous bars");
    {   // INTEL-01: the Song chords over a clip, as block chords in the tonic's octave.
        PianoRollPattern written;
        const std::vector<ClipChord> chords{{0, 8, 0, ChordType::major}, {8, 8, 9, ChordType::minor}};
        const auto made = insertClipChords(written, chords, 50, 0.7f);
        require(made.changed() && written.notes.size() == 6 && made.selection.count == 6, "two chords, six notes, selected");
        require(written.notes[0].pitch == 48 && written.notes[1].pitch == 52 && written.notes[2].pitch == 55 && written.notes[0].lengthSteps == 8
                && written.notes[3].pitch == 57 && written.notes[4].pitch == 60 && written.notes[5].pitch == 64 && written.notes[3].startStep == 8,
                "C major then A minor, from the C at or below the tonic, for as long as each lasts");
        PianoRollPattern high;
        require(!insertClipChords(high, {{0, 4, 11, ChordType::major7}}, 124, 0.7f).changed() && high.notes.size() == 0, "a chord that leaves the MIDI range changes nothing");
        require(!insertClipChords(high, {}, 60, 0.7f).changed(), "no chords, no change");
    }
    pattern = {};
    settings.minor = true;
    settings.degrees = {1, 6, 3, 7};
    result = insertProgression(pattern, 0, settings);
    require(result.changed() && pattern.notes[1].pitch == 51 && pattern.notes[4].pitch == 60,
            "minor uses minor tonic and major sixth-degree triad");
    settings.degrees = {2, 2, 2, 2};
    pattern = {};
    require(insertProgression(pattern, 0, settings).changed() && pattern.notes[2].pitch == 56,
            "natural minor second degree is diminished");
    const auto before = pattern;
    require(insertProgression(pattern, 1, settings).status == ChordStampStatus::outOfBounds
            && samePianoRollPattern(pattern, before), "loop overflow leaves existing notes unchanged");
    settings.tonic = 120;
    require(!insertProgression(pattern, 0, settings).changed() && samePianoRollPattern(pattern, before),
            "invalid pitch leaves notes and IDs unchanged");
    settings.tonic = 48;
    settings.degrees[3] = 8;
    require(!insertProgression(pattern, 0, settings).changed() && samePianoRollPattern(pattern, before),
            "invalid final degree adds no partial sequence");
    settings.degrees[3] = 2;
    settings.chordSteps = std::numeric_limits<double>::infinity();
    require(!insertProgression(pattern, 0, settings).changed(), "infinite duration is rejected before conversion");
    settings.chordSteps = 4.0;
    PianoRollPattern full;
    while (full.notes.size() + 11 < PianoRollPattern::maxNotes) full.add(60, 0, 1);
    const auto fullBefore = full;
    require(insertProgression(full, 0, settings).status == ChordStampStatus::capacityExceeded
            && samePianoRollPattern(full, fullBefore), "capacity failure on final chord is atomic");
    settings.chordSteps = 1.001;
    pattern = {};
    require(insertProgression(pattern, 0.25, settings).changed() && pattern.valid()
            && pattern.notes[3].startStep == 1.25, "fractional inputs share a rounded tick grid without gaps");
    settings.tonic = 52;
    settings.degrees = {3, 3, 3, 3};
    pattern = {};
    require(insertProgression(pattern, 0, settings, ProjectMusicalScale{true, 2, ScaleType::harmonicMinor}).changed()
            && pattern.notes[0].pitch == 53 && pattern.notes[1].pitch == 57 && pattern.notes[2].pitch == 61,
            "D harmonic minor generates an augmented third-degree triad in the selected octave");
    for (auto type : {ScaleType::major, ScaleType::naturalMinor, ScaleType::harmonicMinor,
                      ScaleType::melodicMinor, ScaleType::dorian, ScaleType::mixolydian}) {
        for (int degree = 1; degree <= 7; ++degree) {
            pattern = {};
            settings.degrees.fill(degree);
            require(insertProgression(pattern, 0, settings, ProjectMusicalScale{true, 2, type}).changed(),
                    "every degree can generate in each supported scale");
            for (std::size_t i = 0; i < pattern.notes.size(); ++i)
                require(isPitchInScale(pattern.notes[i].pitch, {2, type}), "all generated notes belong to the project scale");
        }
    }
    const auto unchanged = pattern;
    for (const auto scale : {ProjectMusicalScale{}, ProjectMusicalScale{true, 2, ScaleType::minorPentatonic}})
        require(!insertProgression(pattern, 0, settings, scale).changed() && samePianoRollPattern(pattern, unchanged),
                "unsupported project scales leave notes and IDs unchanged");
    std::cout << "PASS: progression harmony, timing, selection and atomic limits\n";
}
