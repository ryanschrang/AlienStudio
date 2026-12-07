#pragma once
// Song region menu > Fit notes to the chord track (T2-04, CHORD-01), through the real menu and project history.
static void chordFitViewChecks() {
    namespace command = alien::command;
    Rig rig;
    const auto choose = [&](const juce::String& label) {
        int id = 0; for (const auto& item : rig.menu.items()) if (item.text == label && item.enabled) id = item.id;
        require(id && rig.menu.done, "the region menu offers fitting notes to chords"); auto done = rig.menu.done; done(id);
    };
    const auto run = [&](const command::Command& edit, const char* what) { require(command::CommandEngine(rig.controller).execute(edit).changed, what); };

    // The chord track: C major in bar 1, G major in bar 2, nothing in bar 3.
    run(command::AddSongChord{0, bar, 0, alien::ChordType::major}, "fixture: C major");
    run(command::AddSongChord{bar, 2 * bar, 7, alien::ChordType::major}, "fixture: G major");
    // A three-bar part on track 1 written against other chords. Bar 1: C# and D, which both fit to C; E. Bar 2: E,
    // F# and B. Bar 3: C# with no chord above it.
    PianoRollPattern part;
    part.loopSteps = 48;
    part.add(61, 0, 4); part.add(62, 0, 8); part.add(64, 0, 4);
    part.add(64, 16, 4); part.add(66, 16, 4); part.add(71, 16, 4);
    part.add(61, 32, 4);
    alien::test::setNotes(rig.controller, 0, 0, part);
    std::uint32_t region = 0, cellRegion = 0;
    require(alien::test::placeSongClip(rig.controller, 0, 0, 0, &region), "place the part on the Song");
    require(alien::test::placeSongClip(rig.controller, 0, 0, 4 * bar, &cellRegion), "and the same Session clip again from bar 5");
    run(command::MakeSongClipUnique{region}, "fixture: make the first placement a Song clip");
    require(rig.reg(region).ownsClip() && !rig.reg(cellRegion).ownsClip(), "one Song clip and one Session placement");
    rig.view.refresh();
    const auto notesOf = [&](std::uint32_t id) { return rig.controller.document().placementContent(rig.reg(id)).notes(); };
    const auto pitchesAt = [&](double step) {
        std::vector<int> pitches;
        const auto notes = notesOf(region);
        for (std::size_t i = 0; i < notes.notes.size(); ++i) if (notes.notes[i].startStep == step) pitches.push_back(notes.notes[i].pitch);
        std::sort(pitches.begin(), pitches.end());
        return pitches;
    };
    const auto before = notesOf(region);

    // The pure fit: nearest chord tone, down on a tie; no chord, no change.
    {
        const alien::timeline::SongChord c{1, 0, bar, 0, alien::ChordType::major}, g7{2, 0, bar, 7, alien::ChordType::dominant7};
        require(alien::chord_fit::nearestTone(61, c) == 60 && alien::chord_fit::nearestTone(62, c) == 60 && alien::chord_fit::nearestTone(66, c) == 67
                && alien::chord_fit::nearestTone(64, c) == 64 && alien::chord_fit::nearestTone(1, c) == 0 && alien::chord_fit::nearestTone(127, c) == 127,
                "a note moves to the nearest tone of its chord, down on a tie");
        require(alien::chord_fit::nearestTone(68, g7) == 67 && alien::chord_fit::nearestTone(64, g7) == 65, "a seventh chord's seventh is a tone too");
    }

    rig.rightClick(rig.at(bar / 2, 0)); choose("Fit notes to the chord track");
    require(pitchesAt(0) == std::vector<int>{60, 64}, "bar 1 fits to C major, and the two notes that land on C are one");
    require(pitchesAt(16) == std::vector<int>{62, 67, 71}, "bar 2 fits to G major");
    require(pitchesAt(32) == std::vector<int>{61}, "a note with no chord above it keeps its pitch");
    {
        const auto notes = notesOf(region);
        for (std::size_t i = 0; i < notes.notes.size(); ++i)
            if (notes.notes[i].pitch == 60) require(notes.notes[i].lengthSteps == 8, "the joined note keeps the longer length");
    }
    require(!rig.messages.empty() && rig.messages.back() == "Fitted 4 notes to the chord track; 1 note landed on another and joined it.", "the status says what moved");
    require(rig.controller.undoLabel() == "Fit notes to chords", "it is one named step");
    require(alien::samePianoRollPattern(notesOf(cellRegion), before), "the Session clip the other placement plays is untouched");

    rig.controller.undo(); rig.view.refresh();
    require(alien::samePianoRollPattern(notesOf(region), before), "one Undo restores the notes exactly");
    rig.controller.redo(); rig.view.refresh();
    require(pitchesAt(16) == std::vector<int>{62, 67, 71}, "Redo fits them again");

    const auto redo = rig.controller.redoLabel();
    const auto after = notesOf(region);
    require(!rig.c.fitNotesToChords(region) && alien::samePianoRollPattern(notesOf(region), after) && rig.controller.redoLabel() == redo
            && rig.messages.back().contains("already one of its tones"), "fitting again changes nothing and keeps redo");
    require(!rig.c.fitNotesToChords(cellRegion) && rig.messages.back().contains("make this placement unique"), "a Session placement is refused with a reason");
    rig.controller.setExternalBusy(true);
    require(!rig.c.fitNotesToChords(region) && alien::samePianoRollPattern(notesOf(region), after), "fitting waits while the project is busy");
    rig.controller.setExternalBusy(false);
    // With no chords under the clip there is nothing to fit to.
    for (const auto id : {rig.t().chords[1].id, rig.t().chords[0].id}) run(command::RemoveSongChord{id}, "fixture: clear the chord track");
    rig.view.refresh();
    require(!rig.c.fitNotesToChords(region) && rig.messages.back().contains("no chords under this clip"), "no chords, nothing to fit");
}
