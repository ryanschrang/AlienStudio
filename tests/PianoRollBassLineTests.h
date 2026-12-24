#pragma once
#include "PianoRollBassLine.h"

// INTEL-01 Bass line: from the Song chord roots, on the style's cells, in range, keeping existing notes.
static void bassLineTests() {
    using namespace alien;
    const auto progression = [] { std::vector<int> roots(64, -1); for (int s = 0; s < 16; ++s) roots[static_cast<std::size_t>(s)] = s < 8 ? 0 : 7; return roots; };   // C then G
    const auto notesOf = [](const PianoRollPattern& p) { std::vector<std::pair<int, int>> v; for (std::size_t i = 0; i < p.notes.size(); ++i) v.push_back({static_cast<int>(p.notes[i].startStep), p.notes[i].pitch}); return v; };
    using Notes = std::vector<std::pair<int, int>>;
    {   // Quarter notes: the root on every beat, in the first octave at or above the lowest pitch.
        PianoRollPattern p; const auto roots = progression();
        const auto result = insertBassLine(p, 0, {16, 36, 100, BassStyle::quarterNotes}, &roots);
        require(result.changed() && result.selection.count == 4 && notesOf(p) == Notes{{0, 36}, {4, 36}, {8, 43}, {12, 43}}, "quarter notes play each chord's root on the beat");
        require(std::abs(p.notes[0].lengthSteps - 3.9) < 1e-9 && std::lround(p.notes[0].velocity * 127.0f) == 100, "a note lasts a beat less a gap, at the set velocity");
        PianoRollPattern again; insertBassLine(again, 0, {16, 36, 100, BassStyle::quarterNotes}, &roots);
        require(samePianoRollPattern(p, again), "the same chords and settings give the same notes");
    }
    {   // Root and fifth: the root on the first beat of each half bar's pair, the fifth on the third.
        PianoRollPattern p; const auto roots = progression();
        require(insertBassLine(p, 0, {16, 36, 100, BassStyle::rootAndFifth}, &roots).changed() && notesOf(p) == Notes{{0, 36}, {4, 43}, {8, 43}, {12, 50}}, "root and fifth alternate");
    }
    {   // Eighth notes: a note every second cell, the off-beat ones softer.
        PianoRollPattern p; const auto roots = progression();
        require(insertBassLine(p, 0, {16, 36, 100, BassStyle::eighthNotes}, &roots).changed() && p.notes.size() == 8, "eighth notes fill every second cell");
        require(std::abs(p.notes[0].lengthSteps - 1.9) < 1e-9 && std::lround(p.notes[0].velocity * 127.0f) == 100 && std::lround(p.notes[1].velocity * 127.0f) == 88, "and the ones off the beat are softer");
    }
    {   // The register: the root lands at or above the lowest pitch, whatever its class.
        require(bassRootPitch(0, 36) == 36 && bassRootPitch(7, 36) == 43 && bassRootPitch(11, 36) == 47 && bassRootPitch(0, 37) == 48 && bassRootPitch(4, 40) == 40, "the root takes the first octave at or above the lowest pitch");
        for (int lowest = 0; lowest <= bassLineHighestLowest; ++lowest)
            for (int root = 0; root < 12; ++root) {
                const int pitch = bassRootPitch(root, lowest);
                require(pitch >= lowest && pitch < lowest + 12 && pitch % 12 == root && pitch + 7 <= 127, "every root and its fifth fit");
            }
    }
    {   // A chord change ends the note; a cell with no chord is a rest.
        PianoRollPattern p; auto roots = progression(); for (int s = 6; s < 8; ++s) roots[static_cast<std::size_t>(s)] = 5;
        require(insertBassLine(p, 0, {16, 36, 100, BassStyle::quarterNotes}, &roots).changed() && std::abs(p.notes[1].lengthSteps - 1.9) < 1e-9 && p.notes.size() == 4, "a note ends where the chord changes");
        PianoRollPattern gap; auto holes = progression(); for (int s = 4; s < 8; ++s) holes[static_cast<std::size_t>(s)] = -1;
        require(insertBassLine(gap, 0, {16, 36, 100, BassStyle::quarterNotes}, &holes).changed() && notesOf(gap) == Notes{{0, 36}, {8, 43}, {12, 43}}, "a cell with no chord is a rest");
    }
    {   // After the cursor, keeping what is there.
        PianoRollPattern p; p.add(30, 1, 2, .4f); const auto roots = progression();
        const auto result = insertBassLine(p, 0, {16, 36, 100, BassStyle::quarterNotes}, &roots);
        require(result.changed() && p.notes.size() == 5 && result.selection.count == 4, "the notes already there are kept and the new ones selected");
        PianoRollPattern later; std::vector<int> all(64, 2);
        require(insertBassLine(later, 8, {8, 36, 100, BassStyle::quarterNotes}, &all).changed() && notesOf(later) == Notes{{8, 38}, {12, 38}}, "notes start at the cursor");
    }
    {   // Refusals leave the clip as it was.
        PianoRollPattern p; p.add(30, 1, 2, .4f); const auto before = p; const auto roots = progression();
        const std::vector<int> none(64, -1);
        const auto refused = [&](const BassLineSettings& s, double start, const std::vector<int>* chords, BassLineStatus status) {
            const auto result = insertBassLine(p, start, s, chords);
            return result.status == status && samePianoRollPattern(p, before);
        };
        require(refused({16, 36, 100}, 0, &none, BassLineStatus::noChords) && refused({16, 36, 100}, 0, nullptr, BassLineStatus::noChords), "no Song chords is refused");
        require(refused({16, 36, 100}, 60, &roots, BassLineStatus::outOfBounds), "a bass line that does not fit after the cursor is refused");
        require(refused({0, 36, 100}, 0, &roots, BassLineStatus::invalidInput) && refused({65, 36, 100}, 0, &roots, BassLineStatus::invalidInput)
                && refused({16, -1, 100}, 0, &roots, BassLineStatus::invalidInput) && refused({16, bassLineHighestLowest + 1, 100}, 0, &roots, BassLineStatus::invalidInput)
                && refused({16, 36, 0}, 0, &roots, BassLineStatus::invalidInput) && refused({16, 36, 128}, 0, &roots, BassLineStatus::invalidInput)
                && refused({16, 36, 100}, std::nan(""), &roots, BassLineStatus::invalidInput) && refused({16, 36, 100}, -1, &roots, BassLineStatus::invalidInput), "bad settings are refused");
        std::vector<int> bad(64, 99);
        require(refused({16, 36, 100}, 0, &bad, BassLineStatus::noChords), "roots outside 0 to 11 count as no chord");
    }
    {   // Walking: root on the chord's first beat, then fifth and octave, and a semitone step into the next chord's root.
        PianoRollPattern p; const auto roots = progression();
        require(insertBassLine(p, 0, {16, 36, 100, BassStyle::walking}, &roots).changed()
                && notesOf(p) == Notes{{0, 36}, {4, 42}, {8, 43}, {12, 50}}, "a walking line starts each chord on its root and steps into the next");
        // C for a whole bar, then G: the last beat before the change approaches G (43) from below.
        std::vector<int> bars(32, 0); for (int s = 16; s < 32; ++s) bars[static_cast<std::size_t>(s)] = 7;
        PianoRollPattern walk;
        require(insertBassLine(walk, 0, {32, 36, 100, BassStyle::walking}, &bars).changed()
                && notesOf(walk) == Notes{{0, 36}, {4, 43}, {8, 48}, {12, 42}, {16, 43}, {20, 50}, {24, 55}, {28, 50}}, "root, fifth, octave, approach");
        // Where the step below would leave the register, it approaches from above.
        std::vector<int> down(16, 7); for (int s = 8; s < 16; ++s) down[static_cast<std::size_t>(s)] = 0;
        PianoRollPattern above;
        require(insertBassLine(above, 0, {16, 36, 100, BassStyle::walking}, &down).changed() && above.notes[1].pitch == 37, "approach from above at the bottom");
    }
    {   // Fills: the last beat before a chord change is two eighth notes, the fifth and then a step into the next root.
        std::vector<int> bars(32, 0); for (int s = 16; s < 32; ++s) bars[static_cast<std::size_t>(s)] = 7;
        BassLineSettings settings{32, 36, 100, BassStyle::quarterNotes}; settings.fills = true;
        PianoRollPattern p;
        require(insertBassLine(p, 0, settings, &bars).changed() && notesOf(p) == Notes{{0, 36}, {4, 36}, {8, 36}, {12, 43}, {14, 42}, {16, 43}, {20, 43}, {24, 43}, {28, 43}},
                "a fill leads into the new chord, and only there");
        require(std::abs(p.notes[3].lengthSteps - 1.9) < 1e-9 && std::abs(p.notes[4].lengthSteps - 1.9) < 1e-9, "the fill is two eighths");
        std::vector<int> oneChord(32, 0); PianoRollPattern none; settings.style = BassStyle::eighthNotes;
        PianoRollPattern plain; insertBassLine(plain, 0, {32, 36, 100, BassStyle::eighthNotes}, &oneChord);
        require(insertBassLine(none, 0, settings, &oneChord).changed() && samePianoRollPattern(none, plain), "no chord change, no fill");
    }
    std::cout << "PASS: bass line" << std::endl;
}
