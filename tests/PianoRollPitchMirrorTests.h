#pragma once
// MIDI-05 Pitch mirror: selected notes flip around the middle of their own pitch range.
static void pitchMirrorTests() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto a = pattern.add(60, 0, 1), b = pattern.add(64, 1, 1, 0.3f), c = pattern.add(67, 2, 2), d = pattern.add(72, 4, 1),
               lone = pattern.add(40, 3, 1);
    PianoRollSelection selection;
    for (const auto id : {a, b, c, d}) selection.add(id);
    auto edited = pattern;
    const auto result = processPitchMirror(edited, selection);
    require(result.changed() && result.selection.count == 4, "the mirror changes the notes and keeps them selected");
    require(edited.find(a)->pitch == 72 && edited.find(d)->pitch == 60, "the lowest and highest pitches swap");
    require(edited.find(b)->pitch == 68 && edited.find(c)->pitch == 65, "every interval turns the other way");
    require(edited.find(lone)->pitch == 40, "unselected notes keep their pitch");
    require(edited.find(b)->startStep == 1 && edited.find(b)->velocity == 0.3f && edited.find(c)->lengthSteps == 2
            && edited.notes.size() == pattern.notes.size(), "timing, velocity and the note count are kept");
    require(processPitchMirror(edited, selection).changed() && samePianoRollPattern(edited, pattern), "mirroring twice restores the notes");
    // The range edges stay in range.
    PianoRollPattern edges; const auto bottom = edges.add(0, 0, 1), top = edges.add(127, 1, 1);
    PianoRollSelection both; both.add(bottom); both.add(top);
    require(processPitchMirror(edges, both).changed() && edges.find(bottom)->pitch == 127 && edges.find(top)->pitch == 0, "0 and 127 swap");
    // Nothing to flip.
    PianoRollPattern same; const auto x = same.add(60, 0, 1), y = same.add(60, 2, 1);
    PianoRollSelection unison; unison.add(x); unison.add(y);
    const auto before = same;
    require(processPitchMirror(same, unison).status == ProcessingStatus::unchanged && samePianoRollPattern(same, before), "one pitch has nothing to flip");
    require(processPitchMirror(same, PianoRollSelection{}).status == ProcessingStatus::unchanged, "no selection changes nothing");
    std::cout << "PASS: pitch mirror" << std::endl;
}
