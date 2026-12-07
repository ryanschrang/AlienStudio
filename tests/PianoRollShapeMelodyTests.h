#pragma once
#include "PianoRollShapeMelody.h"

// MIDI-05 Shape melody: pitches follow the contour, on the allowed pitches, in range, keeping existing notes.
static void shapeMelodyTests() {
    using namespace alien;
    const auto pitchesFrom = [](const PianoRollPattern& p, std::size_t first) {
        std::vector<int> v; for (std::size_t i = first; i < p.notes.size(); ++i) v.push_back(p.notes[i].pitch); return v;
    };
    {   // Rise climbs from the lowest pitch to the top of the range; Fall is its mirror.
        PianoRollPattern rise, fall;
        require(insertShapeMelody(rise, 0, {16, 2, 60, ShapeContour::rise}).changed()
                && insertShapeMelody(fall, 0, {16, 2, 60, ShapeContour::fall}).changed(), "rise and fall generate");
        const auto up = pitchesFrom(rise, 0), down = pitchesFrom(fall, 0);
        require(up.size() == 8 && up.front() == 60 && up.back() == 60 + seedMelodySpan, "Rise spans the lowest to the top pitch");
        require(std::is_sorted(up.begin(), up.end()) && std::vector<int>(up.rbegin(), up.rend()) == down, "Rise climbs and Fall mirrors it");
        for (std::size_t i = 0; i < rise.notes.size(); ++i) {
            const auto& n = rise.notes[i];
            require(n.startStep == 2.0 * static_cast<double>(i) && std::abs(n.lengthSteps - 1.9) < 1e-9, "a note every two cells, running to the next less a gap");
        }
        require(rise.notes[7].velocity > rise.notes[1].velocity && rise.notes[0].velocity > rise.notes[1].velocity - 0.2f,
                "louder toward the peak");
    }
    {   // Arch peaks in the middle, Valley dips there, Wave rises twice.
        PianoRollPattern arch, valley, wave;
        insertShapeMelody(arch, 0, {17, 2, 50, ShapeContour::arch});
        insertShapeMelody(valley, 0, {17, 2, 50, ShapeContour::valley});
        insertShapeMelody(wave, 0, {17, 2, 50, ShapeContour::wave});
        const auto a = pitchesFrom(arch, 0), v = pitchesFrom(valley, 0), w = pitchesFrom(wave, 0);
        require(a.size() == 9 && a[4] == 50 + seedMelodySpan && a.front() == 50 && a.back() == 50, "Arch peaks in the middle");
        require(v[4] == 50 && v.front() == 50 + seedMelodySpan, "Valley dips in the middle");
        require(w[0] == 50 && w[2] == 50 + seedMelodySpan && w[4] == 50 && w[6] == 50 + seedMelodySpan && w[8] == 50, "Wave rises and falls twice");
        PianoRollPattern again; insertShapeMelody(again, 0, {17, 2, 50, ShapeContour::arch});
        require(samePianoRollPattern(again, arch), "the same settings always give the same melody");
    }
    {   // The last note stops at the end of the steps; existing notes are kept; one note is the lowest.
        PianoRollPattern p; const auto keep = p.add(40, 3, 1);
        const auto result = insertShapeMelody(p, 4, {5, 4, 60, ShapeContour::rise});
        require(result.changed() && p.notes.size() == 3 && result.selection.count == 2 && !result.selection.contains(keep), "the new notes are selected; existing ones kept");
        require(p.notes[1].startStep == 4 && p.notes[2].startStep == 8 && std::abs(p.notes[2].lengthSteps - 0.9) < 1e-9, "the last note ends with the steps");
        PianoRollPattern one; insertShapeMelody(one, 0, {1, 1, 64, ShapeContour::fall});
        require(one.notes.size() == 1 && one.notes[0].pitch == 64 + seedMelodySpan, "a single note sits at the contour's start");
    }
    {   // Project scale and Song chord tones.
        ProjectMusicalScale scale; scale.defined = true; scale.rootPitchClass = 2; scale.type = ScaleType::dorian;
        const auto classes = seedMelodyScaleClasses(scale);
        PianoRollPattern p;
        require(insertShapeMelody(p, 0, {32, 1, 48, ShapeContour::wave, SeedMelodyPitches::projectScale}, scale).changed(), "a scale melody generates");
        for (std::size_t i = 0; i < p.notes.size(); ++i) require(((classes >> (p.notes[i].pitch % 12)) & 1u) != 0, "every pitch is in the project scale");
        std::vector<std::uint16_t> chords(64, 0);
        for (int s = 0; s < 8; ++s) chords[static_cast<std::size_t>(s)] = (1u << 0) | (1u << 4) | (1u << 7);   // C major
        for (int s = 8; s < 16; ++s) chords[static_cast<std::size_t>(s)] = (1u << 9) | (1u << 0) | (1u << 4);  // A minor
        PianoRollPattern c;
        require(insertShapeMelody(c, 0, {16, 1, 55, ShapeContour::rise, SeedMelodyPitches::songChords}, {}, &chords).changed(), "a chord melody generates");
        for (std::size_t i = 0; i < c.notes.size(); ++i)
            require(((chords[static_cast<std::size_t>(c.notes[i].startStep)] >> (c.notes[i].pitch % 12)) & 1u) != 0, "every pitch is a tone of its Song chord");
    }
    {   // Refusals change nothing.
        PianoRollPattern p; p.add(50, 0, 1); const auto before = p;
        require(insertShapeMelody(p, 60, {8, 1, 60}).status == SeedMelodyStatus::outOfBounds && samePianoRollPattern(p, before), "past the loop is refused");
        require(insertShapeMelody(p, 0, {8, 1, 60, ShapeContour::arch, SeedMelodyPitches::projectScale}).status == SeedMelodyStatus::noScale, "no scale is refused");
        for (const ShapeMelodySettings bad : {ShapeMelodySettings{0, 1, 60}, ShapeMelodySettings{65, 1, 60}, ShapeMelodySettings{8, 0, 60},
                                              ShapeMelodySettings{8, 9, 60}, ShapeMelodySettings{8, 1, 127 - seedMelodySpan + 1},
                                              ShapeMelodySettings{8, 1, 60, static_cast<ShapeContour>(5)}})
            require(insertShapeMelody(p, 0, bad).status == SeedMelodyStatus::invalidInput && samePianoRollPattern(p, before), "invalid settings are refused");
        PianoRollPattern full; full.loopSteps = 256;
        for (std::size_t i = 0; i + 4 < PianoRollPattern::maxNotes; ++i) full.add(30 + static_cast<int>(i % 12), static_cast<double>(i / 12) * 0.25, 0.25);
        const auto fullBefore = full;
        require(insertShapeMelody(full, 0, {16, 2, 60}).status == SeedMelodyStatus::capacityExceeded && samePianoRollPattern(full, fullBefore),
                "the clip note limit is refused before anything changes");
    }
    std::cout << "PASS: shape melody" << std::endl;
}
