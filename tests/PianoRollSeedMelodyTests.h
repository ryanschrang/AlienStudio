#pragma once
#include "PianoRollSeedMelody.h"
#include <set>

// MIDI-05 Seed melody: repeatable from its seed, on the allowed pitches, in range, keeping existing notes.
static void seedMelodyTests() {
    using namespace alien;
    auto pitchesOf = [](const PianoRollPattern& p) { std::vector<int> v; for (std::size_t i = 0; i < p.notes.size(); ++i) v.push_back(p.notes[i].pitch); return v; };
    {   // The same seed gives the same melody; another seed a different one.
        PianoRollPattern a, b, c;
        require(insertSeedMelody(a, 0, {16, 60, 60, 7}).changed() && insertSeedMelody(b, 0, {16, 60, 60, 7}).changed()
                && insertSeedMelody(c, 0, {16, 60, 60, 8}).changed(), "seed melodies generate");
        require(samePianoRollPattern(a, b), "the same seed gives the same melody");
        require(!samePianoRollPattern(a, c), "another seed gives another melody");
    }
    {   // Every note: in range, on a cell, inside the steps, not overlapping the next, accented on the beat.
        for (std::uint32_t seed = 1; seed <= 40; ++seed) {
            PianoRollPattern p;
            const auto result = insertSeedMelody(p, 2, {32, 70, 55, seed});
            require(result.changed() && p.valid() && p.notes.size() >= 1 && result.selection.count == p.notes.size(), "a melody is generated and selected");
            bool first = false;
            for (std::size_t i = 0; i < p.notes.size(); ++i) {
                const auto& n = p.notes[i];
                require(n.pitch >= 55 && n.pitch <= 55 + seedMelodySpan, "pitches stay within an octave and a fifth of the lowest");
                require(n.startStep >= 2 && n.startStep < 34 && n.startStep == std::floor(n.startStep), "notes start on sixteenth cells after the cursor");
                require(n.lengthSteps > 0.8 && n.lengthSteps <= 3.9 + 1e-9 && n.startStep + n.lengthSteps <= 34 + 1e-9, "lengths run to the next note, at most four cells");
                first = first || n.startStep == 2;
                const int cell = static_cast<int>(n.startStep) - 2;
                const int velocity = static_cast<int>(std::lround(n.velocity * 127.0f));
                require(cell % 4 == 0 ? velocity >= 102 : velocity <= 98, "notes on a beat are accented");
            }
            require(first, "the melody starts at the cursor");
        }
    }
    {   // Density shapes how many notes there are.
        PianoRollPattern sparse, busy, full;
        insertSeedMelody(sparse, 0, {64, 15, 60, 3}); insertSeedMelody(busy, 0, {64, 85, 60, 3}); insertSeedMelody(full, 0, {64, 100, 60, 3});
        require(sparse.notes.size() < busy.notes.size() && full.notes.size() == 64, "density sets how many cells start a note (100% fills every cell)");
        std::set<int> distinct; for (int p : pitchesOf(full)) distinct.insert(p);
        int bigLeaps = 0;
        for (std::size_t i = 1; i < full.notes.size(); ++i) bigLeaps += std::abs(full.notes[i].pitch - full.notes[i - 1].pitch) > 7 ? 1 : 0;
        require(distinct.size() >= 5 && bigLeaps <= 8, "the melody moves around, mostly in small steps");
    }
    {   // Project scale: D dorian has no C#, F# or G#; every pitch is in the scale.
        ProjectMusicalScale dorian{true, 2, ScaleType::dorian};
        const auto classes = seedMelodyScaleClasses(dorian);
        PianoRollPattern p;
        require(insertSeedMelody(p, 0, {64, 90, 50, 11, SeedMelodyPitches::projectScale}, dorian).changed(), "scale melody generates");
        for (int pitch : pitchesOf(p)) require(((classes >> (pitch % 12)) & 1u) != 0, "every pitch is in the project scale");
        PianoRollPattern none;
        require(insertSeedMelody(none, 0, {16, 60, 60, 1, SeedMelodyPitches::projectScale}).status == SeedMelodyStatus::noScale && none.notes.size() == 0,
                "without a project scale the scale melody is refused");
    }
    {   // INTEL-01 Song chords: C major over the first eight steps, A minor over the next eight, nothing after.
        PianoRollPattern p;
        std::vector<std::uint16_t> chords(static_cast<std::size_t>(p.loopSteps), 0);
        for (int s = 0; s < 8; ++s) chords[static_cast<std::size_t>(s)] = static_cast<std::uint16_t>((1u << 0) | (1u << 4) | (1u << 7));
        for (int s = 8; s < 16; ++s) chords[static_cast<std::size_t>(s)] = static_cast<std::uint16_t>((1u << 9) | (1u << 0) | (1u << 4));
        require(insertSeedMelody(p, 0, {24, 100, 60, 5, SeedMelodyPitches::songChords}, {}, &chords).changed() && p.notes.size() == 24, "chord melody generates");
        for (std::size_t i = 0; i < p.notes.size(); ++i) {
            const auto& n = p.notes[i];
            const int pc = n.pitch % 12;
            if (n.startStep < 8) require(pc == 0 || pc == 4 || pc == 7, "notes under C major are its tones");
            else if (n.startStep < 16) require(pc == 9 || pc == 0 || pc == 4, "notes under A minor are its tones");
        }
    }
    {   // Refusals keep the clip as it was.
        PianoRollPattern p; p.add(40, 0, 1, .5f); const auto before = p;
        require(insertSeedMelody(p, 0, {16, 0, 60, 1}).status == SeedMelodyStatus::unchanged && samePianoRollPattern(p, before), "zero density adds nothing");
        require(insertSeedMelody(p, p.loopSteps - 4, {16, 50, 60, 1}).status == SeedMelodyStatus::outOfBounds && samePianoRollPattern(p, before), "a melody past the loop is refused");
        require(insertSeedMelody(p, 0, {16, 50, 120, 1}).status == SeedMelodyStatus::invalidInput && samePianoRollPattern(p, before), "a lowest pitch with no room above is refused");
        PianoRollPattern crowded;
        for (std::size_t i = 0; i < PianoRollPattern::maxNotes - 3; ++i) crowded.add(20 + static_cast<int>(i % 80), static_cast<double>(i % 60), .25, .5f);
        const auto full = crowded;
        require(insertSeedMelody(crowded, 0, {16, 100, 60, 1}).status == SeedMelodyStatus::capacityExceeded && samePianoRollPattern(crowded, full),
                "a melody past the clip note limit is refused whole");
        require(insertSeedMelody(p, 4, {8, 100, 60, 1}).changed() && p.notes.size() == 9 && p.notes[0].pitch == 40, "a melody keeps the notes already there");
    }
    std::cout << "PASS: seed melody" << std::endl;
}
