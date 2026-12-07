#pragma once
// MIDI-05 Recombine: selected notes trade pitches or velocities, keeping their timing.
static void recombineTests() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 1, 0.2f), b = pattern.add(62, 2, 1, 0.4f), c = pattern.add(64, 4, 2, 0.6f),
               d = pattern.add(67, 6, 0.5f, 0.8f), other = pattern.add(50, 1, 1, 0.5f);
    PianoRollSelection selection;
    for (const auto id : {d, b, a, c}) selection.add(id);   // selection order does not matter, time order does
    const auto pitches = [](const PianoRollPattern& p, std::initializer_list<std::uint32_t> ids) {
        std::vector<int> out; for (const auto id : ids) out.push_back(p.find(id)->pitch); return out;
    };
    const auto kept = [&](const PianoRollPattern& edited) {
        for (const auto id : {a, b, c, d, other}) {
            const auto* x = pattern.find(id); const auto* y = edited.find(id);
            if (!y || x->startStep != y->startStep || x->lengthSteps != y->lengthSteps || x->probability != y->probability) return false;
        }
        return edited.find(other)->pitch == 50 && edited.find(other)->velocity == pattern.find(other)->velocity && edited.notes.size() == pattern.notes.size();
    };
    auto rotated = pattern;
    RecombineSettings rotate{RecombineMode::rotatePitches, 1, 1};
    require(processRecombine(rotated, selection, rotate).changed() && kept(rotated), "rotate keeps timing, lengths and unselected notes");
    require(pitches(rotated, {a, b, c, d}) == std::vector<int>{67, 60, 62, 64}, "rotate by one moves each pitch to the next note");
    require(rotated.find(a)->velocity == pattern.find(a)->velocity, "rotating pitches keeps velocities");
    rotated = pattern; rotate.rotate = 5;
    require(processRecombine(rotated, selection, rotate).changed() && pitches(rotated, {a, b, c, d}) == std::vector<int>{67, 60, 62, 64},
            "rotation wraps around the number of notes");
    rotated = pattern; rotate.rotate = 4;
    require(processRecombine(rotated, selection, rotate).status == ProcessingStatus::unchanged, "a full turn changes nothing");
    auto first = pattern, second = pattern;
    RecombineSettings shuffle{RecombineMode::shufflePitches, 1, 7};
    require(processRecombine(first, selection, shuffle).changed() == processRecombine(second, selection, shuffle).changed()
            && samePianoRollPattern(first, second), "the same seed gives the same shuffle");
    auto sorted = pitches(first, {a, b, c, d}); std::sort(sorted.begin(), sorted.end());
    require(sorted == std::vector<int>{60, 62, 64, 67} && kept(first), "a shuffle only rearranges the selected pitches");
    bool differs = false;
    for (std::uint32_t seed = 1; seed <= 20 && !differs; ++seed) {
        auto other1 = pattern; shuffle.seed = seed;
        processRecombine(other1, selection, shuffle);
        differs = !samePianoRollPattern(other1, first);
    }
    require(differs, "different seeds give different shuffles");
    auto velocities = pattern;
    RecombineSettings velocityShuffle{RecombineMode::shuffleVelocities, 1, 3};
    require(processRecombine(velocities, selection, velocityShuffle).changed() && kept(velocities), "a velocity shuffle keeps timing");
    std::vector<float> v; for (const auto id : {a, b, c, d}) v.push_back(velocities.find(id)->velocity);
    std::sort(v.begin(), v.end());
    require(pitches(velocities, {a, b, c, d}) == std::vector<int>{60, 62, 64, 67} && v == std::vector<float>{0.2f, 0.4f, 0.6f, 0.8f},
            "a velocity shuffle keeps pitches and only rearranges velocities");
    PianoRollSelection one; one.add(a);
    auto unchanged = pattern;
    require(processRecombine(unchanged, one).status == ProcessingStatus::unchanged && samePianoRollPattern(unchanged, pattern),
            "one selected note has nothing to trade with");
    PianoRollPattern same; PianoRollSelection both; both.add(same.add(60, 0, 1)); both.add(same.add(60, 4, 1));
    auto sameCopy = same;
    require(processRecombine(sameCopy, both).status == ProcessingStatus::unchanged, "equal pitches shuffle to no change");
    for (const auto bad : {RecombineSettings{RecombineMode::rotatePitches, 0, 1}, RecombineSettings{RecombineMode::rotatePitches, 64, 1},
                           RecombineSettings{static_cast<RecombineMode>(3), 1, 1}}) {
        auto copy = pattern;
        require(processRecombine(copy, selection, bad).status == ProcessingStatus::invalidInput && samePianoRollPattern(copy, pattern),
                "out-of-range recombine settings are refused without changes");
    }
    std::cout << "PASS: recombine" << std::endl;
}
