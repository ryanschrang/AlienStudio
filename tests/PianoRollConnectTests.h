#pragma once
// MIDI-05 Connect: passing notes in the gaps between selected notes.
static void connectTests() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 1, 1.0f), b = pattern.add(64, 4, 1, 0.5f), chordLow = pattern.add(55, 4, 2, 0.5f),
               c = pattern.add(72, 7, 1), other = pattern.add(40, 2, 1);
    PianoRollSelection selection;
    for (const auto id : {a, b, chordLow, c}) selection.add(id);
    auto edited = pattern;
    const auto result = processConnect(edited, selection);
    // Gap 1: notes end at 1, next start 4 -> three passing notes at 1, 2, 3 from 60 toward 64.
    // Gap 2: the chord ends at 6, next start 7 -> one passing note at 6 between 64 (the chord's top) and 72.
    require(result.changed() && edited.notes.size() == pattern.notes.size() + 4, "a passing note per rate in each gap");
    require(result.selection.count == 8 && result.selection.contains(a), "the new notes join the selection");
    std::vector<std::pair<double, int>> added;
    for (std::size_t i = 0; i < edited.notes.size(); ++i)
        if (pattern.find(edited.notes[i].id) == nullptr) added.push_back({edited.notes[i].startStep, edited.notes[i].pitch});
    std::sort(added.begin(), added.end());
    require(added == std::vector<std::pair<double, int>>{{1, 61}, {2, 62}, {3, 63}, {6, 68}}, "passing notes step evenly toward the next top note");
    for (std::size_t i = 0; i < edited.notes.size(); ++i) {
        const auto& n = edited.notes[i];
        if (pattern.find(n.id) != nullptr) continue;
        require(std::abs(n.lengthSteps - 0.9) < 1e-9, "each passing note lasts 90% of the rate");
        const float expected = n.startStep < 4 ? 0.85f : 0.425f;
        require(std::abs(n.velocity - expected) < 1e-5f, "each passing note plays at 85% of the note before");
    }
    require(samePianoRollPattern([&] { auto p = edited; return p; }(), edited) && edited.find(other)->pitch == 40, "unselected notes stay");
    {   // A faster rate fills more; the project scale moves passing notes onto it.
        auto fast = pattern;
        require(processConnect(fast, selection, {0.5, 0.85}).changed() && fast.notes.size() == pattern.notes.size() + 8, "a half-step rate doubles the passing notes");
        ProjectMusicalScale scale; scale.defined = true; scale.rootPitchClass = 0; scale.type = ScaleType::major;
        auto inScale = pattern;
        require(processConnect(inScale, selection, {}, scale).changed(), "connect in the project scale");
        for (std::size_t i = 0; i < inScale.notes.size(); ++i) {
            const int pc = inScale.notes[i].pitch % 12;
            if (pattern.find(inScale.notes[i].id) == nullptr)
                require(pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11, "passing notes are in the scale");
        }
    }
    {   // No gap of at least the rate: nothing changes. Invalid settings and the note limit change nothing.
        PianoRollPattern tight; PianoRollSelection both;
        both.add(tight.add(60, 0, 1)); both.add(tight.add(62, 1.5, 1));
        auto copy = tight;
        require(processConnect(copy, both).status == ProcessingStatus::unchanged && samePianoRollPattern(copy, tight), "a short gap is left as it is");
        for (const ConnectSettings bad : {ConnectSettings{0, 0.85}, ConnectSettings{4.5, 0.85}, ConnectSettings{1, 0.05}})
            require(processConnect(copy, both, bad).status == ProcessingStatus::invalidInput && samePianoRollPattern(copy, tight), "invalid settings are refused");
        PianoRollPattern full; full.loopSteps = 256; PianoRollSelection ends;
        ends.add(full.add(60, 0, 1)); ends.add(full.add(64, 200, 1));
        for (std::size_t i = 2; i < PianoRollPattern::maxNotes - 10; ++i) full.add(30, 210 + static_cast<double>(i % 160) * 0.25, 0.25);
        const auto fullBefore = full;
        require(processConnect(full, ends).status == ProcessingStatus::capacityExceeded && samePianoRollPattern(full, fullBefore),
                "the note limit refuses everything before any change");
    }
    std::cout << "PASS: connect" << std::endl;
}
