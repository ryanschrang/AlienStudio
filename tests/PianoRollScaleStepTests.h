#pragma once
// MIDI-06: Transpose by scale steps keeps a selection in the key; semitone transposition does not.
static void scaleStepTransposeTests() {
    using namespace alien;
    const ProjectMusicalScale cMajor{true, 0, ScaleType::major}, aMinor{true, 9, ScaleType::naturalMinor}, none{};
    PianoRollPattern pattern;
    const auto c = pattern.add(60, 0, 1), e = pattern.add(64, 1, 1), g = pattern.add(67, 2, 1), b = pattern.add(71, 3, 1),
               sharp = pattern.add(66, 4, 1), other = pattern.add(48, 5, 1);
    PianoRollSelection sel; for (const auto id : {c, e, g, b, sharp}) sel.add(id);
    auto edited = pattern;
    require(processTransposeInScale(edited, sel, 1, cMajor).changed() && edited.find(c)->pitch == 62 && edited.find(e)->pitch == 65
            && edited.find(g)->pitch == 69 && edited.find(b)->pitch == 72, "one step up: C D, E F, G A, B C, all in C major");
    require(edited.find(sharp)->pitch == 68 && edited.find(other)->pitch == 48,
            "an F sharp moves with its F to G sharp; unselected notes stay");
    edited = pattern;
    require(processTransposeInScale(edited, sel, -1, cMajor).changed() && edited.find(c)->pitch == 59 && edited.find(e)->pitch == 62
            && edited.find(g)->pitch == 65 && edited.find(b)->pitch == 69, "one step down: C B, E D, G F, B A");
    edited = pattern;
    require(processTransposeInScale(edited, sel, 7, cMajor).changed() && edited.find(c)->pitch == 72 && edited.find(sharp)->pitch == 78,
            "seven steps is an octave");
    edited = pattern;
    processTransposeInScale(edited, sel, 1, cMajor);
    require(processTransposeInScale(edited, sel, -1, cMajor).changed() && samePianoRollPattern(edited, pattern),
            "up then down a step restores the pitches");
    PianoRollPattern minor; const auto a = minor.add(57, 0, 1), bNote = minor.add(59, 1, 1);
    PianoRollSelection both; both.add(a); both.add(bNote);
    require(processTransposeInScale(minor, both, 2, aMinor).changed() && minor.find(a)->pitch == 60 && minor.find(bNote)->pitch == 62,
            "A minor: A up two steps is C, B up two is D");
    edited = pattern;
    require(processTransposeInScale(edited, sel, 1, none).status == ProcessingStatus::invalidInput && samePianoRollPattern(edited, pattern),
            "no scale refuses the move");
    require(processTransposeInScale(edited, sel, 1, ProjectMusicalScale{true, 0, ScaleType::chromatic}).status == ProcessingStatus::invalidInput,
            "a chromatic scale refuses: use semitone transpose");
    PianoRollPattern top; const auto t = top.add(127, 0, 1), low = top.add(60, 1, 1); PianoRollSelection topSel; topSel.add(t); topSel.add(low);
    const auto topBefore = top;
    require(processTransposeInScale(top, topSel, 1, cMajor).status == ProcessingStatus::invalidInput && samePianoRollPattern(top, topBefore),
            "a note past MIDI 127 refuses the whole move, so chords keep their shape");
    PianoRollSelection empty;
    require(processTransposeInScale(top, empty, 1, cMajor).status != ProcessingStatus::changed, "an empty selection changes nothing");
    std::cout << "PASS: scale-step transpose" << std::endl;
}
