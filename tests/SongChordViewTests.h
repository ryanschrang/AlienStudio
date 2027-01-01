#pragma once
// REQ-43: the voicing editor keeps the chord's place, is one Undo step, and the menu carries the shape along.
static void chordVoicingChecks() {
    Rig rig; auto& canvas = rig.c;
    require(alien::test::run(rig.controller, {alien::command::AddSongChord{0, 4 * bar, 0, alien::ChordType::major7}}), "a chord to voice");
    rig.view.refresh();
    const auto before = rig.controller.document();
    const auto chord = rig.t().chords.front();
    auto editor = canvas.voicingEditor(chord, before.identityScope);
    require(editor != nullptr && editor->noteNames() == "C4  E4  G4  B4", "the editor shows the notes as they are");
    std::vector<int> heard;
    canvas.onAuditionNote = [&](int note, float velocity) { if (velocity > 0.0f) heard.push_back(note); };
    childNamed<juce::ComboBox>(*editor, "Chord voicing")->setSelectedId(3, juce::sendNotificationSync);   // drop 2
    childNamed<juce::ComboBox>(*editor, "Chord bass note")->setSelectedId(4 + 2, juce::sendNotificationSync);   // E
    childNamed<juce::TextButton>(*editor, "Hear chord")->onClick();
    require(heard == std::vector<int>{52, 55, 60, 64, 71}, "Hear plays the chosen voicing over its bass");
    require(alien::sameContent(before, rig.controller.document()), "nothing changes before Apply");
    childNamed<juce::TextButton>(*editor, "Apply voicing")->onClick();
    const auto& made = rig.t().chords.front();
    require(made.id == chord.id && made.shape.voicing == alien::ChordVoicing::drop2 && made.shape.bass == 4 && made.quality == chord.quality, "Apply keeps the chord and sets its shape");
    require(rig.controller.undo() && alien::sameContent(before, rig.controller.document()), "one Undo removes the voicing");
}

// REQ-44: the chord track saved as a progression that loads with its chords, moved into another key.
static void chordProgressionSaveChecks() {
    Rig rig; auto& canvas = rig.c;
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienTrackChords", "", false);
    canvas.progressionFolder = folder;
    require(!canvas.saveChordProgression(0, rig.t().length()), "an empty chord track saves nothing");
    require(alien::command::setProjectScale(rig.controller, 0, alien::ScaleType::major, rig.controller.document().identityScope), "a key");
    require(alien::command::CommandEngine(rig.controller).batch({alien::command::AddSongChord{bar, 3 * bar, 0, alien::ChordType::major},
        alien::command::AddSongChord{3 * bar, 3 * bar + bar / 2, 5, alien::ChordType::major},
        alien::command::AddSongChord{3 * bar + bar / 2, 4 * bar, 7, alien::ChordType::dominant7}}, "Chords").changed, "chords");
    rig.view.refresh();
    require(canvas.saveChordProgression(0, rig.t().length()), "the chord track saves");
    const auto files = alien::music::savedProgressions(folder);
    require(files.size() == 1, "one file");
    const auto rows = alien::music::loadProgression(files[0], {true, 2, alien::ScaleType::major});
    require(rows && rows->size() == 2 && (*rows)[0].bar == 1 && (*rows)[0].bars == 2 && (*rows)[0].root == 2
            && (*rows)[1].bar == 3 && (*rows)[1].root == 7 && (*rows)[1].passRoot == 9
            && (*rows)[1].passQuality == alien::ChordType::dominant7, "whole and half bars come back in D major");
    const auto simple = alien::music::progressionFromTrack(rig.t().chords, rig.t().meterMap(), 0, rig.t().length());
    require(!simple.simplified && !simple.cut, "nothing was lost");
    const std::vector<alien::timeline::SongChord> short_{{1, 0, bar / 4, 0, alien::ChordType::major, {}}};
    require(alien::music::progressionFromTrack(short_, rig.t().meterMap(), 0, bar).simplified, "a quarter-bar chord is said to be rounded");
    folder.deleteRecursively();
}

static void chordViewChecks() {
    Rig rig; auto& canvas = rig.c;
    auto* chordsButton = childNamed<juce::TextButton>(rig.view, "Go to Song chord");
    require(chordsButton != nullptr && !chordsButton->isEnabled(), "the chord menu is disabled without chords");
    const auto at = [&](std::int64_t tick) { return juce::Point<int>{juce::roundToInt(canvas.xForTick(tick)), TimelineCanvas::chordTop + 8}; };
    const auto choose = [&](const juce::String& label) {
        int id = 0; for (const auto& item : rig.menu.items()) if (item.text == label && item.enabled && id == 0) id = item.id;   // the first: chords, before the arpeggio and bass styles
        require(id && rig.menu.done, "chord menu exposes requested enabled action"); auto done = rig.menu.done; done(id);
    };
    require(alien::command::setProjectScale(rig.controller, 2, alien::ScaleType::naturalMinor, rig.controller.document().identityScope), "prepare project key for chord root seed");
    require(alien::command::CommandEngine(rig.controller).batch({alien::command::SetSongLoop{bar, 3 * bar, rig.controller.timeline().loopEnabled}}, "Set loop").changed, "prepare chord loop range");
    rig.rightClick(at(0)); choose("Create D Major chord from loop");
    require(rig.t().chords.size() == 1 && rig.t().chords[0].root == 2 && rig.t().chords[0].quality == alien::ChordType::major
        && rig.t().chords[0].start == bar && rig.t().chords[0].end == 3 * bar, "chord menu creates explicit major quality with project-seeded root");
    const auto original = rig.t().chords[0];
    canvas.zoomToFit();
    canvas.setCursor(0, false);
    const auto beforeZoom = rig.controller.document();
    const auto seekCount = rig.seeks.size();
    const auto visibleBefore = canvas.visibleTicks();
    rig.rightClick(at(2 * bar)); choose("Zoom to chord");
    require(canvas.visibleTicks() < visibleBefore && canvas.scrollTicks() <= original.start
        && canvas.scrollTicks() + canvas.visibleTicks() >= original.end, "zoom frames the chord range");
    require(canvas.cursorTick() == 0 && rig.seeks.size() == seekCount
        && alien::sameContent(beforeZoom, rig.controller.document()), "zoom preserves play position and Song content");
    canvas.zoomToFit();
    const auto track = rig.controller.document().trackId(alien::TrackRole::session, 0);
    const auto scope = rig.controller.document().identityScope;
    rig.rightClick(at(2 * bar));
    choose("1. " + rig.controller.document().tracks[0].name);
    require(rig.t().regions.size() == 1, "chord menu creates one MIDI placement");
    const auto region = rig.t().regions[0];
    require(region.ownsClip() && region.row == 0 && region.start == bar && region.end() == 3 * bar,
        "MIDI placement covers the exact chord range on the chosen track");
    const auto notes = rig.controller.document().contentOf(alien::library::ClipId{region.clip}).pattern;
    require(notes->notes.size() == 3 && notes->notes[0].pitch == 62 && notes->notes[1].pitch == 66
        && notes->notes[2].pitch == 69 && notes->notes[0].lengthSteps == 32,
        "placement voices D major for the chord duration");
    const auto refused = alien::command::CommandEngine(rig.controller).execute(alien::command::PlaceHarmonicMidi{scope, track, original});
    require(!refused.ok
        && rig.t().regions.size() == 1, "occupied chord destination refuses without replacing the clip");
    rig.controller.undo(); rig.view.refresh();
    require(rig.t().regions.empty() && rig.t().chords[0] == original, "one Undo removes MIDI and keeps its source chord");
    rig.controller.redo(); rig.view.refresh();
    require(rig.t().regions[0] == region, "Redo restores the same MIDI placement");
    rig.controller.undo(); rig.view.refresh();
    require(canvas.hitTest(at(2 * bar)).chord == original.id && canvas.chordBounds(original).getY() >= TimelineCanvas::chordTop
        && canvas.chordBounds(original).getBottom() <= TimelineCanvas::topHeight, "chord strip has independent drawing and hit geometry");
    rig.controller.undo(); rig.view.refresh(); require(rig.t().chords.empty(), "one Undo removes chord range");
    rig.controller.redo(); rig.view.refresh(); require(rig.t().chords[0] == original, "Redo restores exact chord identity/context");
    rig.press(at(2 * bar)); require(!rig.seeks.empty() && rig.seeks.back() == bar, "chord click seeks to its start");
    const auto beforeCopy = rig.controller.document();
    canvas.setCursor(original.end, false);
    rig.rightClick(at(2 * bar)); choose("Copy chord to playhead");
    const auto* copy = rig.t().chordAt(original.end);
    require(copy && copy->start == original.end && copy->end == original.end + original.end - original.start
        && copy->id != original.id && copy->root == original.root && copy->quality == original.quality,
        "a touching chord copy keeps the source harmony and duration with a new identity");
    require(rig.controller.undo() && alien::sameContent(beforeCopy, rig.controller.document()),
        "one Undo restores the Song before copying");
    rig.view.refresh();
    const auto beforeMove = rig.controller.document();
    canvas.setCursor(4 * bar, false);
    rig.rightClick(at(2 * bar)); choose("Move chord to playhead");
    require(rig.t().chords.size() == 1 && rig.t().chords.front().id == original.id
        && rig.t().chords.front().start == 4 * bar && rig.t().chords.front().end == 6 * bar
        && rig.t().chords.front().root == original.root && rig.t().chords.front().quality == original.quality
        && rig.controller.undoLabel() == "Move Song chord", "move keeps identity and harmony at the playhead");
    require(rig.controller.undo() && alien::sameContent(beforeMove, rig.controller.document()),
        "one Undo restores the Song before moving");
    rig.view.refresh();
    require(alien::test::run(rig.controller, {
        alien::command::AddSongChord{5 * bar, 6 * bar, 7, alien::ChordType::minor}}), "prepare a neighbour chord for swap");
    rig.view.refresh();
    const auto beforeSwap = rig.controller.document();
    const auto neighbour = *rig.t().chordAt(5 * bar);
    rig.rightClick(at(2 * bar)); choose("Swap with next chord");
    require(rig.t().chords.size() == 2 && rig.t().findChord(neighbour.id) != nullptr
        && rig.t().findChord(neighbour.id)->start == original.start
        && rig.t().findChord(neighbour.id)->end == original.start + (neighbour.end - neighbour.start)
        && rig.t().findChord(original.id) != nullptr
        && rig.t().findChord(original.id)->start == neighbour.end - (original.end - original.start)
        && rig.t().findChord(original.id)->end == neighbour.end
        && rig.controller.undoLabel() == "Swap Song chords",
        "swap trades places and keeps each chord's length and harmony");
    require(rig.controller.undo() && alien::sameContent(beforeSwap, rig.controller.document()),
        "one Undo restores both chords");
    require(alien::test::run(rig.controller, {alien::command::RemoveSongChord{neighbour.id}}), "clear the swap neighbour");
    rig.view.refresh();
    const auto beforeSplit = rig.controller.document();
    canvas.setCursor(2 * bar, false);
    rig.rightClick(at(2 * bar)); choose("Split chord at play position");
    const auto& split = rig.t().chords;
    require(split.size() == 2 && split.front().id == original.id && split.front().end == 2 * bar
        && split.back().start == 2 * bar && split.back().end == original.end
        && split.back().root == original.root && split.back().quality == original.quality
        && rig.controller.undoLabel() == "Split Song chord", "split preserves the harmony across two editable ranges");
    const auto beforeJoin = rig.controller.document();
    rig.rightClick(at(bar + bar / 2)); choose("Join with next matching chord");
    require(alien::sameContent(beforeSplit, rig.controller.document()) && rig.controller.undoLabel() == "Join Song chords",
        "joining matching chords restores their combined range and keeps the first identity");
    require(rig.controller.undo() && alien::sameContent(beforeJoin, rig.controller.document()),
        "one Undo restores both chords");
    require(rig.controller.undo() && alien::sameContent(beforeSplit, rig.controller.document()),
        "one Undo restores the original chord and Song");
    rig.view.refresh();
    rig.rightClick(at(2 * bar)); choose("C#");
    require(rig.t().chords[0].root == 1, "root submenu edits pitch class");
    rig.rightClick(at(2 * bar)); choose("Minor 7");
    require(rig.t().chordAt(2 * bar)->quality == alien::ChordType::minor7 && rig.t().chords[0].id == original.id, "quality submenu updates shared harmonic context without replacing identity");
    rig.rightClick(at(2 * bar)); choose("Loop this chord");
    require(rig.t().loopEnabled && rig.t().loopStart == bar && rig.t().loopEnd == 3 * bar, "loop chord sets and enables exact range");
    rig.controller.undo(); rig.view.refresh(); require(!rig.t().loopEnabled, "loop chord is one undo step");
    require(alien::command::CommandEngine(rig.controller).batch({alien::command::SetSongLoop{4 * bar, 6 * bar, rig.controller.timeline().loopEnabled}}, "Move loop").changed, "prepare chord resize range");
    rig.rightClick(at(2 * bar)); choose("Use current loop as chord range");
    require(rig.t().chords[0].start == 4 * bar && rig.t().chords[0].end == 6 * bar, "chord range edit follows current loop");
    rig.rightClick(at(5 * bar)); choose("Delete chord"); require(rig.t().chords.empty(), "chord menu deletes context");
    rig.controller.undo(); rig.view.refresh(); const auto restored = rig.t().chords[0]; const auto redo = rig.controller.redoLabel();
    rig.rightClick(at(5 * bar)); choose("C#");
    require(rig.t().chords[0] == restored && rig.controller.redoLabel() == redo, "no-op root choice preserves redo");
    require(!canvas.addChordFromLoop(7, alien::ChordType::major) && rig.controller.redoLabel() == redo, "overlap refusal preserves chord content and redo");
    rig.controller.setExternalBusy(true); require(!canvas.removeChord(restored, rig.controller.document().identityScope), "busy chord deletion refuses"); rig.controller.setExternalBusy(false);
    rig.rightClick(at(5 * bar));
    require(alien::test::run(rig.controller, {alien::command::EditSongChord{restored.id, restored.start, restored.end, 7, restored.quality}}), "change chord while menu is open");
    choose("Major"); require(rig.t().chords[0].root == 7 && rig.t().chords[0].quality == alien::ChordType::minor7, "stale quality menu refuses changed target");
    rig.rightClick(at(5 * bar)); auto pendingDelete = rig.menu.done;
    int remove = 0; for (const auto& item : rig.menu.items()) if (item.text == "Delete chord") remove = item.id;
    rig.controller.newProject(); rig.view.refresh(); pendingDelete(remove); require(rig.t().chords.empty(), "stale chord menu refuses replaced project");
    rig.rightClick(at(0)); auto pendingAdd = rig.menu.done;
    int add = 0; for (const auto& item : rig.menu.items()) if (item.text == "Create C Major chord from loop") add = item.id;
    require(add && alien::command::CommandEngine(rig.controller).batch({alien::command::SetSongLoop{bar, 2 * bar, rig.controller.timeline().loopEnabled}}, "Change loop").changed, "change loop while chord creation menu is open");
    pendingAdd(add); require(rig.t().chords.empty(), "chord creation refuses changed loop target");
    rig.song();
    canvas.setSelection({rig.id.b, rig.id.au});
    const auto beforeCreate = rig.controller.document();
    rig.rightClick(at(2 * bar)); choose("Create chord from selected clips");
    require(rig.t().chords.size() == 1 && rig.t().chords.front().start == 0
        && rig.t().chords.front().end == 3 * bar && rig.t().chords.front().root == 0
        && rig.t().chords.front().quality == alien::ChordType::major
        && rig.t().loopStart == beforeCreate.timeline.loopStart && rig.t().loopEnd == beforeCreate.timeline.loopEnd,
        "the chord spans selected clips and preserves the loop");
    require(alien::test::run(rig.controller, {alien::command::EditSongChord{
        rig.t().chords.front().id, 0, bar, 7, alien::ChordType::minor7}}), "prepare chord to fit");
    rig.view.refresh();
    const auto beforeFit = rig.controller.document();
    auto fitted = rig.t().chords.front();
    fitted.end = 3 * bar;
    rig.rightClick(at(bar / 2)); choose("Fit chord to selected clips");
    require(rig.t().chords.size() == 1 && rig.t().chords.front() == fitted
        && rig.t().loopStart == beforeFit.timeline.loopStart && rig.t().loopEnd == beforeFit.timeline.loopEnd,
        "fit preserves chord identity and harmony and uses the full selected range");
    require(rig.controller.undo() && alien::sameContent(beforeFit, rig.controller.document()),
        "one Undo restores the original range");
    require(rig.controller.undo(), "undo the test chord edit");
    require(rig.controller.undo() && alien::sameContent(beforeCreate, rig.controller.document()),
        "one Undo removes the chord and preserves the clips");
    require(alien::test::run(rig.controller, {
        alien::command::AddSongChord{bar, 2 * bar, 0, alien::ChordType::major},
        alien::command::AddSongChord{3 * bar, 4 * bar, 0, alien::ChordType::major}}),
        "prepare populated and empty chord ranges");
    rig.view.refresh();
    canvas.setSelection({rig.id.a});
    const auto undoLabel = rig.controller.undoLabel();
    rig.rightClick(at(bar + bar / 2)); choose("Select clips in chord");
    require(rig.selectionIs({rig.id.b, rig.id.au}) && rig.controller.undoLabel() == undoLabel,
        "chord selection includes crossing clips, excludes touching clips and preserves Undo history");
    rig.rightClick(at(3 * bar + bar / 2));
    const auto items = rig.menu.items();
    const auto select = std::find_if(items.begin(), items.end(),
        [](const auto& item) { return item.text == "Select clips in chord"; });
    require(select != items.end() && !select->enabled, "empty chord range disables clip selection");
    require(alien::test::run(rig.controller, {alien::command::SetSongLength{24},
        alien::command::AddSongChord{16 * bar, 17 * bar, 7, alien::ChordType::minor7}}),
        "prepare an offscreen chord");
    rig.view.refresh();
    require(chordsButton != nullptr && chordsButton->isEnabled(), "the chord menu enables when chords exist");
    if (chordsButton == nullptr) return;
    canvas.setScrollTicks(0);
    const auto beforeJump = rig.controller.document();
    rig.seeks.clear();
    clickButton(*chordsButton);
    const auto chordItems = rig.viewMenu.items();
    require(chordItems.size() == 9 && chordItems.front().text == "C Major (bar 2)"
        && chordItems[2].text == "G Minor 7 (bar 17)", "the menu lists harmony and bar in Song order");
    rig.viewMenu.done(chordItems[5].id);
    require(rig.t().loopEnabled && rig.t().loopStart == 16 * bar && rig.t().loopEnd == 17 * bar,
        "Loop chord enables the offscreen chord's exact range");
    require(rig.controller.undo() && alien::sameContent(beforeJump, rig.controller.document()),
        "one Undo restores the previous Song loop");
    rig.view.refresh();
    const auto beforePpt = canvas.pixelsPerTick();
    const auto beforeCursor = canvas.cursorTick();
    const auto beforeUndo = rig.controller.undoLabel();
    clickButton(*chordsButton);
    const auto zoomId = rig.viewMenu.items().back().id;
    rig.viewMenu.done(zoomId);
    require(canvas.pixelsPerTick() > beforePpt && canvas.scrollTicks() > 0 && canvas.scrollTicks() <= 16 * bar
        && canvas.scrollTicks() + canvas.visibleTicks() >= 17 * bar && canvas.cursorTick() == beforeCursor
        && rig.seeks.empty() && alien::sameContent(beforeJump, rig.controller.document()) && rig.controller.undoLabel() == beforeUndo,
        "menu zoom frames the offscreen chord and preserves cursor, loop and history");
    clickButton(*chordsButton);
    rig.viewMenu.done(3);
    require(canvas.cursorTick() == 16 * bar && rig.seeks == std::vector<std::int64_t>{16 * bar}
        && canvas.scrollTicks() > 0 && alien::sameContent(beforeJump, rig.controller.document()),
        "the menu seeks to the offscreen chord without an edit");
    clickButton(*chordsButton);
    const auto target = rig.t().chords.back().id;
    require(alien::test::run(rig.controller, {alien::command::RemoveSongChord{target}}), "remove the open menu's target");
    canvas.setScrollTicks(0);
    rig.viewMenu.done(zoomId);
    require(canvas.scrollTicks() == 0 && rig.seeks.size() == 1, "the menu cannot frame a chord removed after it opened");
}

// INTEL-01: the chord track's suggestions for what comes next and what could stand in, each one Undo step.
static void chordSuggestionViewChecks() {
    Rig rig; auto& canvas = rig.c;
    const auto at = [&](std::int64_t tick) { return juce::Point<int>{juce::roundToInt(canvas.xForTick(tick)), TimelineCanvas::chordTop + 8}; };
    const auto choose = [&](const juce::String& prefix) {
        int id = 0; for (const auto& item : rig.menu.items()) if (item.text.startsWith(prefix) && item.enabled && id == 0) id = item.id;
        require(id && rig.menu.done, "the suggestion is offered"); auto done = rig.menu.done; done(id);
    };
    require(alien::command::setProjectScale(rig.controller, 0, alien::ScaleType::major, rig.controller.document().identityScope), "prepare C major");
    require(alien::test::run(rig.controller, {alien::command::AddSongChord{0, bar, 7, alien::ChordType::dominant7}}), "prepare a G7");
    rig.view.refresh(); canvas.zoomToFit();
    const auto before = rig.controller.document();
    rig.rightClick(at(bar / 2)); choose("Next: C Major");
    require(rig.t().chords.size() == 2 && rig.t().chords[1].root == 0 && rig.t().chords[1].quality == alien::ChordType::major
        && rig.t().chords[1].start == bar && rig.t().chords[1].end == 2 * bar, "the next chord follows, as long as the one before");
    require(rig.controller.undoLabel() == "Add suggested chord" && rig.controller.undo() && alien::sameContent(before, rig.controller.document()),
        "one Undo removes the suggested chord");
    rig.view.refresh();
    rig.rightClick(at(bar / 2)); choose("Instead: C# Dominant 7");
    require(rig.t().chords.size() == 1 && rig.t().chords[0].root == 1 && rig.t().chords[0].id == before.timeline.chords[0].id,
        "a replacement keeps the chord's place and identity");
    require(rig.controller.undo() && alien::sameContent(before, rig.controller.document()), "one Undo restores it");
    std::cout << "PASS: chord suggestions on the chord track" << std::endl;
}
