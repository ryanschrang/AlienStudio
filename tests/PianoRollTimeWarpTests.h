#pragma once
// MIDI-05 Time warp: selected notes' starts and ends move along a curve between the first start and the last end.
static void timeWarpTests() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 4), b = pattern.add(62, 4, 4), c = pattern.add(64, 8, 4), d = pattern.add(65, 12, 4),
               chord = pattern.add(67, 4, 2), lone = pattern.add(48, 6, 1);
    PianoRollSelection selection;
    for (const auto id : {a, b, c, d, chord}) selection.add(id);
    auto edited = pattern;
    // Amount 0.5 squares each fraction of the span (0..16 steps): the notes bunch at the start and spread out.
    auto result = processTimeWarp(edited, selection, {0.5});
    require(result.changed() && result.selection.count == 5, "time warp changes the notes and keeps them selected");
    require(edited.find(a)->startStep == 0 && edited.find(a)->lengthSteps == 1, "the first start stays and its end moves in");
    require(edited.find(b)->startStep == 1 && edited.find(b)->lengthSteps == 3, "the second note starts at a sixteenth of the span");
    require(edited.find(c)->startStep == 4 && edited.find(c)->lengthSteps == 5, "the third note starts a quarter of the way in");
    require(edited.find(d)->startStep == 9 && edited.find(d)->startStep + edited.find(d)->lengthSteps == 16, "the last end stays put");
    require(edited.find(chord)->startStep == edited.find(b)->startStep, "notes sharing a start still share it");
    require(edited.find(lone)->startStep == 6 && edited.find(lone)->lengthSteps == 1, "unselected notes are untouched");
    require(edited.find(a)->pitch == 60 && edited.notes.size() == pattern.notes.size(), "pitches and the note count are kept");
    // A negative amount speeds up: the notes spread at the start and bunch toward the end.
    edited = pattern;
    require(processTimeWarp(edited, selection, {-0.5}).changed() && edited.find(b)->startStep == 8
            && edited.find(a)->lengthSteps == 8, "a negative amount takes square roots: the second note starts halfway");
    require(edited.find(c)->startStep > edited.find(b)->startStep && edited.find(d)->startStep > edited.find(c)->startStep
            && edited.find(d)->startStep + edited.find(d)->lengthSteps == 16, "the order and the last end are kept");
    // A short note near the end keeps at least one tick and stays inside the clip.
    PianoRollPattern tail; const auto head = tail.add(60, 0, 1), tiny = tail.add(62, 15.99, PianoRollPattern::minLength);
    PianoRollSelection both; both.add(head); both.add(tiny);
    require(processTimeWarp(tail, both, {1}).changed() && tail.find(tiny)->lengthSteps >= PianoRollPattern::minLength
            && tail.find(tiny)->startStep + tail.find(tiny)->lengthSteps <= tail.loopSteps + 1e-9, "a short last note keeps a tick");
    // Refusals and no-ops change nothing.
    edited = pattern;
    require(processTimeWarp(edited, selection, {0}).status == ProcessingStatus::unchanged && samePianoRollPattern(edited, pattern),
            "amount zero changes nothing");
    PianoRollSelection one; one.add(b);
    require(processTimeWarp(edited, one, {0.5}).status == ProcessingStatus::unchanged, "one note alone has nowhere to move");
    require(processTimeWarp(edited, PianoRollSelection{}, {0.5}).status == ProcessingStatus::unchanged, "no selection changes nothing");
    require(processTimeWarp(edited, selection, {1.5}).status == ProcessingStatus::invalidInput
            && processTimeWarp(edited, selection, {std::nan("")}).status == ProcessingStatus::invalidInput
            && samePianoRollPattern(edited, pattern), "out-of-range amounts are refused");
    std::cout << "PASS: time warp" << std::endl;
}
