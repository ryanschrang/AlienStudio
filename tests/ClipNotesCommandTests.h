#include "PlaceSongClipFixture.h"
#pragma once
// SetClipNotes and SetPlacementClipNotes: the piano roll's note edits to a Session MIDI clip and to a Song placement
// clip. MainComponent runs one per piano-roll change under the gesture's coalescing key; these checks run them the
// same way.
static void clipNotesCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& d = c.document();
    const auto notes = [](int pitch) { return std::make_shared<const alien::PianoRollPattern>(patternWith(pitch)); };
    const auto pitchAt = [&](int track, int scene) { return d.clip(track, scene).notes().notes.size() > 0 ? d.clip(track, scene).notes().notes[0].pitch : -1; };
    alien::test::setNotes(c, 0, 0, patternWith(60), "Notes");
    require(c.copyCell(0, 0) && alien::command::CommandEngine(c).execute(alien::command::PasteLinkedClip{1, 0}).changed, "a linked copy of the clip");
    c.markAsNewBaseline();

    // One edit: Preview changes nothing live, execute does what Preview said under "Edit notes", and Undo and Redo work.
    {
        const auto before = c.document();
        const auto history = historyOf(c);
        const cmd::SetClipNotes edit{0, 0, notes(64)};
        const auto preview = commands.preview(cmd::Command{edit});
        require(preview.ok && preview.changed && historyOf(c) == history && alien::sameContent(before, c.document()) && pitchAt(0, 0) == 60,
                "SetClipNotes Preview changes no live state");
        const auto result = commands.batch({edit}, "Edit notes", "roll-notes-1");
        require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Edit notes" && pitchAt(0, 0) == 64,
                "SetClipNotes does what Preview said");
        require(pitchAt(1, 0) == 64, "a linked cell hears the new notes too");
        require(engine->requestedPianoRollClip[0].load() == 0, "the edited clip is queued to play, so the edit is heard");
        require(c.undo() && alien::sameContent(before, c.document()) && pitchAt(0, 0) == 60 && pitchAt(1, 0) == 60, "Undo puts the notes back");
        require(c.redo() && pitchAt(0, 0) == 64, "Redo does it again");
        require(c.undo(), "back to the baseline");
    }

    // A gesture: every change runs under one key, so the whole gesture is one Undo step; the next gesture is another.
    {
        const auto before = c.document();
        for (const int pitch : {61, 62, 63})
            require(commands.batch({cmd::SetClipNotes{0, 0, notes(pitch)}}, "Edit notes", "roll-notes-7").changed, "a change in the gesture");
        require(pitchAt(0, 0) == 63, "the gesture's last change is what the clip holds");
        require(commands.batch({cmd::SetClipNotes{0, 0, notes(65)}}, "Edit notes", "roll-notes-8").changed && pitchAt(0, 0) == 65, "the next gesture");
        require(c.undo() && pitchAt(0, 0) == 63, "the next gesture is a step of its own");
        require(c.undo() && alien::sameContent(before, c.document()), "a gesture of three changes is one Undo step");
    }

    // Unchanged notes change nothing and make no Undo step.
    {
        const auto history = historyOf(c);
        const auto same = commands.execute(cmd::SetClipNotes{0, 0, notes(60)});
        require(same.ok && !same.changed && historyOf(c) == history, "the notes the clip already has are no edit");
    }

    // Several clips edited together (multi-clip editing) are one batch and one Undo step.
    {
        alien::test::setNotes(c, 2, 0, patternWith(48), "Notes");
        const auto before = c.document();
        const auto both = commands.batch({cmd::SetClipNotes{0, 0, notes(67)}, cmd::SetClipNotes{2, 0, notes(50)}}, "Edit notes", "roll-notes-9");
        require(both.ok && both.changed && pitchAt(0, 0) == 67 && pitchAt(2, 0) == 50, "a multi-clip edit changes every clip");
        require(c.undo() && alien::sameContent(before, c.document()), "and is one Undo step");
    }

    // A Session envelope edits the source once, including linked cells.
    {
        const auto before = c.document();
        auto edited = std::make_shared<alien::PianoRollPattern>(d.clip(0, 0).notes());
        edited->velocityEnvelope.points = {{0, .5f}, {960, 1.5f}};
        edited->ccEnvelope.points = {{0, 0.0f}, {960, 1.0f}};
        const cmd::SetClipNotes command{0, 0, edited};
        require(commands.preview(command).changed && alien::sameContent(before, c.document()), "envelope preview is isolated");
        require(commands.batch({command}, "Edit MIDI envelope").changed
            && d.clip(0, 0).notes().velocityEnvelope == d.clip(1, 0).notes().velocityEnvelope
            && d.clip(1, 0).notes().ccEnvelope == edited->ccEnvelope,
            "linked cells share MIDI envelopes");
        require(!commands.execute(command).changed && c.undo() && alien::sameContent(before, c.document()),
            "identical envelope is a no-op and Undo restores the linked source");
        require(c.redo() && d.clip(1, 0).notes().ccEnvelope == edited->ccEnvelope && c.undo(), "Redo restores both linked cells");
    }

    // Taking every note out of a clip clears its cell, as the piano roll always has.
    {
        const auto blank = std::make_shared<const alien::PianoRollPattern>();
        require(commands.execute(cmd::SetClipNotes{2, 0, blank}).changed && d.clip(2, 0).isEmpty(), "no notes at the blank length clears the cell");
        require(c.undo() && pitchAt(2, 0) == 48, "Undo brings the clip back");
    }

    // A Song placement clip: every Song clip playing it hears the new notes.
    {
        std::uint32_t a = 0, b = 0;
        alien::test::setNotes(c, 2, 1, patternWith(55), "Notes");
        require(alien::test::placeSongClip(c,2, 1, 0, &a) && alien::test::placeSongClip(c,2, 1, 8 * alien::timeline::ticksPerBar, &b) && alien::command::CommandEngine(c).execute(alien::command::MakeSongClipUnique{a}).changed, "a placement clip");
        require(commands.execute(cmd::DuplicateSongClips{{a}}).changed, "a second Song clip playing it");
        const auto placement = d.timeline.find(a)->clip;
        std::vector<std::uint32_t> playing;
        for (const auto& r : d.timeline.regions) if (r.clip == placement) playing.push_back(r.id);
        require(playing.size() == 2, "two Song clips play the placement clip");
        const auto before = c.document();
        const auto history = historyOf(c);
        const auto pan = engine->tracks[2].pan.load();
        require(engine->arrangementMailbox.consume() != nullptr, "consume the initial Song snapshot without running audio");
        const cmd::SetPlacementClipNotes edit{placement, notes(70)};
        const std::vector<cmd::Command> edits{edit, cmd::SetTrackPan{2, .25}};
        const auto preview = commands.preview(edits);
        require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && historyOf(c) == history
            && engine->arrangementMailbox.consume() == nullptr && engine->tracks[2].pan.load() == pan,
            "placement notes and mixer Preview changes no live state");
        require(commands.batch(edits, "Edit notes and pan").changed && alien::sameContent(preview.after, c.document())
            && c.undoLabel() == "Edit notes and pan" && engine->tracks[2].pan.load() == .25f,
            "placement notes and mixer batch does what Preview said");
        for (const auto id : playing) require(d.placementContent(*d.timeline.find(id)).notes().notes[0].pitch == 70, "every Song clip playing it hears the notes");
        require(pitchAt(2, 1) == 55, "the Session cell it came from keeps its notes");
        const auto* published = engine->arrangementMailbox.consume();
        require(published && alien::ArrangementMailbox::validSnapshot(*published)
            && published->clipFor(*d.timeline.find(playing[0]), 2).pattern->notes[0].pitch == 70
            && published->clipFor(*d.timeline.find(playing[1]), 2).pattern->notes[0].pitch == 70,
            "the engine Song snapshot resolves both placements to the edited source");
        require(c.undo() && alien::sameContent(before, c.document()) && engine->tracks[2].pan.load() == pan,
            "one Undo restores shared notes and mixer pan together");
        const auto* restored = engine->arrangementMailbox.consume();
        require(restored && restored->clipFor(*d.timeline.find(playing[0]), 2).pattern->notes[0].pitch == 55,
            "Undo publishes the original placement source");
        const auto redo = historyOf(c);
        const auto unchanged = commands.execute(cmd::SetPlacementClipNotes{placement, notes(55)});
        require(unchanged.ok && !unchanged.changed && historyOf(c) == redo && engine->arrangementMailbox.consume() == nullptr,
            "unchanged shared notes preserve redo without publication");
        const auto refused = commands.batch({cmd::SetPlacementClipNotes{placement, notes(72)}, cmd::SetTrackPan{99, .5}}, "Refused notes");
        require(!refused.ok && refused.failedCommand == 1 && alien::sameContent(before, c.document()) && historyOf(c) == redo
            && engine->tracks[2].pan.load() == pan && engine->arrangementMailbox.consume() == nullptr,
            "late mixer refusal preserves shared notes, pan, Song publication and redo");
        c.setExternalBusy(true);
        const auto busy = commands.execute(edit);
        c.setExternalBusy(false);
        require(!busy.ok && busy.error.contains("busy") && alien::sameContent(before, c.document()) && historyOf(c) == redo
            && engine->arrangementMailbox.consume() == nullptr, "busy placement note edits preserve document, publication and redo");
        require(c.redo() && alien::sameContent(preview.after, c.document()) && engine->tracks[2].pan.load() == .25f,
            "Redo still restores the complete accepted note and mixer batch");
        require(c.undo() && alien::sameContent(before, c.document()), "restore the original placement fixture");
    }

    // Refusals change nothing and say why.
    {
        const auto before = c.document();
        const auto history = historyOf(c);
        const auto says = [&](const cmd::Command& command, const char* why) {
            const auto preview = commands.preview(command);
            const auto result = commands.execute(command);
            require(!preview.ok && !result.ok && result.error == preview.error && result.error.contains(why) && !result.changed, why);
        };
        says(cmd::SetClipNotes{0, 0, nullptr}, "not notes");
        says(cmd::SetClipNotes{99, 0, notes(60)}, "no Session cell");
        says(cmd::SetClipNotes{0, 99, notes(60)}, "no Session cell");
        says(cmd::SetPlacementClipNotes{0x7777, notes(60)}, "No Song clip plays");
        says(cmd::SetPlacementClipNotes{0x7777, nullptr}, "not notes");
        require(alien::sameContent(before, c.document()) && historyOf(c) == history, "refusals change nothing");

        auto frozen = c.document();
        frozen.tracks[0].settings.freezeScene = 0;
        require(cmd::applyTo(frozen, cmd::SetClipNotes{0, 0, notes(72)}).contains("Unfreeze track 1"), "a frozen track's clip takes no note edit");
        require(cmd::applyTo(frozen, cmd::SetClipNotes{2, 0, notes(72)}).isEmpty(), "another track's clip still does");

        c.setExternalBusy(true);
        const auto busy = commands.execute(cmd::SetClipNotes{0, 0, notes(72)});
        c.setExternalBusy(false);
        require(!busy.ok && busy.error.contains("busy") && pitchAt(0, 0) == 60, "a busy project refuses a note edit");

        require(alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{1, 1, c.channelRack().clips[0]}).changed, "a cell holding a rack clip");
        const auto rackBefore = c.document();
        says(cmd::SetClipNotes{1, 1, notes(60)}, "Channel Rack");
        require(alien::sameContent(rackBefore, c.document()), "the rack cell is left alone");
    }

    // No script form: the notes exist only as data.
    juce::String error;
    for (const auto* name : {"SetClipNotes", "SetPlacementClipNotes"}) {
        error.clear();
        require(!cmd::parse(name, juce::JSON::parse(R"({"track": 0, "scene": 0})"), error) && error.contains("cannot be written"), "note sequences have no script form");
    }
    require(cmd::describe(c.document(), cmd::SetClipNotes{0, 1, notes(60)}) == "Set the notes of the clip on track 1, scene 2 (1 note)", "SetClipNotes describes itself");
    require(cmd::describe(c.document(), cmd::SetPlacementClipNotes{9, notes(60)}).contains("placement clip 9"), "SetPlacementClipNotes describes itself");
    require(cmd::label(cmd::Command{cmd::SetClipNotes{}}) == "Edit notes" && cmd::label(cmd::Command{cmd::SetPlacementClipNotes{}}) == "Edit notes",
            "both keep the piano roll's Undo name");
}
