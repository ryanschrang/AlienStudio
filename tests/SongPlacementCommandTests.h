#include "PlaceSongClipFixture.h"
#pragma once
// NewSongClip (a new, empty clip on a Song lane) and MakeSongClipUnique (a Song clip gets its own copy of what it
// plays). TimelineViewTests drives the real double-click and menu item, which run these commands.
static void songPlacementCommandChecks() {
    namespace tl = alien::timeline;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto bar = tl::ticksPerBar;
    const auto& song = c.timeline();
    const auto& d = c.document();

    // A new clip takes a free cell of its track, which is selected.
    const auto before = c.document();
    const cmd::NewSongClip create{1, 2 * bar};
    const auto preview = commands.preview(cmd::Command{create});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && song.regions.empty(), "NewSongClip Preview changes no live state");
    const auto made = commands.execute(create);
    require(made.ok && made.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "New clip", "NewSongClip does what Preview said");
    require(song.regions.size() == 1 && song.regions[0].row == 1 && song.regions[0].start == 2 * bar && song.regions[0].playsCell()
            && d.selectedTrack == 1 && d.selectedScene == song.regions[0].source, "the clip is on the lane at the tick, and its cell is selected");
    const int firstScene = song.regions[0].source;
    const auto again = commands.execute(cmd::NewSongClip{1, 8 * bar});
    require(again.ok && again.changed && song.regions.size() == 2 && song.regions[1].source != firstScene, "a second new clip is a clip of its own");
    require(c.undo() && c.undo() && alien::sameContent(before, c.document()) && c.redo() && song.regions.size() == 1 && c.undo(), "each is one Undo step");
    for (const cmd::Command bad : {cmd::Command{cmd::NewSongClip{-1, 0}}, cmd::Command{cmd::NewSongClip{99, 0}}, cmd::Command{cmd::NewSongClip{tl::rackRowBase, 0}},
                                   cmd::Command{cmd::NewSongClip{0, -1}}}) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && !refused.changed && refused.error.isNotEmpty() && !commands.preview(bad).ok && alien::sameContent(before, c.document()), "a lane or tick that takes no new clip is refused");
    }

    // A MIDI cell placed twice: one placement gets a placement clip, and the other keeps the cell.
    alien::test::setNotes(c, 0, 0, patternWith(60), "Notes");
    std::uint32_t a = 0, b = 0;
    require(alien::test::placeSongClip(c,0, 0, 0, &a) && alien::test::placeSongClip(c,0, 0, 8 * bar, &b), "fixture: a cell placed twice");
    const auto shared = c.document();
    const cmd::MakeSongClipUnique unique{a};
    const auto uniquePreview = commands.preview(cmd::Command{unique});
    require(uniquePreview.ok && uniquePreview.changed && alien::sameContent(shared, c.document()), "MakeSongClipUnique Preview changes no live state");
    const auto own = commands.execute(unique);
    require(own.ok && own.changed && alien::sameContent(uniquePreview.after, c.document()) && c.undoLabel() == "Make placement unique", "MakeSongClipUnique does what Preview said");
    require(song.find(a)->ownsClip() && song.find(b)->playsCell() && song.find(b)->source == 0 && !c.placementShared(a) && !c.placementShared(b), "one placement owns a copy, and nothing is shared now");
    const auto twice = commands.execute(unique);
    require(!twice.ok && twice.error.contains("content of its own") && !commands.execute(cmd::MakeSongClipUnique{b}).ok, "a placement that shares nothing is refused");
    const auto gone = commands.execute(cmd::MakeSongClipUnique{9999});
    require(!gone.ok && gone.error.isNotEmpty(), "a Song clip that is not there is refused");
    require(c.undo() && alien::sameContent(shared, c.document()) && c.redo() && song.find(a)->ownsClip() && c.undo(), "it is one Undo step");

    // A pattern placement gets a rack pattern of its own, and the engine's rack follows.
    std::uint32_t p = 0;
    require(alien::test::placeSongClip(c,tl::rackRowBase, 0, 0, &p), "fixture: a pattern on the Song");
    const int patterns = c.channelRack().patternCount;
    const auto source = song.find(p)->rackClip;
    const auto forked = commands.execute(cmd::MakeSongClipUnique{p});
    require(forked.ok && forked.changed && c.channelRack().patternCount == patterns + 1 && song.find(p)->rackClip != source && song.find(p)->source == patterns, "a pattern placement plays a new pattern");
    require(c.undo() && c.channelRack().patternCount == patterns && song.find(p)->rackClip == source, "and Undo takes the pattern away");

    c.setExternalBusy(true);
    const auto busy = commands.execute(unique);
    const auto busyNew = commands.execute(create);
    c.setExternalBusy(false);
    require(!busy.ok && busy.error.contains("busy") && !busyNew.ok && song.find(a)->playsCell(), "a busy project refuses, and refusals change nothing");

    juce::String error;
    for (const cmd::Command command : {cmd::Command{cmd::NewSongClip{2, 3 * bar}}, cmd::Command{cmd::MakeSongClipUnique{7}}}) {
        const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
        require(parsed && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)) && parsed->index() == command.index(), "the Song placement commands round-trip through JSON");
    }
    require(cmd::describe(c.document(), cmd::NewSongClip{0, 0}).contains(d.tracks[0].name) && cmd::describe(c.document(), cmd::MakeSongClipUnique{a}).contains(juce::String(a)),
            "the descriptions name the track and the clip");
    {
        c.markAsNewBaseline(); const auto baseline = d; const auto history = historyOf(c);
        engine->arrangementMailbox.consume(); engine->rackMailbox.consume();
        const auto published = engine->arrangementMailbox.publishedCount();
        const std::vector<cmd::Command> edits{cmd::MakeSongClipUnique{a},cmd::MakeSongClipUnique{p},cmd::SetTrackVolume{0,.37}};
        const auto prediction = commands.preview(edits);
        require(prediction.ok && prediction.changed && alien::sameContent(baseline,d) && historyOf(c) == history
            && engine->arrangementMailbox.publishedCount() == published && !engine->rackMailbox.consume(),
            "MIDI/rack independence Preview leaves live sources, history and publications untouched");
        require(commands.batch(edits,"Fork Song sources and mix").changed && alien::sameContent(prediction.after,d)
            && song.find(a)->ownsClip() && song.find(b)->playsCell() && song.find(p)->rackClip != source
            && d.clip(0,0).notes().notes[0].pitch == 60 && d.channelRack.patternCount == baseline.channelRack.patternCount + 1
            && d.rackMatchesLibrary() && engine->tracks[0].gain.load() == .37f,
            "mixed independence batch matches Preview and preserves the original shared sources");
        engine->arrangementMailbox.consume(); const auto* heard = engine->arrangementMailbox.current();
        const auto* rackHeard = engine->rackMailbox.consume();
        require(engine->arrangementMailbox.publishedCount() == published + 1 && heard
            && heard->timeline.find(a)->clip == song.find(a)->clip && heard->timeline.find(p)->rackClip == song.find(p)->rackClip
            && rackHeard && rackHeard->indexOfClip(song.find(p)->rackClip) >= 0,
            "accepted transaction publishes one Song snapshot and its forked rack source");
        require(c.undo() && !c.canUndo() && alien::sameContent(baseline,d)
            && engine->tracks[0].gain.load() == static_cast<float>(baseline.tracks[0].settings.gain),
            "one Undo restores both source bindings and live mix");
        engine->arrangementMailbox.consume(); engine->rackMailbox.consume();
        const auto redo = historyOf(c); const auto restoredPublications = engine->arrangementMailbox.publishedCount();
        const auto noop = commands.execute(cmd::SetTrackVolume{0,baseline.tracks[0].settings.gain});
        const auto late = commands.batch({edits[1],edits[2],cmd::MakeSongClipUnique{0}},"Refused fork");
        c.setExternalBusy(true); const auto busy = commands.batch(edits,"Busy fork"); c.setExternalBusy(false);
        engine->recording.phase.store(alien::RecordControls::countIn);
        const auto counting = commands.batch({edits[2],edits[0]},"Count-in fork"); engine->recording.phase.store(alien::RecordControls::idle);
        require(noop.ok && !noop.changed && !late.ok && late.failedCommand == 2 && !busy.ok && !counting.ok
            && alien::sameContent(baseline,d) && historyOf(c) == redo
            && engine->tracks[0].gain.load() == static_cast<float>(baseline.tracks[0].settings.gain)
            && engine->arrangementMailbox.publishedCount() == restoredPublications && !engine->rackMailbox.consume(),
            "no-op and late/busy/count-in refusal preserve redo, source ownership and live publication");
        require(c.redo() && alien::sameContent(prediction.after,d) && engine->tracks[0].gain.load() == .37f,
            "Redo restores the accepted independent sources and mix");
    }
}

static void harmonicMidiCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    cmd::CommandEngine commands(controller);
    constexpr auto beat = alien::PianoRollPattern::ticksPerStep * 4;
    require(alien::test::run(controller, {cmd::AddSongChord{0, 2 * beat, 0, alien::ChordType::major},
                                     cmd::AddSongChord{3 * beat, 5 * beat, 7, alien::ChordType::major},
                                     cmd::AddSongSection{beat, 4 * beat, "Verse"}}, "Harmony"), "prepare harmonic surfaces");
    controller.markAsNewBaseline();
    const auto before = controller.document();
    const auto target = before.trackId(alien::TrackRole::session, 0);
    const auto section = before.timeline.sections.front();
    alien::song_placement::SectionProgression source{section, before.timeline.chordsOverlapping(section.start, section.end)};
    cmd::PlaceHarmonicMidi place{before.identityScope, target, source};
    const auto prediction = commands.preview(place);
    require(prediction.ok && prediction.changed && controller.timeline().regions.empty() && !controller.canUndo(),
        "harmonic preview does not change the document or history");
    require(commands.execute(place).changed && controller.timeline().regions == prediction.after.timeline.regions,
        "harmonic execute creates the same placement as preview");
    const auto region = controller.timeline().regions.front();
    const auto notes = controller.document().contentOf(alien::library::ClipId{region.clip}).pattern;
    require(region.start == beat && region.end() == 4 * beat && notes->notes.size() == 6
        && notes->notes[0].pitch == 60 && notes->notes[0].lengthSteps == 4
        && notes->notes[3].pitch == 67 && notes->notes[3].startStep == 8,
        "section clips both chord edges and preserves the gap");
    require(controller.undoLabel() == "Create section progression MIDI" && commands.undo()
        && controller.timeline().regions.empty(), "one Undo removes only the placement");
    source.chords.pop_back();
    require(!commands.execute(cmd::PlaceHarmonicMidi{before.identityScope, target, source}).ok
        && controller.canRedo(), "stale section chord data refuses and preserves Redo");
    require(commands.redo() && controller.timeline().regions.front() == region, "Redo restores the exact placement");

    // Styles (T2-04): the same section as a rising sixteenth-note arpeggio, or as its roots held low as a bass line.
    require(commands.undo() && controller.timeline().regions.empty(), "clear the destination for the styles");
    source.chords = before.timeline.chordsOverlapping(section.start, section.end);
    const auto pitchesOf = [&] {
        const auto& r = controller.timeline().regions.front();
        const auto clip = controller.document().contentOf(alien::library::ClipId{r.clip}).pattern;
        std::vector<std::pair<double, int>> at;
        for (std::size_t i = 0; i < clip->notes.size(); ++i) at.emplace_back(clip->notes[i].startStep, clip->notes[i].pitch);
        std::sort(at.begin(), at.end());
        return at;
    };
    require(commands.execute(cmd::PlaceHarmonicMidi{before.identityScope, target, source, alien::song_placement::HarmonicStyle::arpeggio}).changed,
            "an arpeggio places");
    require(pitchesOf() == std::vector<std::pair<double, int>>{{0, 60}, {1, 64}, {2, 67}, {3, 60}, {8, 67}, {9, 71}, {10, 74}, {11, 67}},
            "the arpeggio rises through each chord's tones a sixteenth at a time, and keeps the gap");
    require(controller.document().library.clip(alien::library::ClipId{controller.timeline().regions.front().clip})->info.name.find("arpeggio") != std::string::npos,
            "the clip is named for its style");
    require(commands.undo() && commands.execute(cmd::PlaceHarmonicMidi{before.identityScope, target, source, alien::song_placement::HarmonicStyle::bass}).changed,
            "a bass line places");
    require(pitchesOf() == std::vector<std::pair<double, int>>{{0, 36}, {8, 43}}, "the bass line holds each chord's root two octaves below middle C");
    require(commands.undo() && controller.timeline().regions.empty(), "each style is one Undo step");
    const cmd::PlaceHarmonicMidi pulse{before.identityScope, target, source, alien::song_placement::HarmonicStyle::pulses};
    const auto predicted = commands.preview(pulse);
    require(predicted.ok && commands.execute(pulse).changed, "chord pulses place as one edit");
    require(predicted.after.timeline.regions == controller.timeline().regions, "pulse Preview predicts the same region");
    require(pitchesOf() == std::vector<std::pair<double, int>>{
        {0, 60}, {0, 64}, {0, 67}, {2, 60}, {2, 64}, {2, 67},
        {8, 67}, {8, 71}, {8, 74}, {10, 67}, {10, 71}, {10, 74}},
        "pulses repeat the full chord on eighth notes and keep the gap");
    const auto clip = controller.document().contentOf(
        alien::library::ClipId{controller.timeline().regions.front().clip}).pattern;
    const auto previewClip = predicted.after.contentOf(
        alien::library::ClipId{predicted.after.timeline.regions.front().clip}).pattern;
    require(previewClip && previewClip->notes.size() == clip->notes.size(), "Preview predicts the same pulse note count");
    for (std::size_t i = 0; i < clip->notes.size(); ++i) {
        const auto& actual = clip->notes[i];
        const auto& expected = previewClip->notes[i];
        require(actual.lengthSteps == 1.0 && actual.pitch == expected.pitch
            && actual.startStep == expected.startStep && actual.lengthSteps == expected.lengthSteps
            && actual.velocity == expected.velocity, "Preview predicts each sixteenth-note pulse");
    }
    require(commands.undo() && controller.timeline().regions.empty(), "Undo removes the entire pulse clip");
    const cmd::PlaceHarmonicMidi descending{before.identityScope, target, source,
        alien::song_placement::HarmonicStyle::descendingArpeggio};
    require(commands.execute(descending).changed, "descending arpeggio places");
    require(pitchesOf() == std::vector<std::pair<double, int>>{
        {0, 67}, {1, 64}, {2, 60}, {3, 67}, {8, 74}, {9, 71}, {10, 67}, {11, 74}},
        "descending arpeggio starts high, wraps low to high, and preserves gaps");
    require(commands.undo() && controller.timeline().regions.empty(), "one Undo removes the descending arpeggio");

    const cmd::PlaceHarmonicMidi upDown{before.identityScope, target, source,
        alien::song_placement::HarmonicStyle::upDownArpeggio};
    require(commands.execute(upDown).changed, "up-down arpeggio places");
    require(pitchesOf() == std::vector<std::pair<double, int>>{
        {0, 60}, {1, 64}, {2, 67}, {3, 64}, {8, 67}, {9, 71}, {10, 74}, {11, 71}},
        "up-down arpeggio turns without repeating the top note and restarts after a gap");
    require(commands.undo() && controller.timeline().regions.empty(), "one Undo removes the up-down arpeggio");
    const cmd::PlaceHarmonicMidi octaveBass{before.identityScope, target, source,
        alien::song_placement::HarmonicStyle::octaveBass};
    require(commands.execute(octaveBass).changed, "octave bass places");
    require(pitchesOf() == std::vector<std::pair<double, int>>{{0, 36}, {2, 48}, {8, 43}, {10, 55}},
        "octave bass alternates on eighth notes and restarts low after a gap");
    require(commands.undo() && controller.timeline().regions.empty(), "one Undo removes the octave bass");



}
