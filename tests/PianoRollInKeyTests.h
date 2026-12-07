#pragma once
// MIDI-06: Double and Pitch mirror count scale steps in a defined project scale, so their notes stay in the key.
static void inKeyDoubleMirrorTests() {
    using namespace alien;
    const ProjectMusicalScale cMajor{true, 0, ScaleType::major}, none{};
    const auto pitchAt = [](const PianoRollPattern& p, double start, int skip) {
        for (std::size_t i = 0; i < p.notes.size(); ++i) if (p.notes[i].startStep == start && p.notes[i].pitch != skip) return p.notes[i].pitch;
        return -1;
    };
    PianoRollPattern pattern;
    const auto c = pattern.add(60, 0, 1), d = pattern.add(62, 1, 1), e = pattern.add(64, 2, 1), b = pattern.add(71, 3, 1), sharp = pattern.add(66, 4, 1);
    PianoRollSelection all; for (const auto id : {c, d, e, b, sharp}) all.add(id);
    // Double by two scale steps: a diatonic third above each note.
    auto edited = pattern;
    require(processDouble(edited, all, {2, 0.8}, cMajor).changed() && edited.notes.size() == 10, "each note gains its in-key third");
    require(pitchAt(edited, 0, 60) == 64 && pitchAt(edited, 1, 62) == 65 && pitchAt(edited, 2, 64) == 67 && pitchAt(edited, 3, 71) == 74,
            "C gets E, D gets F, E gets G and B gets D: major and minor thirds as the key has them");
    require(pitchAt(edited, 4, 66) == 70, "an F sharp moves with its F, keeping its sharp: B flat");
    edited = pattern;
    require(processDouble(edited, all, {7, 0.8}, cMajor).changed() && pitchAt(edited, 0, 60) == 72 && pitchAt(edited, 3, 71) == 83,
            "seven scale steps is an octave");
    edited = pattern;
    require(processDouble(edited, all, {-2, 0.8}, cMajor).changed() && pitchAt(edited, 0, 60) == 57 && pitchAt(edited, 2, 64) == 60,
            "negative steps harmonize below: C gets A, E gets C");
    edited = pattern;
    require(processDouble(edited, all, {2, 0.8}, none).changed() && pitchAt(edited, 0, 60) == 62, "without a scale the interval is semitones");
    PianoRollPattern top; const auto t = top.add(126, 0, 1); PianoRollSelection topOnly; topOnly.add(t);
    const auto topBefore = top;
    require(processDouble(top, topOnly, {2, 0.8}, cMajor).status == ProcessingStatus::invalidInput && samePianoRollPattern(top, topBefore),
            "a copy past the MIDI range refuses the edit");
    // Pitch mirror by scale steps: C E G flips to G E C, where semitones would give an E flat.
    PianoRollPattern triad; const auto low = triad.add(60, 0, 1), mid = triad.add(64, 1, 1), high = triad.add(67, 2, 1);
    PianoRollSelection chord; chord.add(low); chord.add(mid); chord.add(high);
    auto mirrored = triad;
    require(processPitchMirror(mirrored, chord, cMajor).changed() && mirrored.find(low)->pitch == 67 && mirrored.find(mid)->pitch == 64
            && mirrored.find(high)->pitch == 60, "in the key, C E G mirrors to G E C");
    mirrored = triad;
    require(processPitchMirror(mirrored, chord).changed() && mirrored.find(mid)->pitch == 63, "by semitones the E becomes an E flat");
    mirrored = triad;
    processPitchMirror(mirrored, chord, cMajor);
    require(processPitchMirror(mirrored, chord, cMajor).changed() && samePianoRollPattern(mirrored, triad), "mirroring twice in the key restores the notes");
    PianoRollPattern chromatic; const auto lo = chromatic.add(60, 0, 1), passing = chromatic.add(61, 1, 1), hi = chromatic.add(67, 2, 1);
    PianoRollSelection three; three.add(lo); three.add(passing); three.add(hi);
    require(processPitchMirror(chromatic, three, cMajor).changed() && chromatic.find(passing)->pitch == 66,
            "a C sharp flips with its C to G, its sharp turned into a flat: G flat");
    std::cout << "PASS: in-key double and mirror" << std::endl;
}
