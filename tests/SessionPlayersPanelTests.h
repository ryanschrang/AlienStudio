#pragma once
#include "SessionPlayerTests.h"
#include "SessionPlayersPanel.h"
#include "LoopParts.h"

// PLAYER-01: a Session Player's part in a real project, and the window that asks for it.
namespace sessionplayertests {

static void drumsOnAChosenTrack();
static void partsOnAKitTrack();
static void project() {
    ToneEngine engine;
    ProjectController c(engine);
    command::CommandEngine commands(c);
    require(commands.batch({command::AddSongChord{0, 2 * bar, 9, ChordType::minor}, command::AddSongChord{2 * bar, 4 * bar, 5, ChordType::major}}, "Chords").ok, "chords for the players");
    const auto& d = c.document();
    const int tracks = d.trackCount();
    sp::Placed placed;
    sp::Settings s;
    s.player = sp::Player::bass;
    require(sp::place(c, 0, 4 * bar, s, std::nullopt, {}, false, placed).isEmpty(), "the bassist gets a new track");
    require(d.trackCount() == tracks + 1 && d.tracks.back().name == "Bass" && placed.clips.size() == 1 && placed.still(d) && c.undoLabel() == "Add session player", "one clip on a named track");
    const auto& region = *d.timeline.find(placed.clips[0]);
    require(region.start == 0 && region.length == 4 * bar && region.row == tracks, "the clip covers the range");
    const auto first = d.placementContent(region).notes();
    require(!first.notes.empty() && first.valid(), "the clip has the notes");

    auto next = s;
    next.take = 2;
    require(sp::place(c, 0, 4 * bar, next, std::nullopt, {}, true, placed).isEmpty() && d.trackCount() == tracks + 1 && placed.clips.size() == 1, "another take stays on the track");
    const auto second = d.placementContent(*d.timeline.find(placed.clips[0])).notes();
    const bool same = std::equal(first.notes.begin(), first.notes.end(), second.notes.begin(), second.notes.end(), [](const PianoRollNote& a, const PianoRollNote& b) {
        return a.pitch == b.pitch && a.startStep == b.startStep && a.lengthSteps == b.lengthSteps && a.velocity == b.velocity; });
    require(!same && c.undoLabel() == "New take from session player", "...and plays something else");
    c.undo();
    require(!placed.still(d) && sp::place(c, 0, 4 * bar, next, std::nullopt, {}, true, placed).isNotEmpty(), "a take that was undone is not replaced");
    const auto track = d.trackId(TrackRole::session, tracks);
    require(sp::place(c, 3 * bar, 4 * bar, s, track, {}, false, placed).contains("already has clips"), "clips that are there are never written over");
    require(sp::place(c, 4 * bar, 8 * bar, s, track, {}, false, placed).contains("no chords"), "a bassist needs chords");
    s.player = sp::Player::drums;
    const auto steps = d.timeline.regions.size();
    require(sp::place(c, 4 * bar, 8 * bar, s, track, {}, false, placed).contains("synth sound") && d.timeline.regions.size() == steps
                && d.tracks.back().settings.instrument == 0, "drums are not written as notes of a synth track that has other clips");
    c.undo();
    require(d.trackCount() == tracks && d.timeline.regions.empty(), "each part is one Undo step");
    for (int style = 0; style < 6; ++style)
        for (const auto player : {sp::Player::bass, sp::Player::keys}) require(sp::soundPreset(player, static_cast<sp::Style>(style)) >= 0, "every sound exists");
    drumsOnAChosenTrack();
    partsOnAKitTrack();
}

static void window() {
    ToneEngine engine;
    ProjectController c(engine);
    int changes = 0;
    const juce::File pack(ALIEN_STARTER_PACK_DIR);
    for (int style = 0; style < 6; ++style)
        for (const auto& pad : sp::kitFor(static_cast<sp::Style>(style))) require(sp::kitFile(pack, pad).existsAsFile(), "every drum sound is in the Starter Pack");
    sp::Panel panel(c, [&] { ++changes; }, pack);
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : panel.getChildren()) if (component->getName() == name) return component;
        require(false, "session player control exists");
        return nullptr;
    };
    auto* player = dynamic_cast<juce::ComboBox*>(child("Player"));
    auto* style = dynamic_cast<juce::ComboBox*>(child("Style"));
    auto* range = dynamic_cast<juce::ComboBox*>(child("Play in"));
    auto* track = dynamic_cast<juce::ComboBox*>(child("Track"));
    auto* fills = dynamic_cast<juce::ComboBox*>(child("Drum fills"));
    auto* add = dynamic_cast<juce::Button*>(child("Add part"));
    auto* take = dynamic_cast<juce::Button*>(child("Another take"));
    auto* status = dynamic_cast<juce::Label*>(child("Session player status"));
    const auto click = [](juce::Button* b) { b->triggerClick(); pump(30); };
    const auto& d = c.document();
    const int tracks = d.trackCount();
    auto* follow = dynamic_cast<juce::ComboBox*>(child("Follow"));
    require(follow->getNumItems() == tracks + 1 && follow->getSelectedId() == 1, "it follows only the chords until told otherwise");
    require(add->isEnabled() && !take->isEnabled() && fills->isEnabled() && track->getNumItems() == tracks + 1, "it opens with a drummer and a new track");
    require(command::CommandEngine(c).execute(command::AddSongSection{2 * bar, 4 * bar, "Verse", 0}).ok, "a section");
    panel.refresh();
    require(range->getNumItems() == 3 && range->getItemText(2) == "Section: Verse", "the sections can be chosen");
    range->setSelectedId(3, juce::sendNotificationSync);
    style->setSelectedId(5, juce::sendNotificationSync);   // jazz
    require(panel.settings().swing == 100, "a style brings its usual swing");
    click(add);
    for (int i = 0; i < 200 && changes == 0; ++i) pump(20);
    require(changes == 1 && d.trackCount() == tracks + 1 && d.tracks.back().name == "Drums" && d.tracks.back().settings.instrument == 1, "a drum track is added");
    const auto& pads = d.tracks.back().drumAssets;
    require(pads[0] && pads[2] && pads[6] && pads[15] && status->getText() == "Added to \"Drums\".", "with its sounds");
    const auto placed = panel.lastPlaced();
    require(placed.clips.size() == 1 && d.timeline.find(placed.clips[0])->start == 2 * bar && d.timeline.find(placed.clips[0])->length == 2 * bar, "in the section");
    require(take->isEnabled(), "another take can follow");
    click(take);
    require(changes == 2 && d.trackCount() == tracks + 1 && panel.settings().take == 2 && panel.lastPlaced().clips != placed.clips && status->getText().startsWith("Take 2"), "another take replaces it");
    c.undo(); c.undo();
    require(d.trackCount() == tracks && d.timeline.regions.empty(), "two Undo steps take both back");
    panel.refresh();
    require(!take->isEnabled(), "nothing is left to replace");
    player->setSelectedId(3, juce::sendNotificationSync);
    require(!fills->isEnabled(), "fills are the drummer's");
    click(add);
    require(changes == 2 && status->getText().contains("no chords"), "the window says why nothing happened");

    // An empty track chosen for the drummer gets the kit and its sounds.
    player->setSelectedId(1, juce::sendNotificationSync);
    range->setSelectedId(1, juce::sendNotificationSync);
    track->setSelectedId(2, juce::sendNotificationSync);
    changes = 0;
    click(add);
    for (int i = 0; i < 200 && changes == 0; ++i) pump(20);
    require(changes == 1 && d.trackCount() == tracks && d.tracks[0].settings.instrument == 1 && d.tracks[0].drumAssets[0] && d.tracks[0].drumAssets[6],
            "the chosen empty track plays the drum kit");
    c.undo();
    changes = 2;
    player->setSelectedId(3, juce::sendNotificationSync);
    track->setSelectedId(1, juce::sendNotificationSync);
    panel.refresh();

    // No Starter Pack: the part is still written, and the window says the pads are empty.
    sp::Panel bare(c, {}, juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("no such starter pack"));
    for (auto* component : bare.getChildren()) if (component->getName() == "Add part") click(dynamic_cast<juce::Button*>(component));
    require(d.trackCount() == tracks + 1 && !d.tracks.back().drumAssets[0], "no Starter Pack, no sounds");
    for (auto* component : bare.getChildren()) if (component->getName() == "Session player status") require(dynamic_cast<juce::Label*>(component)->getText().contains("pads are empty"), "...and it says so");
}

// A drummer on a track the user picks plays a drum kit there, never the track's synth sound.
static void drumsOnAChosenTrack() {
    ToneEngine engine;
    ProjectController c(engine);
    command::CommandEngine commands(c);
    const auto& d = c.document();
    const auto first = d.trackId(TrackRole::session, 0);
    require(d.tracks[0].settings.instrument == 0, "a new project's first track is a synth track");
    sp::Placed placed;
    require(sp::place(c, 0, 4 * bar, {}, first, {}, false, placed).isEmpty() && d.tracks[0].settings.instrument == 1, "an empty synth track becomes a drum kit");
    sp::Settings next;
    next.take = 2;
    require(sp::place(c, 0, 4 * bar, next, first, {}, true, placed).isEmpty() && d.tracks[0].settings.instrument == 1, "another take stays on the kit");
    c.undo(); c.undo();
    require(d.tracks[0].settings.instrument == 0 && d.timeline.regions.empty(), "one Undo step gives the track its sound back");
    require(commands.execute(command::AddSongChord{0, 4 * bar, 9, ChordType::minor}).ok, "a chord");
    sp::Settings keys;
    keys.player = sp::Player::keys;
    require(sp::place(c, 0, 4 * bar, keys, first, {}, false, placed).isEmpty(), "keys on the first track");
    require(sp::place(c, 0, 4 * bar, {}, first, {}, true, placed).isEmpty() && d.tracks[0].settings.instrument == 1,
            "a drum take in place of the only clips of a synth track turns it into a kit");
}

// A bassist or keys player on a drum kit track would hit its pads, so an empty one takes the part's synth sound and one
// with other clips is left alone.
static void partsOnAKitTrack() {
    ToneEngine engine;
    ProjectController c(engine);
    command::CommandEngine commands(c);
    const auto& d = c.document();
    const auto first = d.trackId(TrackRole::session, 0);
    require(commands.batch({command::SetTrackSound{0, 0, true}, command::AddSongChord{0, 8 * bar, 9, ChordType::minor}}, "Kit and chords").ok, "an empty kit track");
    for (const auto player : {sp::Player::bass, sp::Player::keys}) {
        sp::Settings s;
        s.player = player;
        sp::Placed placed;
        require(sp::place(c, 0, 4 * bar, s, first, {}, false, placed).isEmpty() && d.tracks[0].settings.instrument == 0
                    && d.tracks[0].settings.preset == sp::soundPreset(player, s.style), "an empty kit track takes the part's synth sound");
        c.undo();
        require(d.tracks[0].settings.instrument == 1 && d.timeline.regions.empty(), "one Undo step gives the track its kit back");
    }
    sp::Placed placed;
    require(sp::place(c, 0, 4 * bar, {}, first, {}, false, placed).isEmpty(), "a drum take on the kit");
    sp::Settings bass;
    bass.player = sp::Player::bass;
    sp::Placed other;
    require(sp::place(c, 4 * bar, 8 * bar, bass, first, {}, false, other).contains("drum kit") && d.tracks[0].settings.instrument == 1
                && d.timeline.regions.size() == 1, "a bass part is not written on the pads of a kit track with other clips");
    require(sp::place(c, 0, 4 * bar, bass, first, {}, true, placed).isEmpty() && d.tracks[0].settings.instrument == 0,
            "a bass take in place of the only clips of a kit track turns it into a synth track");
    c.undo();
    c.undo();
    alien::Patch patch = alien::presets[3];
    patch.cutoff = 2345;
    require(commands.batch({command::SetTrackUserPatch{0, 3, patch}, command::SetTrackSound{0, 0, true}}, "Own patch under a kit").ok, "a kit over the person's own patch");
    require(sp::place(c, 0, 4 * bar, bass, first, {}, false, placed).contains("own synth patch") && d.tracks[0].settings.instrument == 1
                && d.tracks[0].settings.usesCustomPatch && d.timeline.regions.empty(), "the person's own patch is not thrown away");
}

// Following a track in a real project.
static void followingTrack() {
    ToneEngine engine;
    ProjectController c(engine);
    command::CommandEngine commands(c);
    require(commands.batch({command::AddSongChord{0, 4 * bar, 9, ChordType::minor}}, "Chords").ok, "chords to follow");
    const auto& d = c.document();
    sp::Placed drums;
    require(sp::place(c, 0, 4 * bar, {}, std::nullopt, {}, false, drums).isEmpty(), "a drummer to follow");
    const auto rows = d.trackCount();
    sp::Settings bass;
    bass.player = sp::Player::bass;
    const int drumRow = d.trackSlot(drums.track, TrackRole::session);
    const auto rhythm = sp::onsetsOf(d, drumRow, 0, 4 * bar);
    require(!rhythm.empty() && rhythm.front() == 0 && std::is_sorted(rhythm.begin(), rhythm.end())
                && std::adjacent_find(rhythm.begin(), rhythm.end()) == rhythm.end(), "the track's note starts, each once");
    sp::Placed placed;
    require(sp::place(c, 0, 4 * bar, bass, std::nullopt, {}, false, placed, drums.track).isEmpty() && d.trackCount() == rows + 1, "a bassist follows the drummer");
    for (const auto& n : d.placementContent(*d.timeline.find(placed.clips[0])).notes().notes) {
        const auto tick = static_cast<std::int64_t>(PianoRollPattern::toTicks(n.startStep));
        require(std::binary_search(rhythm.begin(), rhythm.end(), tick), "every bass note starts with a drum hit");
    }
    require(commands.execute(command::CreateTrack{}).ok, "an empty track");
    const auto empty = d.trackId(TrackRole::session, d.trackCount() - 1);
    const auto before = d.timeline.regions.size();
    sp::Placed other;
    require(sp::place(c, 0, 4 * bar, bass, std::nullopt, {}, false, other, empty).contains("no notes there to follow")
                && d.timeline.regions.size() == before, "an empty track gives nothing to follow");
}

// A kept bass or keys part is rewritten when its chords change, unless a person has changed it.
static void followingChords() {
    ToneEngine engine;
    ProjectController c(engine);
    command::CommandEngine commands(c);
    require(commands.batch({command::AddSongChord{0, 4 * bar, 9, ChordType::minor, 7001}}, "Chords").ok, "a chord");
    const auto& d = c.document();
    sp::Settings bass;
    bass.player = sp::Player::bass;
    sp::Placed placed;
    require(sp::place(c, 0, 4 * bar, bass, std::nullopt, {}, false, placed, std::nullopt, true).isEmpty(), "a kept bass part");
    const auto written = [&] { return *d.placementContent(*d.timeline.find(placed.clips[0])).pattern; };
    const auto firstPitch = [&] { return written().notes.front().pitch; };
    const auto before = written();
    require(firstPitch() % 12 == 9, "it starts on A");
    const auto change = [&](int root) { return commands.execute(command::EditSongChord{7001, 0, 4 * bar, root, ChordType::major}); };
    require(change(5).ok && firstPitch() % 12 == 5, "the part follows the chord to F");
    c.undo();
    require(samePianoRollPattern(written(), before) && d.timeline.chords.front().root == 9, "one Undo restores chord and notes");

    SessionProjectData saved = toProjectData(d), opened;
    juce::String error;
    require(parseSessionProject(serializeSessionProject(saved), opened, error) && opened.playerParts == saved.playerParts && saved.playerParts.size() == 1,
            "the kept part is saved with the project");
    require(sp::stillAsWritten(fromProjectData(opened)).size() == 1, "...and is still recognised after opening it");

    auto edited = std::make_shared<PianoRollPattern>(written());
    require(edited->add(72, 1.0, 1.0, 0.5f) != 0, "a note by hand");
    require(commands.execute(command::SetPlacementClipNotes{d.timeline.find(placed.clips[0])->clip, edited}).ok && change(5).ok
                && samePianoRollPattern(written(), *edited), "a hand edit is never written over");
    require(commands.execute(command::DeleteSongClips{placed.clips}).ok && change(2).ok, "a chord edit still works once the part is gone");
}

// REQ-36: an audio loop on the Song gives the project its key and chords, and a backing under it with a pad that
// follows the chord track, as one Undo step.
static void loopBacking() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioLoopParts", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    // Two bars of C major over a low C, then two of A minor over a low A, at 120 BPM.
    auto source = std::make_shared<SessionAudioClip>();
    source->sampleRate = 48000; source->channels = 1; source->frames = 8 * 48000;
    for (std::size_t i = 0; i < source->frames; ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        float v = 0.0f;
        for (const int note : i < source->frames / 2 ? std::array<int, 4>{48, 60, 64, 67} : std::array<int, 4>{45, 57, 60, 64})
            v += 0.15f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 440.0 * std::exp2((note - 69) / 12.0) * t));
        source->left.push_back(v);
    }
    source->buildWaveform();
    std::atomic<bool> cancel{false};
    juce::String error;
    const auto wav = root.getChildFile("loop.wav");
    require(writeClipWav(wav, *source, cancel, error), "write the loop");

    ToneEngine engine;
    engine.prepare(48000);
    ProjectController c(engine);
    c.pushDocumentToEngine();
    bool imported = false;
    command::importSampleToSong(c, wav, 0, 0, false, [&] { imported = true; });
    for (int i = 0; i < 400 && (c.isBusy() || !imported); ++i) pump(10);
    const auto& d = c.document();
    require(imported && d.timeline.regions.size() == 1, "the loop is on the Song, and the drop is told so");

    loop_parts::Plan plan;
    require(loop_parts::plan(d, d.timeline.regions[0].id, plan).isEmpty() && plan.chords == 2, "two chords are read");
    require(plan.key.has_value(), "and a key");
    require(plan.song.chords.size() == 2 && d.timeline.chords.empty(), "planning changes nothing");
    const int tracks = d.trackCount();
    require(sp::addBacking(c, plan.commands, plan.song, plan.from, plan.to, {}, sp::Style::pop, true, "Make backing from loop").isEmpty(), "the backing goes in");
    require(d.timeline.chords.size() == 2 && d.timeline.chords[0].root == 0 && d.timeline.chords[1].root == 9, "C, then A minor, on the chord track");
    require(d.trackCount() == tracks + 4 && d.tracks.back().name == "Pad" && d.tracks.back().settings.followsChords()
                && d.timeline.regions.size() == 5 && c.undoLabel() == "Make backing from loop", "drums, bass, keys and a pad that follows the chords");
    loop_parts::Plan refused;
    require(loop_parts::plan(d, d.timeline.regions.back().id, refused).isNotEmpty(), "a MIDI clip is not a loop");
    c.undo();
    require(d.trackCount() == tracks && d.timeline.chords.empty() && d.timeline.regions.size() == 1, "one Undo step");
    root.deleteRecursively();
}

static void all() {
    loopBacking();
    playing(); project(); window(); followingTrack(); followingChords();
    std::cout << "PASS: session players" << std::endl;
}
} // namespace sessionplayertests
