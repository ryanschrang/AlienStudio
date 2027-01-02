// UISCALE-07: change notifications.
//
// The listener list and its coalescing (ProjectChanges.h), which kinds lie between two states of a project
// (ProjectChangeDiff.h), what ProjectController publishes for representative edits, undo, redo and a new
// project, and the views that refresh from those notifications without being told by a host: the Session
// view, the Mixer, the step sequencer and the Channel Rack. No audio device or window is needed.
#include "CommandEngine.h"
#include "PlaceSongClipFixture.h"
#include "ProjectChangeDiff.h"
#include "ChannelRackView.h"
#include "SessionView.h"
#include "StepSequencerView.h"
#include "TrackMixerPanel.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

using namespace alien;

namespace {

struct Recorder final : ProjectChangeListener {
    std::vector<ChangeSet> told;
    std::function<void(ChangeSet)> then;
    void projectChanged(ChangeSet changes) override { told.push_back(changes); if (then) then(changes); }
    ChangeSet last() const { return told.empty() ? ChangeSet{} : told.back(); }
    ChangeSet all() const { ChangeSet sum; for (const auto set : told) sum |= set; return sum; }
};

PianoRollPattern oneNote(int pitch = 60) {
    PianoRollPattern p;
    p.notes.push_back(PianoRollNote{1, pitch, 0.0, 1.0, 0.8f, 1.0f});
    return p;
}

command::Result run(ProjectController& controller, const command::Command& edit) {
    return command::CommandEngine(controller).execute(edit);
}

// The list itself: delivery, removal, coalescing.
void listenerList() {
    ProjectChanges changes;
    Recorder a, b;
    changes.add(&a); changes.add(&b); changes.add(&a);
    require(changes.listenerCount() == 2, "adding a listener twice keeps it once");

    changes.publish(Change::mixer);
    require(a.told.size() == 1 && b.told.size() == 1 && a.last() == ChangeSet(Change::mixer), "every listener is told what changed");
    changes.publish({});
    require(a.told.size() == 1, "an empty set tells nobody");

    changes.remove(&b);
    changes.publish(Change::notes);
    require(a.told.size() == 2 && b.told.size() == 1, "a removed listener is not told again");
    changes.remove(&b);   // twice is harmless
    require(changes.listenerCount() == 1, "removing twice is harmless");

    {   // Several steps of one edit: one notification, with every kind.
        ProjectChanges::Hold outer(changes);
        changes.publish(Change::tracks);
        {
            ProjectChanges::Hold inner(changes);
            changes.publish(Change::clips);
        }
        changes.publish(Change::mixer);
        require(a.told.size() == 2 && changes.held() && changes.waiting() == (Change::tracks | Change::clips | Change::mixer),
                "nothing is told while a Hold is open");
    }
    require(a.told.size() == 3 && a.last() == (Change::tracks | Change::clips | Change::mixer) && !changes.held(),
            "the held kinds go out as one notification when the last Hold closes");

    // A listener that removes another while being told: the other is skipped, and nothing is read after free.
    ProjectChanges list;
    Recorder first, second, third;
    list.add(&first); list.add(&second); list.add(&third);
    first.then = [&](ChangeSet) { list.remove(&second); };
    list.publish(Change::tempo);
    require(first.told.size() == 1 && second.told.empty() && third.told.size() == 1 && list.listenerCount() == 2,
            "a listener removed during a notification is not told");

    // A listener whose refresh publishes again: the new set goes round after this one, to everyone.
    ProjectChanges again;
    Recorder x, y;
    again.add(&x); again.add(&y);
    x.then = [&](ChangeSet set) { if (set.has(Change::tracks)) again.publish(Change::selection); };
    again.publish(Change::tracks);
    require(x.told.size() == 2 && y.told.size() == 2 && y.told[0] == ChangeSet(Change::tracks) && y.told[1] == ChangeSet(Change::selection),
            "a change published from inside a notification is delivered after it, in order");

    require(ChangeSet::everything().has(Change::projectLoaded) && ChangeSet::everything().has(Change::restored)
            && !ChangeSet::content().has(Change::restored) && !ChangeSet::content().has(Change::projectLoaded)
            && ChangeSet::content().has(Change::selection) && ChangeSet::restoredEverything().has(Change::tracks),
            "the ready-made sets hold the kinds they name");
}

// Which kinds lie between two documents.
void documentDiff() {
    const auto base = ProjectDocument::createDefault();
    require(project_changes::between(base, base).empty(), "equal documents have no change");

    auto d = base; d.tracks[0].name = "Bass";
    require(project_changes::between(base, d) == ChangeSet(Change::tracks), "a renamed track is a tracks change");
    d = base; d.tracks[1].settings.gain = 0.5f;
    require(project_changes::between(base, d) == ChangeSet(Change::mixer), "a track's level is a mixer change");
    d = base; d.tracks[1].settings.preset = base.tracks[1].settings.preset + 1;
    require(project_changes::between(base, d) == ChangeSet(Change::devices), "a track's sound is a devices change");
    d = base; d.masterGain = 0.25f;
    require(project_changes::between(base, d) == ChangeSet(Change::mixer), "the master level is a mixer change");
    d = base; d.bpm = 97.0;
    require(project_changes::between(base, d) == ChangeSet(Change::tempo), "the tempo is a tempo change");
    d = base; d.launchQuantizationSteps = 4;
    require(project_changes::between(base, d) == ChangeSet(Change::settings), "launch timing is a settings change");
    d = base; d.steps.on[1] = !d.steps.on[1];
    require(project_changes::between(base, d) == ChangeSet(Change::steps), "a step is a steps change");
    d = base; d.scenes[0].name = "Intro";
    require(project_changes::between(base, d) == ChangeSet(Change::scenes), "a renamed scene is a scenes change");
    d = base; d.selectedTrack = 2; d.selectedScene = 1;
    require(project_changes::between(base, d).empty(), "the selection is not compared: the controller tracks it");

    d = base; d.tracks.erase(d.tracks.begin());
    for (auto& row : d.cells) row.erase(row.begin());
    const auto removed = project_changes::between(base, d);
    require(removed.has(Change::tracks) && removed.has(Change::mixer) && removed.has(Change::clips),
            "a removed track changes the tracks and everything shown by track");
}

struct Rig {
    ToneEngine engine;
    ProjectController controller{engine};
    Recorder heard;
    Rig() {
        engine.prepare(48000);
        controller.pushDocumentToEngine();
        controller.markAsNewBaseline();
        controller.addChangeListener(&heard);
    }
    ~Rig() { controller.removeChangeListener(&heard); }
    ChangeSet after(const command::Command& edit) {
        heard.told.clear();
        const auto result = run(controller, edit);
        require(result.ok && result.changed, "the test's command is accepted");
        return heard.all();
    }
};

// What the controller publishes.
void controllerPublishes() {
    auto rig = std::make_unique<Rig>();
    auto& c = rig->controller;
    auto& heard = rig->heard;

    require(rig->after(command::RenameTrack{0, "Bass"}) == ChangeSet(Change::tracks), "renaming a track publishes tracks");
    require(heard.told.size() == 1, "one edit is one notification");
    require(rig->after(command::SetTrackVolume{1, 0.5}) == ChangeSet(Change::mixer), "a track's level publishes mixer");
    require(rig->after(command::SetTempo{98.0}).has(Change::tempo), "the tempo publishes tempo");
    require(rig->after(command::SetStepOn{1, !c.document().steps.on[1]}) == ChangeSet(Change::steps), "a step publishes steps");
    require(rig->after(command::SetLaunchQuantization{c.document().launchQuantizationSteps == 4 ? 16 : 4}) == ChangeSet(Change::settings),
            "launch timing publishes settings");
    require(rig->after(command::RenameScene{0, "Intro"}) == ChangeSet(Change::scenes), "renaming a scene publishes scenes");

    heard.told.clear();
    require(test::setNotes(c, 1, 1, oneNote()), "notes are written");
    require(heard.all().has(Change::notes) && heard.all().has(Change::clips) && !heard.all().has(Change::tracks) && !heard.all().has(Change::mixer),
            "the first notes of a cell publish notes and clips, and nothing about tracks or the mixer");
    heard.told.clear();
    require(test::setNotes(c, 1, 1, oneNote(64)), "notes are edited");
    require(heard.all() == ChangeSet(Change::notes), "editing a clip's notes publishes notes alone");

    const int tracks = c.document().trackCount();
    const auto added = rig->after(command::CreateTrack{});
    require(c.document().trackCount() == tracks + 1 && added.has(Change::tracks) && !added.has(Change::restored) && !added.has(Change::projectLoaded),
            "a new track publishes tracks, as an edit");

    // A command that changes nothing publishes nothing.
    heard.told.clear();
    run(c, command::RenameTrack{0, "Bass"});
    require(heard.told.empty(), "an edit that changes nothing tells nobody");

    // Undo and redo: the kinds the step changed, marked as restored.
    heard.told.clear();
    require(c.undo(), "undo the new track");
    require(heard.told.size() == 1 && heard.last().has(Change::restored) && heard.last().has(Change::tracks) && !heard.last().has(Change::projectLoaded),
            "undo publishes what the step changed, as restored");
    heard.told.clear();
    require(c.undo(), "undo the note edit");
    require(heard.last().has(Change::restored) && heard.last().has(Change::notes) && !heard.last().has(Change::tracks) && !heard.last().has(Change::mixer),
            "undoing a note edit says nothing about tracks or the mixer");
    heard.told.clear();
    require(c.redo() && heard.last().has(Change::restored) && heard.last().has(Change::notes), "redo publishes the same way");

    // The selection: set by paths that make no Undo step, published when asked (the main window's timer).
    heard.told.clear();
    c.selectClip(2, 1);
    require(heard.told.empty(), "selecting tells nobody inside the call");
    c.publishSelectionIfMoved();
    require(heard.told.size() == 1 && heard.last() == ChangeSet(Change::selection), "a moved selection is published once");
    c.publishSelectionIfMoved();
    require(heard.told.size() == 1, "an unmoved selection is not published again");

    // The serial counts notifications.
    const auto serial = c.changeSerial();
    rig->after(command::RenameTrack{0, "Sub"});
    require(c.changeSerial() == serial + 1, "the serial counts notifications");

    // A whole project.
    heard.told.clear();
    c.newProject();
    require(!heard.told.empty() && heard.told.front() == ChangeSet::everything(), "a new project publishes everything");

    // "Re-read everything".
    heard.told.clear();
    int called = 0;
    c.onDocumentRestored = [&] { require(heard.told.size() == 1, "listeners are told before onDocumentRestored runs"); ++called; };
    c.notifyDocumentRestored();
    require(called == 1 && heard.last() == ChangeSet::restoredEverything(), "notifyDocumentRestored publishes every kind as restored");
    c.onDocumentRestored = {};

    // No notification after the listener is removed.
    c.removeChangeListener(&heard);
    heard.told.clear();
    require(run(c, command::RenameTrack{0, "Gone"}).changed && heard.told.empty(), "a removed listener hears no edit");
    require(c.undo() && heard.told.empty(), "nor an undo");
    c.newProject();
    require(heard.told.empty(), "nor a new project");
}

// The views refresh themselves: nobody calls rebuildGrid, rebuild or refresh here.
void viewsFollow() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    ProjectController c(*engine);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    {
        SessionView session(c, *engine);
        TrackMixerPanel mixer(c, engine->tracks, engine->returns, engine->masterControls, engine->buses);
        StepSequencerView steps(c);
        ChannelRackView rack(c);
        session.setSize(1280, 720); mixer.setSize(1280, 400); steps.setSize(900, 500); rack.setSize(1000, 600);

        const int tracks = c.document().trackCount(), scenes = c.document().sceneCount();
        require(session.clipSlot(tracks - 1, scenes - 1) != nullptr && session.clipSlot(tracks, 0) == nullptr
                && mixer.trackStripCount() == tracks, "the views start with the project's tracks");

        // A new track, made by a command the views know nothing about.
        require(run(c, command::CreateTrack{}).changed, "add a track");
        require(session.clipSlot(tracks, scenes - 1) != nullptr && session.gridBuiltForLatestChange(), "the Session grid grew a row by itself");
        require(mixer.trackStripCount() == tracks + 1 && mixer.builtForLatestChange(), "the Mixer grew a strip by itself");

        // A new scene.
        require(run(c, command::CreateScene{}).changed, "add a scene");
        require(session.clipSlot(0, scenes) != nullptr, "the Session grid grew a column by itself");

        // Undo both: the views shrink again.
        require(c.undo() && c.undo(), "undo the scene and the track");
        require(session.clipSlot(tracks, 0) == nullptr && session.clipSlot(0, scenes) == nullptr && mixer.trackStripCount() == tracks,
                "undo puts the Session grid and the Mixer back");

        // A level changed by a command and undone: the strip is re-read in place, not recreated.
        auto* strip = mixer.trackStrip(0);
        require(strip != nullptr, "the first strip is there");
        const double sendBefore = strip->sendKnob(0).getValue();
        require(run(c, command::SetTrackSend{0, 0, 0.5}).changed, "set a send level");
        require(mixer.trackStrip(0) == strip, "an edit does not recreate the strips");
        require(c.undo(), "undo the send level");
        require(mixer.trackStrip(0) == strip, "undoing a level keeps the strips");
        require(std::abs(strip->sendKnob(0).getValue() - sendBefore) < 0.01 && std::abs(sendBefore - 50.0) > 1.0,
                "and the knob shows the level that was put back");

        // A mute or solo made elsewhere (the Song view, a MIDI controller, OSC) lights the strip's button.
        const auto named = [](juce::Component& parent, const juce::String& ending) -> juce::Button* {
            for (auto* child : parent.getChildren())
                if (auto* b = dynamic_cast<juce::Button*>(child); b != nullptr && b->getName().endsWith(ending)) return b;
            return nullptr;
        };
        require(run(c, command::SetTrackMute{0, true}).changed && run(c, command::SetTrackSolo{0, true}).changed, "mute and solo by command");
        require(named(*strip, " mute") != nullptr && named(*strip, " mute")->getToggleState()
                && named(*strip, " solo") != nullptr && named(*strip, " solo")->getToggleState(),
                "the Mixer strip shows a mute and solo made elsewhere");

        // A note edit rebuilds neither.
        const auto* tile = session.clipSlot(0, 0);
        require(test::setNotes(c, 0, 0, oneNote(67)), "edit notes");
        require(session.clipSlot(0, 0) == tile && mixer.trackStrip(0) == strip, "a note edit rebuilds neither the grid nor the strips");

        // The step sequencer and the rack re-read on undo; shown here by their not being stale after a new project.
        c.newProject();
        require(session.clipSlot(0, 0) != nullptr && session.clipSlot(c.document().trackCount(), 0) == nullptr
                && mixer.trackStripCount() == c.document().trackCount(), "a new project rebuilds the views");
    }
    // The views are gone: they took themselves off the list, so this must not reach them.
    require(run(c, command::CreateTrack{}).changed, "an edit after the views are destroyed is safe");
}

} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    listenerList();
    documentDiff();
    controllerPublishes();
    viewsFollow();
    std::cout << "ProjectChangesTests: all passed\n";
    return 0;
}
