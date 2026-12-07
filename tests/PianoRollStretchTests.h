#pragma once
// MIDI-05 Stretch: selected notes' timing and lengths scale from the first selected start.
static void stretchTests() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 1, 1, 0.4f), b = pattern.add(62, 3, 1), c = pattern.add(64, 5, 2), lone = pattern.add(48, 2, 1);
    PianoRollSelection selection; selection.add(a); selection.add(b); selection.add(c);
    auto edited = pattern;
    const auto result = processStretch(edited, selection, {2});
    require(result.changed() && result.selection.count == 3, "stretch changes the notes and keeps them selected");
    require(edited.find(a)->startStep == 1 && edited.find(a)->lengthSteps == 2, "the first start stays and its length doubles");
    require(edited.find(b)->startStep == 5 && edited.find(b)->lengthSteps == 2 && edited.find(c)->startStep == 9
            && edited.find(c)->lengthSteps == 4, "distances from the first start and lengths double at 200%");
    require(edited.find(lone)->startStep == 2 && edited.find(lone)->lengthSteps == 1, "unselected notes are untouched");
    require(edited.find(a)->pitch == 60 && edited.find(a)->velocity == 0.4f && edited.notes.size() == pattern.notes.size(), "pitch, velocity and count are kept");
    edited = pattern;
    require(processStretch(edited, selection, {0.5}).changed() && edited.find(b)->startStep == 2 && edited.find(b)->lengthSteps == 0.5
            && edited.find(c)->startStep == 3 && edited.find(c)->lengthSteps == 1, "50% plays the passage at double time");
    require(processStretch(edited, selection, {2}).changed() && samePianoRollPattern(edited, pattern), "stretching back restores the notes");
    // A one-tick note keeps a tick when squeezed.
    PianoRollPattern tiny; const auto t = tiny.add(60, 0, PianoRollPattern::minLength); PianoRollSelection one; one.add(t);
    require(processStretch(tiny, one, {0.25}).status == ProcessingStatus::unchanged && tiny.find(t)->lengthSteps >= PianoRollPattern::minLength,
            "a one-tick note cannot get shorter");
    // Refusals change nothing.
    edited = pattern;
    // The late note would start at 1 + 39 * 2 = 79 steps, past the 64-step clip.
    PianoRollPattern late = pattern; const auto tail = late.add(65, 40, 8); PianoRollSelection reach = selection; reach.add(tail);
    const auto lateBefore = late;
    require(processStretch(late, reach, {2}).status == ProcessingStatus::invalidInput && samePianoRollPattern(late, lateBefore),
            "notes stretched past the clip end refuse the edit");
    require(processStretch(edited, selection, {1}).status == ProcessingStatus::unchanged, "100% changes nothing");
    require(processStretch(edited, PianoRollSelection{}, {2}).status == ProcessingStatus::unchanged, "no selection changes nothing");
    require(processStretch(edited, selection, {0.2}).status == ProcessingStatus::invalidInput
            && processStretch(edited, selection, {5}).status == ProcessingStatus::invalidInput
            && processStretch(edited, selection, {std::nan("")}).status == ProcessingStatus::invalidInput
            && samePianoRollPattern(edited, pattern), "out-of-range amounts are refused");
    std::cout << "PASS: stretch" << std::endl;
}
