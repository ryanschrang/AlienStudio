#pragma once
static void sectionProgressionChecks() {
    Rig rig;
    require(alien::test::run(rig.controller, {alien::command::AddSongSection{bar, 4 * bar, "Verse"},
                                              alien::command::AddSongChord{0, 3 * bar / 2, 0, alien::ChordType::major},
                                              alien::command::AddSongChord{2 * bar, 5 * bar, 7, alien::ChordType::minor7}}, "Set up progression"),
            "prepare a section with two clipped chords and a gap");
    const auto point = juce::Point<int>{juce::roundToInt(rig.c.xForTick(2 * bar)), TimelineCanvas::sectionTop + 8};
    const auto destination = "1. " + rig.controller.document().tracks[0].name;
    const auto chooseTrack = [&] {
        for (const auto& item : rig.menu.items()) {
            if (item.text == destination && item.enabled) {
                auto done = rig.menu.done;
                done(item.id);
                return;
            }
        }
        require(false, "section menu offers the destination track");
    };
    rig.rightClick(point);
    chooseTrack();
    require(rig.t().regions.size() == 1, "progression creates one placement");
    const auto region = rig.t().regions[0];
    require(region.ownsClip() && region.row == 0 && region.start == bar && region.end() == 4 * bar,
        "progression placement covers the section");
    const auto notes = rig.controller.document().contentOf(alien::library::ClipId{region.clip}).pattern;
    require(notes->notes.size() == 7 && notes->notes[0].startStep == 0 && notes->notes[0].lengthSteps == 8
        && notes->notes[3].startStep == 16 && notes->notes[3].lengthSteps == 32
        && notes->notes[3].pitch == 67, "progression clips both ends and preserves the gap");
    rig.rightClick(point);
    chooseTrack();
    require(rig.t().regions.size() == 1 && rig.t().regions[0] == region, "occupied destination preserves the placement");
    rig.controller.undo(); rig.view.refresh();
    require(rig.t().regions.empty() && rig.t().chords.size() == 2, "one Undo removes only the generated clip");
    rig.controller.redo(); rig.view.refresh();
    require(rig.t().regions.size() == 1 && rig.t().regions[0] == region, "Redo restores the progression placement");
    rig.controller.undo(); rig.view.refresh();
    rig.rightClick(point);
    {
        const auto chord = rig.t().chords[0];
        require(alien::test::run(rig.controller, {alien::command::EditSongChord{chord.id, chord.start, chord.end, 2, chord.quality}}, "Change chord"),
                "change the progression while the menu is open");
    }
    chooseTrack();
    require(rig.t().regions.empty(), "stale progression menu refuses changed chord context");
}

// The section menu's "Move section, clips and chords to playhead".
static void sectionMoveChecks() {
    Rig rig; auto& c = rig.c;
    const juce::String label = "Move section, clips and chords to playhead (tempo and automation stay)";
    const auto at = [&](std::int64_t tick) { return juce::Point<int>{juce::roundToInt(c.xForTick(tick)), TimelineCanvas::sectionTop + 8}; };
    const auto item = [&] {
        for (const auto& i : rig.menu.items()) if (i.text == label) return i;
        require(false, "section menu offers the move");
        return rig.menu.items().front();
    };
    require(alien::test::run(rig.controller, {alien::command::AddSongSection{bar, 3 * bar, "Verse"}}, "Set up section")
            && alien::test::placeSongBars(rig.controller, 0, 0, 1, 1) && alien::test::placeSongBars(rig.controller, 1, 0, 2, 1)
            && alien::test::placeSongBars(rig.controller, 0, 0, 5, 1), "prepare a section with two clips and one outside it");
    rig.view.refresh();
    const auto section = rig.t().sections[0];
    const auto before = rig.t();
    const auto startOf = [&](int row, std::int64_t tick) {
        return std::any_of(rig.t().regions.begin(), rig.t().regions.end(), [&](const tl::Region& r) { return r.row == row && r.start == tick; });
    };
    c.setCursor(bar, false);
    rig.rightClick(at(2 * bar));
    require(!item().enabled, "the move is off when the play position is the section's start");
    c.setCursor(8 * bar, false);
    rig.rightClick(at(2 * bar));
    require(item().enabled, "the move is on when the play position is elsewhere");
    { auto done = rig.menu.done; done(item().id); }
    require(rig.t().sections[0].id == section.id && rig.t().sections[0].start == 8 * bar && rig.t().sections[0].end == 10 * bar
        && startOf(0, 8 * bar) && startOf(1, 9 * bar) && startOf(0, 5 * bar) && rig.t().regions.size() == 3
        && rig.controller.undoLabel() == "Move section, clips and chords", "the menu moves the section, its clips and chords to the play position");
    rig.controller.undo(); rig.view.refresh();
    require(rig.t() == before, "one Undo puts the section, its clips and chords back");
    // A blocked move says why and changes nothing.
    const auto messages = rig.messages.size();
    c.setCursor(5 * bar, false);
    rig.rightClick(at(2 * bar));
    { auto done = rig.menu.done; done(item().id); }
    require(rig.t() == before && rig.messages.size() > messages, "a move onto another clip is refused and said");
    // A menu left open while its section changes does nothing.
    c.setCursor(8 * bar, false);
    rig.rightClick(at(2 * bar));
    const auto pending = rig.menu.done; const int id = item().id;
    require(alien::test::run(rig.controller, {alien::command::EditSongSection{section.id, section.start, section.end, "Changed", section.colour}}), "change the section while the menu is open");
    pending(id);
    require(rig.t().sections[0].start == bar && startOf(0, bar) && startOf(1, 2 * bar), "a stale section menu moves nothing");
}

// The section menu's "Copy section, clips and chords to playhead" (T2-04).
static void sectionCopyChecks() {
    Rig rig; auto& c = rig.c;
    const juce::String label = "Copy section, clips and chords to playhead";
    const auto at = [&](std::int64_t tick) { return juce::Point<int>{juce::roundToInt(c.xForTick(tick)), TimelineCanvas::sectionTop + 8}; };
    const auto item = [&] {
        for (const auto& i : rig.menu.items()) if (i.text == label) return i;
        require(false, "section menu offers the copy");
        return rig.menu.items().front();
    };
    require(alien::test::run(rig.controller, {alien::command::AddSongSection{bar, 3 * bar, "Verse"}}, "Set up section")
            && alien::test::placeSongBars(rig.controller, 0, 0, 1, 1) && alien::test::placeSongBars(rig.controller, 1, 0, 2, 1)
            && alien::test::placeSongBars(rig.controller, 0, 0, 5, 1), "prepare a section with two clips and one outside it");
    rig.view.refresh();
    const auto before = rig.t();
    const auto startOf = [&](int row, std::int64_t tick) {
        return std::any_of(rig.t().regions.begin(), rig.t().regions.end(), [&](const tl::Region& r) { return r.row == row && r.start == tick; });
    };
    c.setCursor(2 * bar, false);
    rig.rightClick(at(2 * bar));
    require(!item().enabled, "the copy is off while the play position would overlap the section");
    c.setCursor(8 * bar, false);
    rig.rightClick(at(2 * bar));
    require(item().enabled, "the copy is on when the play position is clear of it");
    { auto done = rig.menu.done; done(item().id); }
    require(rig.t().sections.size() == 2 && rig.t().sections[1].start == 8 * bar && rig.t().sections[1].name == "Verse"
        && startOf(0, bar) && startOf(1, 2 * bar) && startOf(0, 8 * bar) && startOf(1, 9 * bar) && rig.t().regions.size() == 5
        && rig.controller.undoLabel() == "Copy section, clips and chords", "the menu copies the section, its clips and chords to the play position");
    rig.controller.undo(); rig.view.refresh();
    require(rig.t() == before, "one Undo removes the copy");
    const auto messages = rig.messages.size();
    c.setCursor(5 * bar, false);
    rig.rightClick(at(2 * bar));
    { auto done = rig.menu.done; done(item().id); }
    require(rig.t() == before && rig.messages.size() > messages, "a copy onto another clip is refused and said");
}

// The section menu's "Swap with next section" and "Swap with previous section" (T2-04).
static void sectionSwapChecks() {
    Rig rig; auto& c = rig.c;
    const auto at = [&](std::int64_t tick) { return juce::Point<int>{juce::roundToInt(c.xForTick(tick)), TimelineCanvas::sectionTop + 8}; };
    const auto item = [&](const juce::String& label) {
        for (const auto& i : rig.menu.items()) if (i.text == label) return i;
        require(false, "section menu offers the swap");
        return rig.menu.items().front();
    };
    require(alien::test::run(rig.controller, {alien::command::AddSongSection{bar, 3 * bar, "Verse"}, alien::command::AddSongSection{4 * bar, 5 * bar, "Chorus"}}, "Set up sections")
            && alien::test::placeSongBars(rig.controller, 0, 0, 1, 1) && alien::test::placeSongBars(rig.controller, 1, 0, 4, 1),
            "prepare two sections with a clip each");
    rig.view.refresh();
    const auto before = rig.t();
    const auto startOf = [&](int row, std::int64_t tick) {
        return std::any_of(rig.t().regions.begin(), rig.t().regions.end(), [&](const tl::Region& r) { return r.row == row && r.start == tick; });
    };
    rig.rightClick(at(2 * bar));
    require(!item("Swap with previous section").enabled && item("Swap with next section").enabled, "the first section swaps only with the next");
    { auto done = rig.menu.done; done(item("Swap with next section").id); }
    require(rig.t().sections.size() == 2 && rig.t().sections[0].name == "Chorus" && rig.t().sections[0].start == bar && rig.t().sections[1].name == "Verse"
        && rig.t().sections[1].start == 3 * bar && startOf(1, bar) && startOf(0, 3 * bar) && rig.controller.undoLabel() == "Swap sections",
        "the menu swaps the section with the next one, clips and all");
    rig.controller.undo(); rig.view.refresh();
    require(rig.t() == before, "one Undo swaps them back");
    rig.rightClick(at(4 * bar + bar / 2));
    require(item("Swap with previous section").enabled && !item("Swap with next section").enabled, "the last section swaps only with the previous");
}

static void sectionFromSelectionChecks() {
    auto fixture = std::make_unique<Rig>();
    auto& rig = *fixture;
    rig.song();
    const auto at = juce::Point<int>{juce::roundToInt(rig.c.xForTick(bar)), TimelineCanvas::sectionTop + 8};
    const auto action = [&]() -> MenuEntry {
        for (const auto& item : rig.menu.items())
            if (item.text == "Create section from selected clips") return item;
        return {};
    };
    rig.rightClick(at);
    require(action().id != 0 && !action().enabled, "section creation requires selected clips");
    rig.c.setSelection({rig.id.b, rig.id.au});
    const auto before = rig.controller.document();
    rig.rightClick(at);
    const auto create = action();
    require(create.id != 0 && create.enabled, "the section strip offers creation from selected clips");
    rig.c.setSelection({rig.id.b});
    rig.menu.done(create.id);
    require(rig.t().sections.empty(), "a changed selection range invalidates the open command");
    rig.c.setSelection({rig.id.b, rig.id.au});
    rig.rightClick(at);
    rig.menu.done(action().id);
    require(rig.t().sections.size() == 1 && rig.t().sections.front().start == 0
        && rig.t().sections.front().end == 3 * bar && rig.t().loopStart == before.timeline.loopStart
        && rig.t().loopEnd == before.timeline.loopEnd && rig.t().loopEnabled == before.timeline.loopEnabled,
        "section spans the selected clips without changing the loop");
    require(rig.controller.undo() && alien::sameContent(before, rig.controller.document()),
        "one Undo removes the section and preserves the selected clips' content");
    require(rig.controller.redo(), "restore the section for resizing");
    rig.view.refresh();
    const auto beforeFit = rig.controller.document();
    const auto original = rig.t().sections.front();
    rig.c.setSelection({rig.id.b});
    rig.rightClick(at);
    const auto items = rig.menu.items();
    const auto fit = std::find_if(items.begin(), items.end(),
        [](const auto& item) { return item.text == "Fit section to selected clips"; });
    require(fit != items.end() && fit->enabled, "a section can fit to a different selection range");
    if (fit == items.end()) return;
    rig.menu.done(fit->id);
    auto expected = original;
    expected.start = bar;
    require(rig.t().sections.size() == 1 && rig.t().sections.front() == expected,
        "fitting changes the range and preserves section identity and appearance");
    require(rig.controller.undo() && alien::sameContent(beforeFit, rig.controller.document()),
        "one Undo restores the previous section range");
}

static void sectionClipSelectionChecks() {
    auto fixture = std::make_unique<Rig>();
    auto& rig = *fixture;
    rig.song();
    const auto at = [&](std::int64_t tick) {
        return juce::Point<int>{juce::roundToInt(rig.c.xForTick(tick)), TimelineCanvas::sectionTop + 8};
    };
    require(alien::test::run(rig.controller, {alien::command::AddSongSection{bar, 2 * bar, "Verse"},
        alien::command::AddSongSection{3 * bar, 4 * bar, "Empty"}}, "Set up sections"), "add a populated and an empty section");
    rig.c.setSelection({rig.id.a});
    rig.rightClick(at(bar + bar / 2));
    const auto items = rig.menu.items();
    const auto action = std::find_if(items.begin(), items.end(),
        [](const auto& item) { return item.text == "Select clips in section"; });
    require(action != items.end() && action->enabled, "the populated section offers clip selection");
    const auto undo = rig.controller.undoLabel();
    if (action != items.end()) rig.menu.done(action->id);
    require(rig.selectionIs({rig.id.b, rig.id.au}) && rig.controller.undoLabel() == undo,
        "section selection includes edge-crossing clips, skips adjacent clips and leaves Undo history intact");
    rig.rightClick(at(3 * bar + bar / 2));
    const auto emptyItems = rig.menu.items();
    const auto emptyAction = std::find_if(emptyItems.begin(), emptyItems.end(),
        [](const auto& item) { return item.text == "Select clips in section"; });
    require(emptyAction != emptyItems.end() && !emptyAction->enabled, "the empty section disables clip selection");
}

static void sectionViewChecks() {
    Rig rig; auto& c = rig.c;
    const auto at = [&](std::int64_t tick) { return juce::Point<int>{juce::roundToInt(c.xForTick(tick)), TimelineCanvas::sectionTop + 8}; };
    const auto choose = [&](const juce::String& label) {
        const auto list = rig.menu.items(); int id = 0;
        for (const auto& item : list) if (item.text == label && item.enabled) id = item.id;
        require(id != 0 && rig.menu.done != nullptr, "section menu exposes enabled action");
        auto done = rig.menu.done; done(id);
    };
    require(alien::command::CommandEngine(rig.controller).batch({alien::command::SetSongLoop{bar, 3 * bar, rig.controller.timeline().loopEnabled}}, "Set loop").changed, "prepare section loop range");
    rig.rightClick(at(0)); choose("Create section from loop");
    require(rig.t().sections.size() == 1 && rig.t().sections[0].start == bar && rig.t().sections[0].end == 3 * bar, "real section menu creates named loop range");
    const auto original = rig.t().sections[0];
    require(alien::test::run(rig.controller, {
        alien::command::AddSongChord{0, bar + bar / 2, 5, alien::ChordType::major},
        alien::command::AddSongChord{bar + bar / 2, 2 * bar, 11, alien::ChordType::minor7},
        alien::command::AddSongChord{2 * bar, 3 * bar, 0, alien::ChordType::major}}), "prepare section harmony");
    const auto beforeTranspose = rig.controller.document();
    rig.rightClick(at(2 * bar)); choose("Up one semitone");
    require(rig.t().chords[0].root == 5 && rig.t().chords[1].root == 0 && rig.t().chords[2].root == 1,
        "transpose wraps pitch classes and skips a chord crossing the boundary");
    rig.rightClick(at(2 * bar)); choose("Down one semitone");
    require(alien::sameContent(beforeTranspose, rig.controller.document()), "descending restores all chord properties");
    require(rig.controller.undo() && rig.controller.undo() && alien::sameContent(beforeTranspose, rig.controller.document()),
        "each progression transpose is one Undo step");
    require(rig.controller.undo(), "undo the chord fixture");
    rig.view.refresh();
    require(c.hitTest(at(2 * bar)).section == original.id && c.sectionBounds(original).getY() >= TimelineCanvas::sectionTop
        && c.sectionBounds(original).getBottom() <= TimelineCanvas::topHeight, "section strip draws and hit-tests independently of ruler");
    rig.controller.undo(); rig.view.refresh(); require(rig.t().sections.empty(), "one Undo removes section");
    rig.controller.redo(); rig.view.refresh(); require(rig.t().sections[0] == original, "Redo preserves section identity and range");
    rig.press(at(2 * bar)); require(!rig.seeks.empty() && rig.seeks.back() == bar, "section click seeks to start");
    const auto beforeZoom = rig.controller.document();
    const auto seekCount = rig.seeks.size();
    const auto priorScale = c.pixelsPerTick();
    rig.rightClick(at(2 * bar)); choose("Zoom to section");
    require(c.pixelsPerTick() > priorScale && c.scrollTicks() <= original.start
        && c.scrollTicks() + c.visibleTicks() >= original.end, "zoom frames the entire section");
    require(rig.seeks.size() == seekCount && c.cursorTick() == bar
        && alien::sameContent(beforeZoom, rig.controller.document()), "zoom leaves the play position and Song intact");
    c.zoomToFit();
    c.setCursor(2 * bar, false);
    rig.rightClick(at(2 * bar)); choose("Split section at play position");
    require(rig.t().sections.size() == 2 && rig.t().sections.front().id == original.id
        && rig.t().sections.front().end == 2 * bar && rig.t().sections.back().start == 2 * bar
        && rig.t().sections.back().end == original.end && rig.t().sections.back().name == original.name
        && rig.controller.undoLabel() == "Split Song section", "split creates two contiguous sections in one edit");
    const auto beforeJoin = rig.controller.document();
    rig.rightClick(at(bar + bar / 2)); choose("Join with next section");
    require(alien::sameContent(beforeZoom, rig.controller.document())
        && rig.controller.undoLabel() == "Join Song sections", "joining restores the original range without editing clips or the loop");
    require(rig.controller.undo() && alien::sameContent(beforeJoin, rig.controller.document()), "one Undo restores both sections");
    require(rig.controller.undo() && alien::sameContent(beforeZoom, rig.controller.document()), "Undo restores the original section");
    rig.view.refresh();
    rig.rightClick(at(2 * bar)); choose("Rename section..."); require(rig.asked, "section rename dialog opens");
    rig.answer("Chorus"); require(rig.t().sections[0].name == "Chorus", "section rename applies");
    rig.rightClick(at(2 * bar)); choose("Colour 6"); require(rig.t().sections[0].colour == 5, "section palette applies colour");
    rig.rightClick(at(2 * bar)); choose("Loop this section"); require(rig.t().loopEnabled && rig.t().loopStart == bar && rig.t().loopEnd == 3 * bar, "loop section enables exact exclusive range");
    rig.controller.undo(); rig.view.refresh(); require(!rig.t().loopEnabled, "loop section is one undo step");
    require(alien::command::CommandEngine(rig.controller).batch({alien::command::SetSongLoop{4 * bar, 6 * bar, rig.controller.timeline().loopEnabled}}, "Move loop").changed, "prepare section range edit");
    rig.rightClick(at(2 * bar)); choose("Use current loop as section range");
    require(rig.t().sections[0].start == 4 * bar && rig.t().sections[0].end == 6 * bar && rig.t().sections[0].id == original.id, "section range edit follows loop without changing identity");
    rig.rightClick(at(5 * bar)); choose("Delete section"); require(rig.t().sections.empty(), "section menu deletes range");
    rig.controller.undo(); rig.view.refresh(); const auto restored = rig.t().sections[0];
    const auto redo = rig.controller.redoLabel();
    require(!c.addSectionFromLoop("Overlap") && rig.controller.redoLabel() == redo, "overlap refusal preserves redo");
    rig.controller.setExternalBusy(true); require(!c.removeSection(restored, rig.controller.document().identityScope), "busy section deletion refuses"); rig.controller.setExternalBusy(false);
    const auto messageCount = rig.messages.size();
    rig.rightClick(at(5 * bar)); choose("Rename section..."); rig.answer("  ");
    require(rig.t().sections[0] == restored && rig.controller.redoLabel() == redo && rig.messages.size() > messageCount,
        "blank section rename reports refusal and preserves content and redo");
    rig.rightClick(at(5 * bar)); rig.asked = false;
    require(alien::test::run(rig.controller, {alien::command::EditSongSection{restored.id, restored.start, restored.end, "Changed", restored.colour}}), "change target while menu open");
    choose("Rename section..."); require(!rig.asked && rig.t().sections[0].name == "Changed", "stale section menu refuses changed content");
    rig.rightClick(at(5 * bar)); choose("Rename section..."); const auto answer = rig.answer;
    rig.controller.newProject(); rig.view.refresh(); answer("Late rename");
    require(rig.t().sections.empty(), "rename dialog refuses replaced project");
    rig.rightClick(at(0)); const auto pending = rig.menu.done;
    int add = 0; for (const auto& item : rig.menu.items()) if (item.text == "Create section from loop") add = item.id;
    require(alien::command::CommandEngine(rig.controller).batch({alien::command::SetSongLoop{bar, 2 * bar, rig.controller.timeline().loopEnabled}}, "New loop").changed, "change loop while create menu open");
    pending(add); require(rig.t().sections.empty(), "create menu refuses stale loop range");
}
