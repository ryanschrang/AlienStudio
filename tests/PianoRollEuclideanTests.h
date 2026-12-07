#pragma once
#include "PianoRollEuclidean.h"

static void euclideanTests() {
    {   // INTEL-01: Song chord tones. Four hits on every cell of four steps from pitch 62 (D); C major under steps 0-1,
        // G major under 2-3: D is not in C major, so it moves to C (ties go down); D is in G major, so it stays.
        PianoRollPattern chords;
        std::vector<std::uint16_t> classes(static_cast<std::size_t>(chords.loopSteps), 0);
        classes[0] = classes[1] = static_cast<std::uint16_t>((1u << 0) | (1u << 4) | (1u << 7));
        classes[2] = classes[3] = static_cast<std::uint16_t>((1u << 7) | (1u << 11) | (1u << 2));
        require(insertEuclidean(chords, 0, {4, 4, 0, 62, false}, {}, &classes).changed() && chords.notes.size() == 4
                && chords.notes[0].pitch == 60 && chords.notes[1].pitch == 60 && chords.notes[2].pitch == 62 && chords.notes[3].pitch == 62,
                "each hit takes the nearest tone of the Song chord at its step");
        require(euclideanNearestIn(62, 0) == 62, "where there is no chord, a hit keeps its pitch");
    }
    using namespace alien;
    for (int steps = 1; steps <= 64; ++steps) for (int hits = 0; hits <= steps; ++hits) {
        for (int rotation : {0, steps / 2, steps - 1}) {
            PianoRollPattern pattern; pattern.loopSteps = 64;
            const auto result = insertEuclidean(pattern, 0, {steps, hits, rotation, 60, false});
            require(pattern.valid() && pattern.notes.size() == static_cast<std::size_t>(hits), "Euclidean hit count matches every valid steps/hits combination");
            require(result.changed() == (hits != 0) && result.selection.count == pattern.notes.size(), "generated notes are the entire returned selection");
            int minGap = 65, maxGap = 0;
            for (std::size_t i = 0; i < pattern.notes.size(); ++i) {
                const auto& note = pattern.notes[i];
                const int cell = static_cast<int>(note.startStep);
                require(note.pitch == 60 && note.lengthSteps == .5 && note.probability == 1.f && result.selection.contains(note.id), "Euclidean gates, chance and identities are valid");
                const int original = (cell - rotation + steps) % steps;
                require((original * hits) % steps < hits, "positive rotation shifts the rhythm right");
                const int next = static_cast<int>(pattern.notes[(i + 1) % pattern.notes.size()].startStep) + (i + 1 == pattern.notes.size() ? steps : 0);
                const int gap = next - cell; minGap = std::min(minGap, gap); maxGap = std::max(maxGap, gap);
            }
            require(!hits || maxGap - minGap <= 1, "cyclic hit gaps differ by at most one step");
        }
    }
    PianoRollPattern pattern;
    const auto old = pattern.add(42, 2, 3, .4f); const auto original = pattern;
    auto result = insertEuclidean(pattern, 4.25, {8, 3, 0, 61, false});
    require(result.changed() && pattern.notes.size() == 4 && pattern.notes[1].startStep == 4.25
        && pattern.notes[2].startStep == 7.25 && pattern.notes[3].startStep == 10.25, "3/8 rhythm inserts at fractional cursor with known positions");
    require(sameNote(*pattern.find(old), *original.find(old)), "Euclidean insertion preserves existing notes");
    auto duplicate = original; insertEuclidean(duplicate, 4.25, {8, 3, 0, 61, false});
    require(samePianoRollPattern(pattern, duplicate), "same inputs reproduce pitches, timing and IDs without a seed");
    for (int root = 0; root < 12; ++root) for (int mode = 0; mode < 10; ++mode) for (int pitch : {0, 1, 61, 126, 127}) {
        PianoRollPattern generated;
        const ProjectMusicalScale context{true, root, static_cast<ScaleType>(mode)};
        require(insertEuclidean(generated, 0, {8, 1, 0, pitch, true}, context).changed(), "all project scale contexts generate");
        require(isPitchInScale(generated.notes[0].pitch, {root, context.type}), "project following keeps generated pitches in scale at MIDI edges");
    }
    PianoRollPattern chromatic;
    insertEuclidean(chromatic, 0, {8, 1, 0, 61, true});
    require(chromatic.notes[0].pitch == 61, "undefined project context preserves chromatic pitch");
    PianoRollPattern local;
    insertEuclidean(local, 0, {8, 1, 0, 61, false}, {true, 0, ScaleType::major});
    require(local.notes[0].pitch == 61, "disabled project follow does not snap");
    const auto third = EuclideanScaleDegree{3, 4};
    require(euclideanDegreePitch({true, 0, ScaleType::major}, third) == 64
        && euclideanDegreePitch({true, 0, ScaleType::naturalMinor}, third) == 63
        && euclideanDegreePitch({true, 2, ScaleType::major}, third) == 66,
        "scale degree follows both project tonic and scale");
    require(euclideanDegreePitch({true, 11, ScaleType::blues}, {4, 4}) == 77,
        "degree octave follows the tonic across the next C");
    require(euclideanDegreePitch({true, 7, ScaleType::major}, {1, 9}) == 127
        && !euclideanDegreePitch({true, 8, ScaleType::major}, {1, 9}),
        "degree pitch accepts 127 and refuses notes outside MIDI range");
    auto degreePattern = original;
    const EuclideanSettings degreeSettings{8, 1, 0, 60, false, third};
    require(insertEuclidean(degreePattern, 0, degreeSettings).status == EuclideanStatus::invalidScaleDegree
        && samePianoRollPattern(degreePattern, original), "undefined project scale refuses before editing");
    const auto degreeResult = insertEuclidean(degreePattern, 0, degreeSettings, {true, 2, ScaleType::minorPentatonic});
    require(degreeResult.changed() && degreePattern.find(degreeResult.selection.ids[0])->pitch == 67,
        "pentatonic degree resolves through the generator");
    for (auto bad : {EuclideanSettings{0, 0}, EuclideanSettings{65, 1}, EuclideanSettings{8, -1}, EuclideanSettings{8, 9},
                     EuclideanSettings{8, 3, -1}, EuclideanSettings{8, 3, 8}, EuclideanSettings{8, 3, 0, -1}, EuclideanSettings{8, 3, 0, 128}}) {
        auto unchanged = original;
        require(insertEuclidean(unchanged, 0, bad).status == EuclideanStatus::invalidInput && samePianoRollPattern(unchanged, original), "invalid settings refuse atomically");
    }
    for (double bad : {-1., std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        auto unchanged = original;
        require(!insertEuclidean(unchanged, bad, {}).changed() && samePianoRollPattern(unchanged, original), "invalid cursor refuses atomically");
    }
    auto unchanged = original;
    require(insertEuclidean(unchanged, original.loopSteps - 7, {8, 1}).status == EuclideanStatus::outOfBounds
        && samePianoRollPattern(unchanged, original), "entire cycle must fit, even with few hits");
    require(insertEuclidean(unchanged, 0, {8, 0}).status == EuclideanStatus::unchanged && samePianoRollPattern(unchanged, original), "zero hits is a no-op");
    require(insertEuclidean(unchanged, 0, {8, 1, 0, 60, true}, {true, 12, ScaleType::major}).status == EuclideanStatus::invalidInput, "invalid project context refuses when following");
    PianoRollPattern full;
    for (std::size_t i = 0; i < full.maxNotes; ++i) require(full.add(60, 0, 1) != 0, "fill generator capacity fixture");
    const auto before = full;
    require(insertEuclidean(full, 0, {8, 3}).status == EuclideanStatus::capacityExceeded && samePianoRollPattern(full, before), "capacity refusal never leaves partial notes");
}
