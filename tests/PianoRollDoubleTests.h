#pragma once
// MIDI-05 Double: a copy of each selected note at an interval, at a share of its velocity.
static void doubleTests() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 2, 1.0f, 0.5f), b = pattern.add(64, 4, 3, 0.5f), lone = pattern.add(40, 8, 1);
    PianoRollSelection selection; selection.add(a); selection.add(b);
    const auto at = [](const PianoRollPattern& p, int pitch, double start) -> const PianoRollNote* {
        for (std::size_t i = 0; i < p.notes.size(); ++i) if (p.notes[i].pitch == pitch && p.notes[i].startStep == start) return &p.notes[i];
        return nullptr;
    };
    auto edited = pattern;
    const auto result = processDouble(edited, selection, {12, 0.8});
    require(result.changed() && edited.notes.size() == 5, "each selected note gains one copy");
    const auto* upA = at(edited, 72, 0); const auto* upB = at(edited, 76, 4);
    require(upA != nullptr && upB != nullptr && upA->lengthSteps == 2 && upB->lengthSteps == 3 && upA->probability == 0.5f,
            "copies sit an octave up with the same start, length and chance");
    require(std::abs(upA->velocity - 0.8f) < 1e-6f && std::abs(upB->velocity - 0.4f) < 1e-6f, "copies take Velocity of the note's velocity");
    require(result.selection.count == 2 && result.selection.contains(a) && result.selection.contains(b), "the selection stays on the originals");
    require(at(edited, 52, 8) == nullptr && edited.find(lone)->pitch == 40, "unselected notes are not doubled");
    require(processDouble(edited, selection, {12, 0.8}).status == ProcessingStatus::unchanged && edited.notes.size() == 5,
            "doubling again adds nothing where the copies already are");
    edited = pattern;
    require(processDouble(edited, selection, {-7, 1}).changed() && at(edited, 53, 0) != nullptr && at(edited, 57, 4) != nullptr,
            "a negative interval doubles below");
    // Refusals change nothing.
    edited = pattern;
    PianoRollPattern high; const auto top = high.add(120, 0, 1); PianoRollSelection topOnly; topOnly.add(top);
    const auto highBefore = high;
    require(processDouble(high, topOnly, {12, 0.8}).status == ProcessingStatus::invalidInput && samePianoRollPattern(high, highBefore),
            "a copy above 127 refuses the edit");
    require(processDouble(edited, selection, {0, 0.8}).status == ProcessingStatus::invalidInput
            && processDouble(edited, selection, {25, 0.8}).status == ProcessingStatus::invalidInput
            && processDouble(edited, selection, {12, 0}).status == ProcessingStatus::invalidInput
            && samePianoRollPattern(edited, pattern), "zero or out-of-range settings are refused");
    require(processDouble(edited, PianoRollSelection{}, {12, 0.8}).status == ProcessingStatus::unchanged, "no selection changes nothing");
    PianoRollPattern full; PianoRollSelection fullSelection;
    for (std::size_t i = 0; i < PianoRollPattern::maxNotes; ++i) {
        const auto id = full.add(36 + static_cast<int>(i % 64), static_cast<double>(i / 64), 0.5);
        if (i < 2) fullSelection.add(id);
    }
    require(full.notes.size() == PianoRollPattern::maxNotes, "the fixture clip is full");
    const auto fullBefore = full;
    require(processDouble(full, fullSelection, {-12, 0.8}).status == ProcessingStatus::capacityExceeded && samePianoRollPattern(full, fullBefore),
            "a full clip refuses the edit");
    std::cout << "PASS: double" << std::endl;
}
