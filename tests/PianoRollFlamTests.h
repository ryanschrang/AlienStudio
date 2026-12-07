#pragma once
// MIDI-05 Flam: a grace note just before each selected note.
static void flamTests() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 2, 1, 1.0f), b = pattern.add(64, 2, 1, 0.5f), c = pattern.add(67, 0, 1),
               d = pattern.add(72, 8, 1), other = pattern.add(50, 12, 1);
    PianoRollSelection selection;
    for (const auto id : {a, b, c, d}) selection.add(id);
    auto edited = pattern;
    const auto result = processFlam(edited, selection, {0.25, 0.5, 0});
    require(result.changed() && edited.notes.size() == pattern.notes.size() + 3, "a grace note for each selected note with room before it");
    require(result.selection.count == 4 && result.selection.contains(a) && result.selection.contains(d), "the selection stays on the original notes");
    for (const auto id : {a, b, c, d, other}) {
        const auto* before = pattern.find(id); const auto* after = edited.find(id);
        require(after && after->startStep == before->startStep && after->lengthSteps == before->lengthSteps
                && after->pitch == before->pitch && after->velocity == before->velocity, "the original notes are kept as they were");
    }
    int graces = 0;
    for (std::size_t i = 0; i < edited.notes.size(); ++i) {
        const auto& n = edited.notes[i];
        if (pattern.find(n.id) != nullptr) continue;
        ++graces;
        require(n.lengthSteps == 0.25 && (n.startStep == 1.75 || n.startStep == 7.75), "a grace note ends where its note starts");
        if (n.startStep == 7.75) require(n.pitch == 72 && std::abs(n.velocity - 0.4f) < 1e-6f, "a grace note at the note's pitch and half its velocity");
        if (n.pitch == 64) require(std::abs(n.velocity - 0.25f) < 1e-6f, "each grace note scales its own note's velocity");
    }
    require(graces == 3, "a note at the clip start gets no grace note and nothing else is added");
    edited = pattern;
    require(processFlam(edited, selection, {1.0 / 240.0, 1, -2}).changed(), "a one-tick grace note a whole step below is allowed");
    bool below = false;
    for (std::size_t i = 0; i < edited.notes.size(); ++i)
        if (pattern.find(edited.notes[i].id) == nullptr && edited.notes[i].pitch == 70) below = std::abs(edited.notes[i].startStep - (8 - 1.0 / 240.0)) < 1e-9;
    require(below, "the grace note takes the pitch offset and one-tick lead");
    PianoRollSelection first; first.add(c);
    auto unchanged = pattern;
    require(processFlam(unchanged, first).status == ProcessingStatus::unchanged && samePianoRollPattern(unchanged, pattern),
            "a note at the clip start alone changes nothing");
    PianoRollPattern high; const auto top = high.add(127, 4, 1);
    PianoRollSelection topOnly; topOnly.add(top);
    auto refused = high;
    require(processFlam(refused, topOnly, {0.125, 0.6, 1}).status == ProcessingStatus::invalidInput && samePianoRollPattern(refused, high),
            "a grace pitch above MIDI range refuses the whole operation");
    for (const FlamSettings bad : {FlamSettings{0, 0.6, 0}, FlamSettings{2.5, 0.6, 0}, FlamSettings{0.125, 0.01, 0},
                                   FlamSettings{0.125, 0.6, 13}, FlamSettings{std::numeric_limits<double>::quiet_NaN(), 0.6, 0}}) {
        auto copy = pattern;
        require(processFlam(copy, selection, bad).status == ProcessingStatus::invalidInput && samePianoRollPattern(copy, pattern),
                "out-of-range flam settings are refused without changes");
    }
    PianoRollPattern full; PianoRollSelection all;
    full.loopSteps = 256;
    for (std::size_t i = 0; i < PianoRollPattern::maxNotes; ++i) {
        const auto id = full.add(60 + static_cast<int>(i % 12), 1 + static_cast<double>(i / 12) * 0.25, 0.25);
        if (i < 4) all.add(id);
    }
    auto copy = full;
    require(processFlam(copy, all).status == ProcessingStatus::capacityExceeded && samePianoRollPattern(copy, full),
            "a full clip refuses the grace notes before anything changes");
    std::cout << "PASS: flam" << std::endl;
}
