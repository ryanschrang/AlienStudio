#include "CommandEngine.h"
#include "MidiClipExport.h"
#include "UserScript.h"
#include "ControllerDispatcher.h"
#include "PlaceSongClipFixture.h"
#include "RackPreset.h"
#include "StemSeparationTests.h"
#include <cstdlib>
#include <iostream>

// Command Engine: named track commands, execute/undo/redo, batches as one
// undo step, preview without side effects and argument checking. No audio
// device or window is needed.

namespace cmd = alien::command;

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static alien::PianoRollPattern patternWith(int pitch) {
    alien::PianoRollPattern p;
    p.add(pitch, 0.0, 1.0);
    return p;
}

static std::vector<std::uint32_t> trackIds(const alien::ProjectDocument& d) {
    std::vector<std::uint32_t> ids;
    for (const auto& t : d.tracks) ids.push_back(t.id);
    return ids;
}

// What the undo history looks like from outside the controller.
struct HistoryView {
    bool canUndo{}, canRedo{}, dirty{};
    juce::String undoLabel, redoLabel;
    bool operator==(const HistoryView& o) const {
        return canUndo == o.canUndo && canRedo == o.canRedo && dirty == o.dirty && undoLabel == o.undoLabel && redoLabel == o.redoLabel;
    }
};
static HistoryView historyOf(const alien::ProjectController& c) {
    return {c.canUndo(), c.canRedo(), c.isDirty(), c.undoLabel(), c.redoLabel()};
}

static void nameTests() {
    require(cmd::name(cmd::CreateTrack{}) == "CreateTrack" && cmd::name(cmd::DeleteTrack{}) == "DeleteTrack"
            && cmd::name(cmd::MoveTrack{}) == "MoveTrack" && cmd::name(cmd::RenameTrack{}) == "RenameTrack"
            && cmd::name(cmd::ColorTrack{}) == "ColorTrack", "commands have stable names");
    require(cmd::label(cmd::DeleteTrack{}) == "Delete track" && cmd::label(cmd::RenameTrack{}) == "Rename track",
            "commands use the same undo labels as the Session view");
}

static void midiOutputTargetCommandTests() {
    ToneEngine engine;
    alien::ProjectController controller(engine);
    cmd::CommandEngine commands(controller);
    controller.pushDocumentToEngine();
    controller.markAsNewBaseline();
    const cmd::SetTrackMidiOutput set{1, "device-42", "External Synth", 3};
    require(cmd::name(cmd::Command{set}) == "SetTrackMidiOutput"
        && cmd::name(cmd::Command{cmd::SetTrackMidiOutputOptions{}}) == "SetTrackMidiOutputOptions",
        "MIDI output commands receive stable appended names");
    const auto preview = commands.preview(set);
    require(preview.ok && preview.changed && preview.after.tracks[1].settings.midiOut.deviceIdentifier == "device-42",
        "preview includes the per-track MIDI target");
    require(commands.execute(set).changed && alien::sameContent(preview.after, controller.document()),
        "SetTrackMidiOutput execution matches preview");
    require(engine.tracks[1].midiOutputActive.load() && engine.tracks[1].midiChannel.load() == 3,
        "MIDI target settings reach lock-free track controls");
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
    require(parsed && std::get<cmd::SetTrackMidiOutput>(*parsed).device == "device-42",
        "SetTrackMidiOutput arguments round-trip through the command script");
    const cmd::SetTrackMidiOutputOptions options{1, true, false, 8.5, true};
    const auto optionsPreview = commands.preview(options);
    require(optionsPreview.ok && optionsPreview.changed && optionsPreview.after.tracks[1].settings.midiOut.offsetMs == 8.5
        && commands.execute(options).changed && alien::sameContent(optionsPreview.after, controller.document())
        && controller.document().tracks[1].settings.midiOut.sendClock
        && !controller.document().tracks[1].settings.midiOut.sendProgramChange
        && controller.document().tracks[1].settings.midiOut.sendTimecode && engine.tracks[1].midiSendTimecode.load(),
        "output options are saved as a separate undoable command");
    const auto parsedOptions = cmd::parse(cmd::name(cmd::Command{options}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{options}))), error);
    require(parsedOptions && std::get<cmd::SetTrackMidiOutputOptions>(*parsedOptions).offsetMs == 8.5
        && std::get<cmd::SetTrackMidiOutputOptions>(*parsedOptions).timecode,
        "SetTrackMidiOutputOptions arguments round-trip through the command script");
    require(!commands.execute(cmd::SetTrackMidiOutput{1, "bad", "Bad", 17}).ok
        && !commands.execute(cmd::SetTrackMidiOutputOptions{1, false, true, 5001}).ok,
        "invalid MIDI channels and offsets are refused");
    require(controller.undo() && !controller.document().tracks[1].settings.midiOut.sendClock
        && controller.document().tracks[1].settings.midiOut.deviceIdentifier == "device-42",
        "output options undo independently");
    require(controller.undo() && !engine.tracks[1].midiOutputActive.load(),
        "clearing the track target reaches the engine on undo");
    require(commands.execute(cmd::SetTrackMidiOutput{1, {}, {}, 4}).changed
        && !engine.tracks[1].midiOutputActive.load() && engine.tracks[1].midiChannel.load() == 4,
        "a channel choice remains available while the track output is off");
    require(!commands.execute(cmd::SetTrackMidiOutput{1, {}, {}, 17}).ok,
        "an invalid channel is refused even when output is off");
    // PARITY-19: changing the port or channel keeps the output's clock, timecode, program change and offset.
    require(commands.execute(cmd::SetTrackMidiOutput{1, "device-42", "External Synth", 3}).changed
        && commands.execute(cmd::SetTrackMidiOutputOptions{1, true, false, 8.5, true}).changed, "set up output options");
    const cmd::SetTrackMidiOutput moved{1, "device-7", "Other Synth", 5};
    const auto movedPreview = commands.preview(moved);
    require(movedPreview.ok && commands.execute(moved).changed && alien::sameContent(movedPreview.after, controller.document()),
        "moving the output to another port matches its preview");
    const auto& kept = controller.document().tracks[1].settings.midiOut;
    require(kept.deviceIdentifier == "device-7" && kept.channel == 5 && kept.sendClock && kept.sendTimecode
        && !kept.sendProgramChange && kept.offsetMs == 8.5, "the output options survive a port and channel change");
}

// PARITY-09: SetTrackMidiFx replaces a track's MIDI FX chain as one undoable edit and hands it to the engine.
static void midiFxCommandTests() {
    using namespace alien::midifx;
    ToneEngine engine;
    alien::ProjectController controller(engine);
    cmd::CommandEngine commands(controller);
    controller.pushDocumentToEngine();
    controller.markAsNewBaseline();
    ChainSettings chain;
    auto pitch = Device::make(Kind::pitch); pitch.param[0] = 7;
    require(chain.add(Device::make(Kind::chord)) && chain.add(pitch), "test chain");
    const cmd::SetTrackMidiFx set{1, chain};
    require(cmd::name(cmd::Command{set}) == "SetTrackMidiFx" && cmd::label(cmd::Command{set}) == "Edit track MIDI effects",
            "the command has a stable name and an undo label");
    const auto preview = commands.preview(set);
    require(preview.ok && preview.changed && preview.after.tracks[1].settings.midiFx == chain && controller.document().tracks[1].settings.midiFx.empty(),
            "preview shows the chain without applying it");
    require(commands.execute(set).changed && alien::sameContent(preview.after, controller.document()), "execution matches the preview");
    require(!commands.execute(set).changed, "setting the same chain again changes nothing");
    juce::String error;
    const auto parsed = cmd::parse("SetTrackMidiFx", juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
    require(parsed && std::get<cmd::SetTrackMidiFx>(*parsed).chain == chain && std::get<cmd::SetTrackMidiFx>(*parsed).track == 1,
            "arguments round-trip through the command script");
    require(!cmd::parse("SetTrackMidiFx", juce::JSON::parse("{\"track\":1,\"devices\":[{\"kind\":\"nope\",\"on\":true,\"params\":[]}]}"), error),
            "a script naming an unknown device is refused");
    ChainSettings broken = chain; broken.devices[0].param[0] = 99;
    require(!commands.execute(cmd::SetTrackMidiFx{1, broken}).ok && !commands.execute(cmd::SetTrackMidiFx{9, chain}).ok,
            "an invalid chain and a missing track are refused");
    require(controller.undo() && controller.document().tracks[1].settings.midiFx.empty(), "undo takes the chain off");
    require(controller.redo() && controller.document().tracks[1].settings.midiFx == chain, "redo puts it back");
}

static void midiFxLaneTests() {
    using namespace alien::midifx;
    ToneEngine engine;
    alien::ProjectController controller(engine);
    cmd::CommandEngine commands(controller);
    controller.pushDocumentToEngine();
    controller.markAsNewBaseline();
    ChainSettings chain;
    require(chain.add(Device::make(Kind::chord)) && chain.add(Device::make(Kind::pitch)), "lane test chain");
    require(commands.execute(cmd::SetTrackMidiFx{0, chain}).ok, "the chain is set");
    alien::automation_edit::LaneRef lane;
    lane.track = 0; lane.fxDevice = chain.devices[1].id; lane.fxParam = 0;
    const auto& song = controller.document().timeline;
    const auto added = commands.execute(cmd::AddAutomationPoint{lane, 0, 0.75f, alien::automation::Curve::linear});
    require(added.ok && added.changed && song.midiFxLanes.size() == 1 && song.midiFxLanes[0].device == lane.fxDevice
            && song.midiFxLanes[0].points.size() == 1 && song.midiFxLanes[0].points[0].value == 0.75f, "a point on a MIDI effect's number makes its lane");
    auto other = lane; other.fxDevice = 9;
    require(!commands.execute(cmd::AddAutomationPoint{other, 0, 0.5f, alien::automation::Curve::linear}).ok, "an effect the chain lacks is refused");
    other = lane; other.fxParam = 3;
    require(!commands.execute(cmd::AddAutomationPoint{other, 0, 0.5f, alien::automation::Curve::linear}).ok, "a parameter the effect lacks is refused");
    require(!commands.execute(cmd::AddAutomationPoint{lane, 480, 1.5f, alien::automation::Curve::linear}).ok, "a value outside 0 to 1 is refused");
    const cmd::Command point{cmd::AddAutomationPoint{lane, 480, 0.25f, alien::automation::Curve::hold}};
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(point), juce::JSON::parse(juce::JSON::toString(cmd::arguments(point))), error);
    require(parsed && std::get<cmd::AddAutomationPoint>(*parsed).lane == lane, "a MIDI effect lane round-trips through the command script");
    require(cmd::describe(controller.document(), point).contains("MIDI effect"), "the preview names a MIDI effect lane");
    // Taking the effect out of the chain takes its lane with it, and undo brings both back.
    auto without = chain;
    require(without.remove(1), "remove the pitch device");
    require(commands.execute(cmd::SetTrackMidiFx{0, without}).ok && song.midiFxLanes.empty(), "removing an effect drops its lane");
    require(controller.undo() && song.midiFxLanes.size() == 1 && controller.document().tracks[0].settings.midiFx == chain, "undo restores the effect and its lane");
    // A reorder keeps the lane on its effect.
    auto moved = chain;
    require(moved.move(1, 0), "move the pitch device first");
    require(commands.execute(cmd::SetTrackMidiFx{0, moved}).ok && song.midiFxLanes.size() == 1, "reordering keeps the lane");
}

static void mixLaneTests() {
    ToneEngine engine;
    alien::ProjectController controller(engine);
    cmd::CommandEngine commands(controller);
    controller.pushDocumentToEngine();
    controller.markAsNewBaseline();
    using alien::automation::Curve;
    const auto& song = controller.document().timeline;
    alien::automation_edit::LaneRef master; master.mixStage = 0; master.parameter = alien::automation::Parameter::volume;
    require(commands.execute(cmd::AddAutomationPoint{master, 0, 3.0f, Curve::linear}).ok && song.mixLanes.size() == 1
            && song.mixLanes[0].points[0].value == 3.0f, "a point makes the master's volume lane, up to its fader's 4.0");
    require(!commands.execute(cmd::AddAutomationPoint{master, 480, 4.5f, Curve::linear}).ok, "a master volume past 4.0 is refused");
    auto masterPan = master; masterPan.parameter = alien::automation::Parameter::pan;
    require(!commands.execute(cmd::AddAutomationPoint{masterPan, 0, 0.0f, Curve::linear}).ok, "the master has no pan lane");
    alien::automation_edit::LaneRef ret; ret.mixStage = 1; ret.mixIndex = 0; ret.parameter = alien::automation::Parameter::pan;
    require(commands.execute(cmd::AddAutomationPoint{ret, 0, -0.5f, Curve::hold}).ok && song.mixLanes.size() == 2, "return A has a pan lane");
    auto missing = ret; missing.mixIndex = 7;
    require(!commands.execute(cmd::AddAutomationPoint{missing, 0, 0.0f, Curve::linear}).ok, "a return that does not exist is refused");
    auto bus = ret; bus.mixStage = 2; bus.parameter = alien::automation::Parameter::volume;
    require(!commands.execute(cmd::AddAutomationPoint{bus, 0, 1.0f, Curve::linear}).ok, "a bus that does not exist is refused");
    require(commands.execute(cmd::MoveAutomationPoint{master, 0, 960, 2.0f, Curve::linear}).ok && song.mixLanes[0].points[0].tick == 960, "a point moves");
    require(commands.execute(cmd::SetAutomationMode{master, alien::automation::WriteMode::touch}).ok && song.mixLanes[0].mode == alien::automation::WriteMode::touch, "a mixer lane takes a write mode");
    const cmd::Command point{cmd::AddAutomationPoint{ret, 480, 0.25f, Curve::linear}};
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(point), juce::JSON::parse(juce::JSON::toString(cmd::arguments(point))), error);
    require(parsed && std::get<cmd::AddAutomationPoint>(*parsed).lane == ret, "a mixer lane round-trips through the command script");
    require(cmd::describe(controller.document(), point).contains("return A"), "the preview names the return");
    require(controller.undo() && song.mixLanes[0].mode == alien::automation::WriteMode::read, "undo puts the mode back");
}

// PARITY-33: mute lanes, Channel Rack volume, pan and mute lanes, and a rack plugin's bypass lane.
static void channelMuteBypassLaneTests() {
    ToneEngine engine;
    alien::ProjectController controller(engine);
    cmd::CommandEngine commands(controller);
    controller.pushDocumentToEngine();
    controller.markAsNewBaseline();
    using alien::automation::Curve;
    using alien::automation::Parameter;
    const auto& song = controller.document().timeline;
    const auto roundTrips = [&](const cmd::Command& command) {
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
        return parsed && std::get<cmd::AddAutomationPoint>(*parsed).lane == std::get<cmd::AddAutomationPoint>(command).lane;
    };

    alien::automation_edit::LaneRef track; track.track = 0; track.parameter = Parameter::mute;
    const cmd::Command trackPoint{cmd::AddAutomationPoint{track, 480, 1.0f, Curve::hold}};
    require(commands.execute(trackPoint).ok && song.automationLanes.size() == 1, "a track takes a mute lane");
    require(!commands.execute(cmd::AddAutomationPoint{track, 960, 0.5f, Curve::hold}).ok, "a mute point is 0 or 1");
    require(roundTrips(trackPoint), "a track mute lane round-trips through the script");

    alien::automation_edit::LaneRef master; master.mixStage = 0; master.parameter = Parameter::mute;
    alien::automation_edit::LaneRef ret; ret.mixStage = 1; ret.mixIndex = 0; ret.parameter = Parameter::mute;
    require(commands.execute(cmd::AddAutomationPoint{master, 0, 1.0f, Curve::hold}).ok
            && commands.execute(cmd::AddAutomationPoint{ret, 0, 1.0f, Curve::hold}).ok && song.mixLanes.size() == 2,
            "the master and a return take mute lanes");
    require(roundTrips(cmd::AddAutomationPoint{ret, 0, 1.0f, Curve::hold}), "a mixer mute lane round-trips");

    alien::automation_edit::LaneRef channel; channel.mixStage = 3; channel.mixIndex = 1; channel.parameter = Parameter::volume;
    const cmd::Command channelPoint{cmd::AddAutomationPoint{channel, 0, 0.25f, Curve::linear}};
    require(commands.preview({channelPoint}).ok && song.mixLanes.size() == 2, "Preview changes nothing");
    const auto id = controller.document().trackId(alien::TrackRole::rack, 1).value;
    require(commands.execute(channelPoint).ok && song.mixLanes.size() == 3 && song.mixLanes.back().channel == id,
            "a Channel Rack channel takes a volume lane that names it by identity");
    require(cmd::describe(controller.document(), channelPoint).contains("channel 2"), "the preview names the channel");
    require(roundTrips(channelPoint), "a channel lane round-trips");
    require(!commands.execute(cmd::AddAutomationPoint{channel, 0, 1.5f, Curve::linear}).ok, "a channel volume is 0 to 1");
    auto missing = channel; missing.mixIndex = 60;
    require(!commands.execute(cmd::AddAutomationPoint{missing, 0, 0.5f, Curve::linear}).ok, "a channel that does not exist is refused");
    auto pan = channel; pan.parameter = Parameter::pan;
    require(commands.execute(cmd::AddAutomationPoint{pan, 0, -1.0f, Curve::linear}).ok, "a channel pan lane");
    require(commands.execute(cmd::MoveRackChannel{1, 2}).ok, "move the channel down a row");
    auto moved = channel; moved.mixIndex = 2;
    require(alien::automation_edit::laneExists(controller.document(), moved) && !alien::automation_edit::laneExists(controller.document(), channel),
            "the lane follows its channel");
    require(alien::automation_edit::channelPlayback(controller.document()).size() == 2
            && alien::automation_edit::channelPlayback(controller.document())[0].slot == 2, "the engine is given the channel's row now");
    require(controller.undo() && alien::automation_edit::laneExists(controller.document(), channel), "Undo moves it back");
    require(controller.undo() && song.mixLanes.size() == 3, "each lane edit is one Undo step");

    alien::automation_edit::LaneRef bypass; bypass.plugin = {77, alien::automation::bypassParameterId};
    const cmd::Command off{cmd::AddAutomationPoint{bypass, 0, 1.0f, Curve::hold}};
    require(commands.execute(off).ok && song.parameterLanes.size() == 1, "a plugin's bypass takes a lane");
    require(!commands.execute(cmd::AddAutomationPoint{bypass, 480, 0.5f, Curve::hold}).ok, "a bypass point is 0 or 1");
    require(roundTrips(off), "a bypass lane round-trips");
}

static void singleCommandTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    cmd::CommandEngine commands(c);
    const auto& d = c.document();
    c.pushDocumentToEngine();

    // CreateTrack.
    auto r = commands.execute(cmd::CreateTrack{});
    require(r.ok && r.changed && d.trackCount() == 5 && d.tracks[4].name == "Track 5", "CreateTrack appends the next track");
    require(engine.activeTracks.load() == 5, "the engine follows a created track");
    require(c.undoLabel() == "Add track" && c.isDirty(), "CreateTrack is one named undo step");
    require(commands.undo() && d.trackCount() == 4 && engine.activeTracks.load() == 4, "undo CreateTrack");
    require(commands.redo() && d.trackCount() == 5 && d.tracks[4].name == "Track 5", "redo CreateTrack");

    // RenameTrack trims like the controller does.
    r = commands.execute(cmd::RenameTrack{1, "  Bass  "});
    require(r.ok && d.tracks[1].name == "Bass" && c.undoLabel() == "Rename track", "RenameTrack");
    require(commands.undo() && d.tracks[1].name == "Track 2", "undo RenameTrack");
    require(commands.redo() && d.tracks[1].name == "Bass", "redo RenameTrack");

    // ColorTrack.
    r = commands.execute(cmd::ColorTrack{1, 6});
    require(r.ok && d.tracks[1].colour == 6 && c.undoLabel() == "Colour track", "ColorTrack");
    require(commands.undo() && d.tracks[1].colour == 1, "undo ColorTrack");
    require(commands.redo() && d.tracks[1].colour == 6, "redo ColorTrack");

    // MoveTrack moves (not swaps) a track to its new index, as one undo step.
    alien::test::setNotes(c, 0, 0, patternWith(60), "Edit clip");
    const auto ids = trackIds(d);
    r = commands.execute(cmd::MoveTrack{0, 3});
    const std::vector<std::uint32_t> moved{ids[1], ids[2], ids[3], ids[0], ids[4]};
    require(r.ok && trackIds(d) == moved, "MoveTrack shifts the tracks in between");
    require(d.clip(3, 0).notes().notes.size() == 1 && d.clip(3, 0).notes().notes[0].pitch == 60, "clips move with their track");
    require(c.undoLabel() == "Move track", "a long move is one undo step");
    require(commands.undo() && trackIds(d) == ids && d.clip(0, 0).notes().notes[0].pitch == 60, "undo MoveTrack");
    require(c.undoLabel() == "Edit clip", "undo MoveTrack took exactly one step");
    require(commands.redo() && trackIds(d) == moved, "redo MoveTrack");
    r = commands.execute(cmd::MoveTrack{3, 0});
    require(r.ok && trackIds(d) == ids, "MoveTrack back to the start");
    const auto upward = trackIds(d);

    // DeleteTrack: later tracks shift and keep their content.
    r = commands.execute(cmd::DeleteTrack{0});
    require(r.ok && d.trackCount() == 4 && d.tracks[0].id == upward[1] && engine.activeTracks.load() == 4, "DeleteTrack");
    require(commands.undo() && trackIds(d) == upward && d.clip(0, 0).notes().notes[0].pitch == 60, "undo DeleteTrack restores the track and its clips");
    require(commands.redo() && d.trackCount() == 4 && d.tracks[0].id == upward[1], "redo DeleteTrack");

    // A command that changes nothing is accepted but records no undo step.
    const auto before = historyOf(c);
    r = commands.execute(cmd::RenameTrack{0, d.tracks[0].name});
    require(r.ok && !r.changed && historyOf(c) == before, "an unchanged rename adds no undo step");
    r = commands.execute(cmd::MoveTrack{2, 2});
    require(r.ok && !r.changed && historyOf(c) == before, "moving a track to where it is adds no undo step");
}

static void batchTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    cmd::CommandEngine commands(c);
    const auto& d = c.document();
    c.pushDocumentToEngine();
    const auto start = d;

    const std::vector<cmd::Command> build{
        cmd::CreateTrack{}, cmd::RenameTrack{4, "Drums"}, cmd::ColorTrack{4, 3}, cmd::MoveTrack{4, 0}, cmd::DeleteTrack{2}};
    const auto r = commands.batch(build, "Set up drums");
    require(r.ok && r.changed && d.trackCount() == 4 && d.tracks[0].name == "Drums" && d.tracks[0].colour == 3, "batch applies every command in order");
    require(c.undoLabel() == "Set up drums", "a batch is one undo step with the batch's label");
    const auto built = d;
    require(commands.undo() && alien::sameContent(d, start) && !c.canUndo(), "one undo reverts the whole batch");
    require(commands.redo() && alien::sameContent(d, built) && !c.canRedo(), "one redo replays the whole batch");

    // A batch where a later command fails changes nothing, not even the redo stack.
    require(commands.undo() && c.canRedo(), "set up a redo step");
    const auto beforeDoc = d;
    const auto beforeHistory = historyOf(c);
    const int selectedTrack = d.selectedTrack, selectedScene = d.selectedScene;
    const std::vector<cmd::Command> broken{cmd::CreateTrack{}, cmd::RenameTrack{4, "Lead"}, cmd::DeleteTrack{9}, cmd::ColorTrack{0, 2}};
    const auto failed = commands.batch(broken, "Broken");
    require(!failed.ok && !failed.changed && failed.failedCommand == 2 && failed.error.contains("no track 10"), "the failing command is named");
    require(alien::sameContent(d, beforeDoc) && trackIds(d) == trackIds(beforeDoc), "a failed batch leaves the document untouched");
    require(d.selectedTrack == selectedTrack && d.selectedScene == selectedScene, "a failed batch leaves the selection untouched");
    require(historyOf(c) == beforeHistory && c.redoLabel() == "Set up drums", "a failed batch leaves the history untouched");
    require(engine.activeTracks.load() == d.trackCount(), "a failed batch leaves the engine untouched");

    // A command may depend on an earlier one in the same batch (track 5 only exists after CreateTrack).
    require(commands.batch({cmd::CreateTrack{}, cmd::RenameTrack{4, "Keys"}}, "Add keys").ok && d.tracks[4].name == "Keys",
            "later commands see the earlier commands' result");
    require(!commands.batch({}, "Nothing").ok, "an empty batch is refused");
}

static void crossFamilyBatchTests() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    cmd::CommandEngine commands(controller);
    controller.pushDocumentToEngine();
    const auto& document = controller.document();
    const auto baseline = document;
    const auto initialHistory = historyOf(controller);
    constexpr auto start = alien::timeline::ticksPerBar;
    const std::vector<cmd::Command> setup{
        cmd::CreateClip{0, 0},
        cmd::SetClipNotes{0, 0, std::make_shared<alien::PianoRollPattern>(patternWith(60))},
        cmd::CreateBus{},
        cmd::SetTrackOutput{0, 0},
        cmd::PlaceSongClip{0, 0, start},
    };

    const auto preview = commands.preview(setup);
    require(preview.ok && preview.changed, "Preview accepts dependent edits across command families");
    require(alien::sameContent(document, baseline) && historyOf(controller) == initialHistory
            && engine->tracks[0].output.load() == -1, "cross-family Preview leaves live state untouched");

    const auto applied = commands.batch(setup, "Set up Song track");
    require(applied.ok && applied.changed && alien::sameContent(document, preview.after),
            "cross-family Batch matches Preview");
    const auto& notes = document.clip(0, 0).notes();
    const auto& regions = document.timeline.regions;
    require(notes.notes.size() == 1 && notes.notes[0].pitch == 60 && regions.size() == 1
            && regions.front().row == 0 && regions.front().source == 0 && regions.front().start == start
            && engine->tracks[0].output.load() == 0 && controller.undoLabel() == "Set up Song track",
            "Batch creates a MIDI clip, places it in Song and routes its track to the new bus");
    require(commands.undo() && alien::sameContent(document, baseline)
            && engine->tracks[0].output.load() == -1 && !controller.canUndo() && controller.canRedo(),
            "one Undo restores every family and the live routing");

    const auto redoHistory = historyOf(controller);
    auto broken = setup;
    broken.emplace_back(cmd::SetTrackOutput{0, alien::maxBuses});
    const auto refusedIndex = static_cast<int>(setup.size());
    const auto refusedPreview = commands.preview(broken);
    require(!refusedPreview.ok && !refusedPreview.changed && refusedPreview.failedCommand == refusedIndex
            && refusedPreview.changes.isEmpty() && alien::sameContent(refusedPreview.after, baseline),
            "a late refusal discards the entire predicted batch");
    const auto refusedBatch = commands.batch(broken, "Invalid Song track");
    require(!refusedBatch.ok && !refusedBatch.changed && refusedBatch.failedCommand == refusedIndex,
            "Batch identifies the same late refusal as Preview");
    require(alien::sameContent(document, baseline) && historyOf(controller) == redoHistory
            && engine->tracks[0].output.load() == -1, "refused Batch preserves the project, routing and redo");
    require(commands.redo() && alien::sameContent(document, preview.after)
            && engine->tracks[0].output.load() == 0 && !controller.canRedo(),
            "one Redo restores the original cross-family Batch");
}

static void previewTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    cmd::CommandEngine commands(c);
    const auto& d = c.document();
    c.pushDocumentToEngine();
    require(commands.execute(cmd::RenameTrack{0, "Kick"}).ok, "set up an undo step");
    require(commands.undo() && c.canRedo(), "set up a redo step");

    const auto beforeDoc = d;
    const auto beforeHistory = historyOf(c);
    const auto beforeIds = trackIds(d);
    const std::vector<cmd::Command> plan{cmd::CreateTrack{}, cmd::MoveTrack{4, 1}, cmd::RenameTrack{1, "Pad"}, cmd::ColorTrack{1, 7}, cmd::DeleteTrack{0}};
    const auto p = commands.preview(plan);
    require(p.ok && p.changed && p.changes.size() == 5, "preview reports one change per command");
    require(p.changes[0] == "Add \"Track 5\" as track 5" && p.changes[4] == "Delete track 1 \"Track 1\"", "preview describes each change");
    require(p.after.trackCount() == 4 && p.after.tracks[0].name == "Pad" && p.after.tracks[0].colour == 7, "preview shows the resulting document");
    require(alien::sameContent(d, beforeDoc) && trackIds(d) == beforeIds, "preview does not change the document");
    require(historyOf(c) == beforeHistory, "preview does not change the history");
    require(engine.activeTracks.load() == 4, "preview does not touch the engine");

    const auto refused = commands.preview({cmd::CreateTrack{}, cmd::ColorTrack{0, 99}});
    require(!refused.ok && refused.failedCommand == 1 && refused.changes.isEmpty() && alien::sameContent(refused.after, d),
            "a refused preview reports the failing command");
    require(alien::sameContent(d, beforeDoc) && historyOf(c) == beforeHistory, "a refused preview changes nothing either");

    // Preview matches what execute does. Except for a created track's new id, the documents are identical.
    for (const auto& command : std::vector<cmd::Command>{cmd::MoveTrack{3, 0}, cmd::RenameTrack{2, " Vox "}, cmd::ColorTrack{1, 5}, cmd::DeleteTrack{1}}) {
        const auto predicted = commands.preview(command);
        require(predicted.ok && commands.execute(command).ok, "preview and execute both accept the command");
        require(alien::sameContent(predicted.after, d) && predicted.after.selectedTrack == d.selectedTrack, "preview predicts execute exactly");
    }
    const auto created = commands.preview(cmd::CreateTrack{});
    require(commands.execute(cmd::CreateTrack{}).ok && created.after.trackCount() == d.trackCount()
            && created.after.tracks.back().name == d.tracks.back().name && created.after.tracks.back().colour == d.tracks.back().colour,
            "preview predicts the created track");
    require(created.after.trackId(alien::TrackRole::session, created.after.trackCount() - 1)
            == d.trackId(alien::TrackRole::session, d.trackCount() - 1)
        && alien::toProjectData(created.after).valid(), "preview allocates the same persistent identity and a valid owner registry");
}

static void invalidArgumentTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    cmd::CommandEngine commands(c);
    const auto& d = c.document();
    const auto beforeDoc = d;
    const auto beforeHistory = historyOf(c);
    for (const auto& command : std::vector<cmd::Command>{
             cmd::DeleteTrack{-1}, cmd::DeleteTrack{4}, cmd::MoveTrack{0, 4}, cmd::MoveTrack{-1, 0}, cmd::RenameTrack{7, "X"},
             cmd::RenameTrack{0, "   "}, cmd::ColorTrack{0, -1}, cmd::ColorTrack{0, alien::ProjectController::trackColourCount},
             cmd::ColorTrack{9, 0}}) {
        const auto r = commands.execute(command);
        require(!r.ok && r.error.isNotEmpty() && r.failedCommand == 0, "invalid arguments are refused with a reason");
    }
    require(alien::sameContent(d, beforeDoc) && historyOf(c) == beforeHistory, "refused commands change nothing");

    while (d.trackCount() > 1) require(commands.execute(cmd::DeleteTrack{0}).ok, "delete down to one track");
    require(!commands.execute(cmd::DeleteTrack{0}).ok && d.trackCount() == 1, "the last track cannot be deleted");
    while (d.canAddTrack()) require(commands.execute(cmd::CreateTrack{}).ok, "create up to the limit");
    require(!commands.execute(cmd::CreateTrack{}).ok && d.trackCount() == alien::maxSessionTracks, "the track limit is enforced");

    c.setExternalBusy(true);
    const auto busy = historyOf(c);
    require(!commands.execute(cmd::RenameTrack{0, "Busy"}).ok && d.tracks[0].name != "Busy" && historyOf(c) == busy,
            "commands are refused while the project is busy");
    c.setExternalBusy(false);
}

static void parseTests() {
    juce::String error;
    for (const auto& command : std::vector<cmd::Command>{
             cmd::CreateTrack{}, cmd::DeleteTrack{2}, cmd::MoveTrack{1, 3}, cmd::RenameTrack{0, "Bass"}, cmd::ColorTrack{3, 5}}) {
        const auto parsed = cmd::parse(cmd::name(command), cmd::arguments(command), error);
        require(parsed.has_value() && parsed->index() == command.index()
                && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)),
                "a command survives name + arguments round trip");
    }
    const auto rename = cmd::parse("RenameTrack", juce::JSON::parse(R"({"track": 1, "name": "Lead"})"), error);
    require(rename && std::get<cmd::RenameTrack>(*rename).track == 1 && std::get<cmd::RenameTrack>(*rename).name == "Lead", "parse from JSON");
    require(cmd::parse("CreateTrack", {}, error).has_value(), "CreateTrack takes no arguments");

    auto refuses = [&](const juce::String& commandName, const char* json, const char* expect) {
        error.clear();
        return !cmd::parse(commandName, juce::JSON::parse(json), error).has_value() && error.contains(expect);
    };
    require(refuses("SplitTrack", "{}", "Unknown command"), "unknown command names are refused");
    require(refuses("DeleteTrack", "{}", "\"track\""), "a missing argument is refused");
    require(refuses("DeleteTrack", R"({"track": "two"})", "whole-number"), "a mistyped number is refused");
    require(refuses("DeleteTrack", R"({"track": 1.5})", "whole-number"), "a fractional index is refused");
    require(refuses("DeleteTrack", R"({"track": 99999999999})", "whole-number"), "an out-of-range number is refused");
    require(refuses("RenameTrack", R"({"track": 1, "name": 5})", "text"), "a mistyped text argument is refused");
    require(refuses("MoveTrack", R"({"track": 1, "to": 2, "by": 1})", "no \"by\""), "unknown argument names are refused");
    require(refuses("ColorTrack", "[1, 2]", "object"), "arguments must be an object");
}

static void parameterCommandTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    cmd::CommandEngine commands(c);
    const auto& d = c.document();
    c.pushDocumentToEngine();
    engine.tracks[0].mute.store(true);
    c.trackSettingsEdited(0); c.markAsNewBaseline();
    const auto before = d;
    const auto history = historyOf(c);
    const std::vector<cmd::Command> mix{cmd::SetTrackVolume{0, .5}, cmd::SetTrackPan{0, -.25}};
    const auto preview = commands.preview(mix);
    require(preview.ok && preview.changed && preview.changes.size() == 2
        && preview.after.tracks[0].settings.gain == .5f && preview.after.tracks[0].settings.pan == -.25f
        && preview.changes[0].contains("linear gain") && preview.changes[1].contains("Track 1"),
        "parameter preview describes and predicts both values");
    require(alien::sameContent(d, before) && historyOf(c) == history
        && engine.tracks[0].gain.load() == 1 && engine.tracks[0].pan.load() == 0,
        "parameter preview touches neither document, history nor live controls");
    require(commands.batch(mix, "Balance track").ok && alien::sameContent(d, preview.after)
        && engine.tracks[0].gain.load() == .5f && engine.tracks[0].pan.load() == -.25f
        && d.tracks[0].settings.mute && engine.tracks[0].mute.load(),
        "parameter execution matches preview, publishes controls and preserves unrelated settings");
    require(c.undoLabel() == "Balance track" && commands.undo() && !c.canUndo()
        && alien::sameContent(d, before) && engine.tracks[0].gain.load() == 1 && engine.tracks[0].pan.load() == 0,
        "one undo restores both document and live controls");
    require(commands.redo() && engine.tracks[0].gain.load() == .5f && engine.tracks[0].pan.load() == -.25f,
        "one redo restores both parameters");
    const auto mixed = d;
    const auto mixedHistory = historyOf(c);
    const auto failed = commands.batch({cmd::SetTrackVolume{0, .75}, cmd::SetTrackPan{0, 1.01}}, "Invalid mix");
    require(!failed.ok && failed.failedCommand == 1 && alien::sameContent(d, mixed)
        && historyOf(c) == mixedHistory && engine.tracks[0].gain.load() == .5f && engine.tracks[0].pan.load() == -.25f,
        "a later invalid parameter prevents every earlier write in the batch");
    for (const auto& value : std::vector<cmd::Command>{cmd::SetTrackVolume{0, .5}, cmd::SetTrackPan{0, -.25},
             cmd::SetTrackVolume{0, std::nextafter(.5, 1.0)}}) {
        const auto result = commands.execute(value);
        require(result.ok && !result.changed && historyOf(c) == mixedHistory,
            "unchanged values, including values equal at stored float precision, create no history");
    }
    require(commands.undo(), "prepare redo history");
    const auto redoHistory = historyOf(c);
    for (const auto& value : std::vector<cmd::Command>{cmd::SetTrackVolume{-1, 1}, cmd::SetTrackPan{99, 0},
             cmd::SetTrackVolume{0, -.001}, cmd::SetTrackVolume{0, 2.000000000001}, cmd::SetTrackPan{0, -1.000000000001},
             cmd::SetTrackVolume{0, std::numeric_limits<double>::infinity()},
             cmd::SetTrackPan{0, std::numeric_limits<double>::quiet_NaN()}}) {
        const auto result = commands.execute(value);
        require(!result.ok && result.error.isNotEmpty() && result.failedCommand == 0
            && historyOf(c) == redoHistory && alien::sameContent(d, before)
            && engine.tracks[0].gain.load() == 1 && engine.tracks[0].pan.load() == 0,
            "invalid targets/ranges/non-finite values preserve redo, document and engine");
    }
    c.setExternalBusy(true);
    require(!commands.execute(cmd::SetTrackVolume{0, .3}).ok && !c.setTrackVolume(0, .3)
        && !c.setTrackPan(0, .3) && historyOf(c) == redoHistory
        && engine.tracks[0].gain.load() == 1 && engine.tracks[0].pan.load() == 0, "busy project refuses parameter writes");
    c.setExternalBusy(false);
    require(!c.setTrackVolume(0, std::numeric_limits<double>::quiet_NaN()) && !c.setTrackPan(0, 2)
        && !c.setTrackVolume(-1, .5) && alien::sameContent(d, before)
        && engine.tracks[0].gain.load() == 1 && engine.tracks[0].pan.load() == 0, "controller setters also validate direct callers");
    require(commands.batch({cmd::SetTrackVolume{0, 0}, cmd::SetTrackPan{0, -1}}, "Left silence").ok
        && d.tracks[0].settings.gain == 0 && d.tracks[0].settings.pan == -1,
        "lower endpoints are valid");
    require(commands.execute(cmd::SetTrackVolume{0, 2}).ok && c.undoLabel() == "Set track volume"
        && commands.execute(cmd::SetTrackPan{0, 1}).ok && c.undoLabel() == "Set track pan",
        "upper endpoints are valid and individual commands have named undo steps");
    const auto structureBase = d;
    require(commands.batch({cmd::CreateTrack{}, cmd::SetTrackVolume{4, .25}, cmd::MoveTrack{4, 0},
             cmd::SetTrackPan{0, .5}, cmd::SetTrackVolume{0, .25}}, "Create mixed track").ok
        && d.tracks[0].settings.gain == .25f && d.tracks[0].settings.pan == .5f
        && engine.tracks[0].gain.load() == .25f && engine.tracks[0].pan.load() == .5f,
        "parameters follow sequential create/reorder operations, including an unchanged command");
    require(commands.undo() && alien::sameContent(d, structureBase), "mixed structural/parameter batch is one undo step");
}

static void parameterParseTests() {
    juce::String error;
    require(cmd::name(cmd::SetTrackVolume{}) == "SetTrackVolume" && cmd::name(cmd::SetTrackPan{}) == "SetTrackPan",
        "parameter commands have stable external names");
    for (const auto& command : std::vector<cmd::Command>{cmd::SetTrackVolume{2, .125}, cmd::SetTrackPan{1, -.75}}) {
        const auto parsed = cmd::parse(cmd::name(command), cmd::arguments(command), error);
        require(parsed && parsed->index() == command.index()
            && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)),
            "parameter commands round-trip by stable name and arguments");
    }
    for (const char* json : {R"({"track":0,"gain":0})", R"({"track":0,"gain":1.5})"})
        require(cmd::parse("SetTrackVolume", juce::JSON::parse(json), error).has_value(), "integer and decimal gains parse");
    require(cmd::parse("SetTrackPan", juce::JSON::parse(R"({"track":0,"pan":-0.25})"), error).has_value(),
        "signed pan values parse by their external name");
    for (const char* json : {R"({"track":0})", R"({"track":0,"gain":true})", R"({"track":0,"gain":"0.5"})",
                             R"({"track":0,"gain":null})", R"({"track":0,"gain":1,"extra":0})",
                             R"({"track":0.5,"gain":1})"})
        require(!cmd::parse("SetTrackVolume", juce::JSON::parse(json), error) && error.isNotEmpty(),
            "missing, mistyped, fractional-index and unknown arguments are refused");
    const auto valid = cmd::arguments(cmd::SetTrackPan{0, .5});
    for (const double value : {std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()}) {
        auto args = valid.clone(); args.getDynamicObject()->setProperty("pan", value);
        require(!cmd::parse("SetTrackPan", args, error) && error.contains("finite-number"), "non-finite numeric variants are refused");
    }
}

static void muteSoloTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(c.setTrackVolume(0, .5) && c.setTrackPan(0, -.25) && c.setTrackSolo(2, true), "prepare unrelated settings");
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto history = historyOf(c);
    const std::vector<cmd::Command> edits{cmd::SetTrackMute{0, true}, cmd::SetTrackSolo{1, true}};
    const auto preview = commands.preview(edits);
    require(preview.ok && preview.changed && preview.changes.size() == 2
        && preview.changes[0].contains("Mute") && preview.changes[1].contains("Solo")
        && preview.after.tracks[0].settings.mute && preview.after.tracks[1].settings.solo,
        "mute/solo preview predicts and describes the requested states");
    require(alien::sameContent(before, c.document()) && historyOf(c) == history
        && !engine.tracks[0].mute.load() && !engine.tracks[1].solo.load(), "preview has no live or history side effects");
    require(commands.batch(edits, "Audition tracks").ok && alien::sameContent(preview.after, c.document())
        && engine.tracks[0].mute.load() && engine.tracks[1].solo.load() && engine.tracks[2].solo.load()
        && engine.tracks[0].gain.load() == .5f && engine.tracks[0].pan.load() == -.25f,
        "execution matches preview, preserves mix values and does not exclusively solo");
    require(c.undoLabel() == "Audition tracks" && commands.undo() && !c.canUndo()
        && alien::sameContent(before, c.document()) && !engine.tracks[0].mute.load()
        && !engine.tracks[1].solo.load() && engine.tracks[2].solo.load(), "one undo restores document and live states");
    const auto redoHistory = historyOf(c);
    for (const auto& edit : std::vector<cmd::Command>{cmd::SetTrackMute{0, false}, cmd::SetTrackSolo{1, false}}) {
        const auto result = commands.execute(edit);
        require(result.ok && !result.changed && historyOf(c) == redoHistory, "unchanged booleans preserve redo and create no history");
    }
    const auto invalid = commands.batch({cmd::SetTrackMute{0, true}, cmd::SetTrackSolo{99, true}}, "Invalid audition");
    require(!invalid.ok && invalid.failedCommand == 1 && historyOf(c) == redoHistory
        && alien::sameContent(before, c.document()) && !engine.tracks[0].mute.load(), "invalid later target prevents every batch write");
    require(!commands.execute(cmd::SetTrackMute{-1, true}).ok && !c.setTrackMute(-1, true)
        && !c.setTrackSolo(c.document().trackCount(), true), "negative and out-of-range targets are refused");
    c.setExternalBusy(true);
    require(!commands.execute(cmd::SetTrackSolo{0, true}).ok && !c.setTrackMute(0, true) && !c.setTrackSolo(0, true),
        "busy commands and direct setters refuse writes");
    c.setExternalBusy(false);
    require(historyOf(c) == redoHistory && alien::sameContent(before, c.document())
        && !engine.tracks[0].mute.load() && !engine.tracks[0].solo.load(), "refusals preserve document, live controls and history");
    require(commands.redo() && engine.tracks[0].mute.load() && engine.tracks[1].solo.load(), "redo restores the complete audition");
    require(commands.execute(cmd::SetTrackMute{0, false}).ok && c.undoLabel() == "Set track mute"
        && !engine.tracks[0].mute.load(), "explicit unmute uses a named undo step");
    require(commands.execute(cmd::SetTrackSolo{1, false}).ok && c.undoLabel() == "Set track solo"
        && !engine.tracks[1].solo.load() && engine.tracks[2].solo.load(), "explicit unsolo preserves other solo states");
    const auto structureBase = c.document();
    const std::vector<cmd::Command> structure{cmd::CreateTrack{}, cmd::SetTrackMute{4, true}, cmd::MoveTrack{4, 0},
        cmd::SetTrackSolo{0, true}, cmd::SetTrackMute{0, true}};
    const auto structurePreview = commands.preview(structure);
    require(structurePreview.ok && commands.batch(structure, "Create audition track").ok
        && structurePreview.after.trackCount() == c.document().trackCount()
        && structurePreview.after.tracks[0].settings.mute == c.document().tracks[0].settings.mute
        && structurePreview.after.tracks[0].settings.solo == c.document().tracks[0].settings.solo
        && engine.tracks[0].mute.load() && engine.tracks[0].solo.load(),
        "boolean commands follow create/reorder in a batch, including a repeated state");
    require(commands.undo() && alien::sameContent(structureBase, c.document()), "structural/boolean batch is one undo step");
}

static void muteSoloParseTests() {
    juce::String error;
    require(cmd::name(cmd::SetTrackMute{}) == "SetTrackMute" && cmd::name(cmd::SetTrackSolo{}) == "SetTrackSolo", "stable mute/solo names");
    for (const auto& edit : std::vector<cmd::Command>{cmd::SetTrackMute{0, true}, cmd::SetTrackMute{1, false},
                                                   cmd::SetTrackSolo{2, true}, cmd::SetTrackSolo{3, false}}) {
        const auto parsed = cmd::parse(cmd::name(edit), juce::JSON::parse(juce::JSON::toString(cmd::arguments(edit))), error);
        require(parsed && parsed->index() == edit.index()
            && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(edit)), "boolean commands round-trip through JSON");
    }
    for (const auto* key : {"muted", "soloed"}) {
        const juce::String command = juce::String(key) == "muted" ? "SetTrackMute" : "SetTrackSolo";
        for (const auto* value : {"0", "1", "0.0", "\"true\"", "null", "[]", "{}"}) {
            const auto json = "{\"track\":0,\"" + juce::String(key) + "\":" + value + "}";
            require(!cmd::parse(command, juce::JSON::parse(json), error) && error.contains("boolean"), "boolean arguments reject truthy numbers, strings, null and containers");
        }
        require(!cmd::parse(command, juce::JSON::parse(R"({"track":0})"), error), "missing boolean is refused");
        const auto args = juce::JSON::parse("{\"track\":true,\"" + juce::String(key) + "\":true}");
        require(!cmd::parse(command, args, error) && error.contains("whole-number"), "boolean track indices are refused");
        require(!cmd::parse(command, juce::JSON::parse("{\"track\":0,\"" + juce::String(key) + "\":true,\"toggle\":true}"), error),
            "unknown boolean command arguments are refused");
    }
}

static void continuousCommandTests() {
    ToneEngine engine; alien::ProjectController c(engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine(); const auto baseline = c.document();
    require(commands.execute(cmd::SetTrackVolume{0, .8}, "drag-1", true).ok
        && commands.execute(cmd::SetTrackVolume{0, .6}, "drag-1", true).ok, "continuous commands accept live updates");
    require(c.undo() && !c.canUndo() && alien::sameContent(c.document(), baseline) && c.redo() && engine.tracks[0].gain.load() == .6f,
        "continuous command updates are one undo step with final-value redo");
    require(commands.execute(cmd::SetTrackVolume{0, .4}, "drag-2", true).ok && c.undo() && engine.tracks[0].gain.load() == .6f,
        "a new gesture key creates a separate undo step");
    const auto history = historyOf(c);
    require(commands.execute(cmd::SetTrackVolume{0, .6}, "drag-3", true).ok && historyOf(c) == history,
        "no-op gestures preserve redo and history");
    require(!commands.execute(cmd::SetTrackPan{0, 2}, "invalid", true).ok && historyOf(c) == history,
        "continuous editing retains strict command validation");
    require(commands.execute(cmd::SetTrackVolume{0, .5}, "interrupted", true).ok
        && commands.execute(cmd::SetTrackMute{1, true}).ok
        && commands.execute(cmd::SetTrackVolume{0, .3}, "interrupted", true).ok, "prepare an interleaved edit");
    require(c.undo() && engine.tracks[0].gain.load() == .5f && engine.tracks[1].mute.load(), "grouping never absorbs an unrelated intervening command");
}

#include "MidiClipCommandTests.h"
#include "DeleteClipCommandTests.h"
#include "ClipboardClipCommandTests.h"
#include "MoveClipCommandTests.h"
#include "AllClipDuplicateTests.h"
#include "RackCommandTests.h"
#include "RemoveClipAudioTests.h"
#include "ImportClipAudioCommandTests.h"

static void relinkAudioCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    cmd::CommandEngine commands(controller);
    auto offline = controller.document();
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const auto old = folder.getChildFile("old").getChildFile("relink.wav");
    const auto recovered = folder.getChildFile("relink.wav");
    alien::SessionClip missing;
    missing.audioFilePath = old.getFullPathName();
    missing.audioFileName = old.getFileName();
    for (int scene = 0; scene < 4; ++scene) offline.setClip(0, scene, missing);
    controller.revertTo(offline);
    controller.markAsNewBaseline();

    const auto audio = importFixtureClip();
    auto prepared = std::make_shared<alien::ProjectController::PreparedRelink>();
    prepared->folder = folder;
    prepared->scope = offline.identityScope;
    for (int scene = 0; scene < 4; ++scene) {
        const auto cell = scene == 3 ? alien::library::ClipId{} : offline.cellClip(0, scene);
        const auto decoded = scene == 2 ? alien::RelinkedAudio{} : alien::RelinkedAudio{recovered, audio, {}};
        prepared->targets.push_back({{false, 0, scene, old.getFullPathName(), {}, false},
                                     offline.tracks[0].id, offline.scenes[scene].id, cell, decoded});
    }

    const auto bytes = controller.availableAudioBytes();
    const auto history = historyOf(controller);
    const auto relink = cmd::RelinkAudio{prepared};
    const auto preview = commands.preview(relink);
    require(preview.ok && preview.changed && preview.after.clip(0, 0).audio == audio
            && preview.after.clip(0, 1).audio == audio && preview.after.clip(0, 2).audioOffline()
            && preview.after.clip(0, 3).audioOffline(), "relink preview shows shared recovery and skips unmatched or stale targets");
    require(alien::sameContent(offline, controller.document()) && controller.availableAudioBytes() == bytes
            && historyOf(controller) == history, "relink preview leaves media, document, and history alone");
    require(!commands.batch({cmd::RenameTrack{0, "Pending"}, relink}, "Mixed").ok
            && alien::sameContent(offline, controller.document()), "mixed batch refuses before applying either command");
    require(commands.execute(relink).changed && alien::sameContent(preview.after, controller.document())
            && controller.availableAudioBytes() == bytes - audio->decodedBytes()
            && controller.undoLabel() == "Relink audio", "execute matches Preview and retains the shared decode once");
    require(commands.undo() && alien::sameContent(offline, controller.document()), "undo restores all offline references");
    auto stale = std::make_shared<alien::ProjectController::PreparedRelink>(*prepared);
    ++stale->scope;
    require(!commands.execute(cmd::RelinkAudio{stale}).ok && commands.redo()
            && alien::sameContent(preview.after, controller.document()), "stale project refusal preserves Redo");
    require(!commands.execute(relink).changed, "retrying a result with no remaining matches is a no-op");
}
#include "SendReturnCommandTests.h"
#include "StripBusCommandTests.h"
#include "RoutingCommandTests.h"
#include "DeviceCommandTests.h"
#include "PluginPresetCommandTests.h"
#include "AudioGrooveWarp.h"
#include "MacroModulate.h"
#include "RackMacroCommandTests.h"
#include "RackMacroAutomationTests.h"
#include "RackPresetTests.h"
#include "InstrumentRackPresetTests.h"
#include "MacroVariationTests.h"
#include "ClipAudioLoopTests.h"
#include "ClipFollowTests.h"
#include "ClipLaunchTests.h"
#include "SceneTriggerTests.h"
#include "AudioToMidiTests.h"
#include "PitchCorrectClipTests.h"
#include "DenoiseTests.h"
#include "PlugStudioTests.h"
#include "PlugStudioViewTests.h"
#include "DeviceBuilderTests.h"
#include "SessionPlaylistTests.h"
#include "SampleCleanTests.h"
#include "PitchNoteEditTests.h"
#include "NoteTimingEditTests.h"
#include "ClipTempoTests.h"
#include "AudioLoopRecordingTests.h"
#include "InternalInputTests.h"
#include "MasteringChainTests.h"
#include "CrossFamilyPluginTests.h"
#include "InstrumentLayerCommandTests.h"
#include "ParallelChainCommandTests.h"
#include "MasterVolumeCommandTests.h"
#include "TempoCommandTests.h"
#include "RackChannelCommandTests.h"
#include "RackPatternCommandTests.h"
#include "RackSoundCommandTests.h"
#include "RackContentCommandTests.h"
#include "SongMarkerCommandTests.h"
#include "SongSectionChordCommandTests.h"
#include "SongClipCommandTests.h"
#include "SongWarpCommandTests.h"
#include "SongPlaceCommandTests.h"
#include "SongPasteCommandTests.h"
#include "ClipNotesCommandTests.h"
#include "RackSliceCommandTests.h"
#include "RackKeySliceCommandTests.h"
#include "RackMultisampleCommandTests.h"
#include "RackKeyZoneCommandTests.h"
#include "RackGranularCommandTests.h"
#include "RackSampleShapeCommandTests.h"
#include "RackDrumCommandTests.h"
#include "RackStringCommandTests.h"
#include "RackSoundFontCommandTests.h"
#include "RackResynthesisCommandTests.h"
#include "SceneFollowTests.h"
#include "PerformanceRecordingTests.h"
#include "RackLayerCommandTests.h"
#include "ProjectSettingCommandTests.h"
#include "StepCommandTests.h"
#include "TrackSoundCommandTests.h"
#include "TrackSoundSettingsTests.h"
#include "TrackRecordingCommandTests.h"
#include "SongPlacementCommandTests.h"
#include "ProjectSettingsCommandTests.h"
#include "DrumPadCommandTests.h"
#include "SongSectionMoveCommandTests.h"
#include "SongSectionCopyCommandTests.h"
#include "SongSectionSwapCommandTests.h"
#include "AutomationCommandTests.h"
#include "ControlSurfaceTests.h"
#include "AutomationWriterTests.h"
#include "AutomationClipsTests.h"
#include "AutomationLinksTests.h"
#include "ClipGrooveTests.h"
#include "TempoRampTests.h"
#include "AutomationToolsTests.h"
#include "SongLengthCommandTests.h"
#include "SongTakeCommandTests.h"
#include "RecordedTakeCommandTests.h"
#include "SceneCommandTests.h"
#include "TrackStructureCommandTests.h"

static void freezeCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    cmd::CommandEngine commands(controller);
    alien::test::setNotes(controller, 0, 0, patternWith(60));
    require(alien::test::placeSongClip(controller, 0, 0, 0, nullptr, alien::PianoRollPattern::ticksPerStep * 4), "place original for freeze");
    controller.markAsNewBaseline();
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("freeze-command.wav");
    const auto before = controller.document();
    const auto remaining = controller.availableAudioBytes();
    cmd::FreezeTrack freeze{alien::freeze_edit::capture(before, 0), file, importFixtureClip()};
    const auto prediction = commands.preview(freeze);
    require(prediction.ok && prediction.changed && !controller.canUndo()
        && controller.availableAudioBytes() == remaining, "freeze Preview leaves storage and history alone");
    auto stale = freeze;
    ++stale.target.scope;
    require(!commands.execute(stale).ok && controller.availableAudioBytes() == remaining
        && alien::sameContent(before, controller.document()), "stale freeze leaves the document and storage alone");
    require(commands.execute(freeze).changed && controller.isTrackFrozen(0)
        && alien::sameContent(prediction.after, controller.document())
        && controller.undoLabel() == "Freeze track", "install matches Preview as one Undo step");
    require(commands.undo() && alien::sameContent(before, controller.document()), "Undo restores original clips");
    require(commands.redo() && alien::sameContent(prediction.after, controller.document()), "Redo restores the freeze");
}

// PARITY-32 part 3: SetTrackFolders is one Undo step, is refused for a track that is not there, has a script form,
// and a deleted track leaves its folder.
static void trackFolderCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();
    require(c.addTrack() && c.addTrack(), "there are enough tracks");
    const auto t0 = d.trackId(alien::TrackRole::session, 0), t1 = d.trackId(alien::TrackRole::session, 1), t2 = d.trackId(alien::TrackRole::session, 2);
    alien::TrackFolders folders;
    const auto id = folders.create("Strings", {t0, t1, t2});
    folders.setCollapsed(id, true);
    const cmd::SetTrackFolders set{folders};
    require(commands.execute(set).changed && d.trackFolders == folders && c.undoLabel() == "Change track folders", "SetTrackFolders sets the folders");
    require(c.undo() && d.trackFolders.empty() && c.redo() && d.trackFolders == folders, "one Undo step");
    require(!commands.execute(cmd::SetTrackFolders{[&] { alien::TrackFolders bad; bad.create("x", {alien::TrackId{987654}}); return bad; }()}).ok && d.trackFolders == folders,
            "a folder naming a track that is not there is refused");
    require(alien::toProjectData(d).trackFolders == folders && alien::fromProjectData(alien::toProjectData(d)).trackFolders == folders, "the folders go into the saved project and come back");
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
    const auto* back = parsed ? std::get_if<cmd::SetTrackFolders>(&*parsed) : nullptr;
    require(back && back->folders == folders, "SetTrackFolders round-trips through its script form");
    require(!cmd::parse("SetTrackFolders", juce::JSON::parse("{\"next\": 1, \"folders\": [{\"id\": 1, \"name\": \"x\", \"collapsed\": false, \"members\": []}]}"), error), "an empty folder in a script is refused");
    require(commands.execute(cmd::DeleteTrack{1}).changed && d.trackFolders.find(id) && d.trackFolders.find(id)->members.size() == 2 && !d.trackFolders.folderOf(t1),
            "a deleted track leaves its folder");
    require(c.undo() && d.trackFolders == folders, "undoing the delete brings the track back into the folder");
}

// PARITY-32 part 3b / playlists: each playlist change is one Undo step with a script form, and a frozen or missing track refuses.
static void trackVersionCommandChecks() {
    using Action = cmd::TrackVersionAction;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& song = c.document().timeline;
    require(commands.execute(cmd::PlaceSongClip{0, 0, 0, 3840}).changed, "a clip to playlist");
    require(commands.execute(cmd::EditTrackVersion{0, Action::add, 0, {}}).changed && song.versions.size() == 2 && song.parked.size() == 1
                && c.undoLabel() == "Change track playlists", "a new playlist");
    require(c.undo() && song.versions.empty() && song.parked.empty() && c.redo() && song.versions.size() == 2, "one Undo step");
    require(commands.execute(cmd::EditTrackVersion{0, Action::rename, 2, "Sparse"}).changed && song.versions[1].name == "Sparse", "rename");
    require(commands.execute(cmd::DeleteSongClips{{song.regions[0].id}, false}).changed, "empty the new playlist");
    require(commands.execute(cmd::EditTrackVersion{0, Action::play, 1, {}}).changed && song.regions.size() == 1, "the old playlist still has the clip");
    const auto same = commands.execute(cmd::EditTrackVersion{0, Action::play, 1, {}});
    require(same.ok && !same.changed, "playing the playing playlist changes nothing");
    require(!commands.execute(cmd::EditTrackVersion{0, Action::play, 3, {}}).ok && !commands.execute(cmd::EditTrackVersion{99, Action::add, 0, {}}).ok
                && !commands.execute(cmd::EditTrackVersion{0, Action::rename, 1, "  "}).ok, "a missing playlist, a missing track and a blank name are refused");
    juce::String error;
    const cmd::EditTrackVersion rename{0, Action::rename, 2, "Chorus"};
    const auto parsed = cmd::parse(cmd::name(cmd::Command{rename}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{rename}))), error);
    if (!parsed) std::cerr << "parse: " << error << " | " << juce::JSON::toString(cmd::arguments(cmd::Command{rename})) << '\n';
    const auto* back = parsed ? std::get_if<cmd::EditTrackVersion>(&*parsed) : nullptr;
    require(back && back->track == 0 && back->action == Action::rename && back->version == 2 && back->name == "Chorus", "EditTrackVersion round-trips through its script form");
    require(!cmd::parse("EditTrackVersion", juce::JSON::parse("{\"track\": 0, \"action\": \"swap\"}"), error), "an unknown action is refused");
    // Comp the parked playlist's clip range back into the empty active arrangement.
    require(commands.execute(cmd::EditTrackVersion{0, Action::play, 2, {}}).changed && song.regions.empty(), "switch to the empty playlist");
    require(commands.execute(cmd::CompTrackPlaylist{0, 1, 0, 3840}).changed && song.regions.size() == 1 && song.parked.size() == 1
                && c.undoLabel() == "Comp track playlist", "comp from the inactive playlist");
    const auto compScript = cmd::CompTrackPlaylist{0, 1, 0, 1920};
    const auto parsedComp = cmd::parse(cmd::name(cmd::Command{compScript}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{compScript}))), error);
    const auto* backComp = parsedComp ? std::get_if<cmd::CompTrackPlaylist>(&*parsedComp) : nullptr;
    require(backComp && backComp->track == 0 && backComp->playlist == 1 && backComp->start == 0 && backComp->end == 1920, "CompTrackPlaylist round-trips");
    require(!commands.execute(cmd::CompTrackPlaylist{0, 2, 0, 3840}).ok, "comping the active playlist is refused");
    require(commands.execute(cmd::EditTrackVersion{0, Action::remove, 2, {}}).changed && song.versions.empty(), "delete the other playlist");
}

// T1-07: what a one-track Song of one held note sounds like with these envelopes: the energy of each channel in the first
// eighth of each of its two bars (120 BPM, 48 kHz).
static std::array<double, 4> midiEnvelopeEnergy(const alien::timeline::Timeline& timeline) {
    auto song = std::make_unique<alien::ArrangementPlayback>();
    song->timeline = timeline;
    alien::PianoRollPattern held; held.add(69, 0, 32, 0.8f);
    song->clips[0][0].pattern = held;
    auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000); engine->patternMode.store(2);
    engine->arrangementMailbox.publish(*song); engine->playing.store(true);
    std::array<float, 256> left{}, right{}; std::array<double, 4> energy{};
    for (int frame = 0; frame < 192000; frame += 256) {
        float* output[]{left.data(), right.data()};
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 256, {});
        for (int i = 0; i < 256; ++i) {
            const int at = frame + i, bar = at / 96000;
            if (bar > 1 || at % 96000 < 1024 || at % 96000 >= 12000) continue;
            energy[static_cast<std::size_t>(bar * 2)] += left[i] * left[i];
            energy[static_cast<std::size_t>(bar * 2 + 1)] += right[i] * right[i];
        }
    }
    return energy;
}

// PARITY-18 part 2 and T1-07: a clip envelope edit has a script form, a MIDI clip takes one, and it can repeat.
static void clipEnvelopeCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& song = c.document().timeline;
    require(commands.execute(cmd::PlaceSongClip{0, 0, 0, 3840}).changed, "a MIDI clip");
    const cmd::SetSongClipEnvelope set{song.regions[0].id, alien::timeline::ClipEnvelopeTarget::pan, {{0, -0.5f}, {960, 0.5f}}};
    require(commands.execute(set).changed && song.regions[0].panEnvelope == set.points && song.regions[0].panLoop == 0, "a MIDI clip takes an envelope");
    const auto id = song.regions[0].id;
    const cmd::SetSongClipEnvelope repeat{id, alien::timeline::ClipEnvelopeTarget::volume, {{0, 1.0f}, {1920, 0.0f}}, 3840};
    require(commands.execute(repeat).changed && song.regions[0].volumeLoop == 3840, "an envelope can repeat at its own length");
    require(commands.execute(cmd::SetSongClipEnvelope{id, repeat.target, {{0, 1.0f}, {960, 0.0f}}}).changed && song.regions[0].volumeLoop == 3840,
            "editing the points keeps the loop");
    require(!commands.execute(cmd::SetSongClipEnvelope{id, repeat.target, repeat.points, -1}).ok, "a negative loop is refused");
    require(c.undo() && c.undo() && song.regions[0].volumeEnvelope.empty() && song.regions[0].volumeLoop == 0, "undo removes the envelope and its loop");
    require(c.redo(), "redo");
    {
        juce::String why;
        const auto looped = cmd::parse(cmd::name(cmd::Command{repeat}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{repeat}))), why);
        const auto* again = looped ? std::get_if<cmd::SetSongClipEnvelope>(&*looped) : nullptr;
        require(again && again->loop == std::int64_t{3840}, "the loop round-trips through the script form");
        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        alien::SessionProjectData loaded;
        require(alien::parseSessionProject(json, loaded, why) && loaded.timeline.regions[0].volumeLoop == 3840, "the loop is saved");
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 112);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, why), "a format 112 file cannot hold a loop");
    }
    {
        alien::timeline::Timeline t; t.setLengthBars(2);
        require(t.placeBars(0, 0, 0, 2), "a two-bar clip");
        const auto clip = t.regions[0].id;
        const auto plain = midiEnvelopeEnergy(t);
        require(plain[0] > 1.0 && plain[1] > 1.0 && plain[2] > 1.0, "the held note sounds");
        require(t.setEnvelope(clip, alien::timeline::ClipEnvelopeTarget::volume, {{0, 1.0f}, {1920, 0.0f}}), "fade out by half a bar");
        const auto once = midiEnvelopeEnergy(t);
        require(once[0] > plain[0] * 0.3 && once[2] < plain[2] * 0.001, "the envelope silences the second bar");
        require(t.setEnvelope(clip, alien::timeline::ClipEnvelopeTarget::volume, {{0, 1.0f}, {1920, 0.0f}}, 3840), "repeat every bar");
        require(midiEnvelopeEnergy(t)[2] > plain[2] * 0.3, "a looped envelope starts again in the second bar");
        require(t.setEnvelope(clip, alien::timeline::ClipEnvelopeTarget::volume, {}) && t.find(clip)->volumeLoop == 0, "no points, no loop");
        require(t.setEnvelope(clip, alien::timeline::ClipEnvelopeTarget::pan, {{0, -1.0f}}), "pan hard left");
        const auto left = midiEnvelopeEnergy(t);
        require(left[0] > plain[0] * 0.3 && left[1] < plain[1] * 0.001, "a pan envelope turns the other side down");
    }
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
    const auto* back = parsed ? std::get_if<cmd::SetSongClipEnvelope>(&*parsed) : nullptr;
    require(back && back->clip == set.clip && back->target == set.target && back->points == set.points, "SetSongClipEnvelope round-trips through its script form");
    require(!cmd::parse("SetSongClipEnvelope", juce::JSON::parse("{\"clip\": 1, \"target\": \"pitch\", \"points\": []}"), error), "an unknown target is refused");
    // PARITY-18 residual: velocity and CC1 envelopes on a MIDI clip (format 124).
    {
        require(commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::velocity, {{0, 2.0f}, {1920, 0.5f}}}).changed
                    && song.regions[0].velocityEnvelope.size() == 2,
                "a MIDI clip takes a velocity envelope");
        require(commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::cc, {{0, 0.0f}, {3840, 1.0f}}, 1920}).changed
                    && song.regions[0].ccLoop == 1920,
                "a MIDI clip takes a CC1 envelope with its own loop");
        require(c.undo() && c.undo() && song.regions[0].velocityEnvelope.empty() && song.regions[0].ccEnvelope.empty(),
                "undo removes velocity and CC envelopes");
        const cmd::SetSongClipEnvelope velocity{id, alien::timeline::ClipEnvelopeTarget::velocity, {{0, 0.25f}}};
        juce::String why;
        const auto parsedVelocity = cmd::parse(cmd::name(cmd::Command{velocity}),
                                               juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{velocity}))), why);
        const auto* again = parsedVelocity ? std::get_if<cmd::SetSongClipEnvelope>(&*parsedVelocity) : nullptr;
        require(again && again->target == alien::timeline::ClipEnvelopeTarget::velocity && again->points.size() == 1,
                "velocity round-trips through the script form");
        require(commands.execute(velocity).changed, "set a soft velocity envelope");
        const auto soft = midiEnvelopeEnergy(song);
        require(commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::velocity, {{0, 1.0f}}}).changed, "full velocity");
        const auto full = midiEnvelopeEnergy(song);
        require(soft[0] > 0.1 && soft[0] < full[0] * 0.5, "a lower velocity envelope makes the note quieter");
        require(commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::velocity, {}}).changed, "clear velocity");
        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        alien::SessionProjectData loaded;
        require(commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::cc, {{0, 0.75f}}}).changed, "a CC point to save");
        const auto withCc = alien::serializeSessionProject(alien::toProjectData(c.document()));
        require(alien::parseSessionProject(withCc, loaded, why) && loaded.timeline.regions[0].ccEnvelope.size() == 1
                    && static_cast<int>(juce::JSON::parse(withCc).getProperty("version", 0)) >= 124,
                "CC envelopes save in format 124");
        auto old = juce::JSON::parse(withCc);
        old.getDynamicObject()->setProperty("version", 123);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, why), "format 123 cannot hold velocity/CC envelopes");
        (void)json;
    }
    // PARITY-18: the cc envelope drives a controller of the user's choice (format 140).
    {
        const cmd::SetSongClipEnvelope quiet{id, alien::timeline::ClipEnvelopeTarget::cc, {{0, 0.25f}}, std::nullopt, 11};
        require(commands.execute(quiet).changed && song.regions[0].ccController == 11, "a cc envelope on CC11");
        const auto soft = midiEnvelopeEnergy(song);
        require(commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::cc, {{0, 1.0f}}}).changed
                    && song.regions[0].ccController == 11, "editing points keeps the chosen controller");
        require(soft[0] < midiEnvelopeEnergy(song)[0] * 0.5, "CC11 reaches the built-in synth");
        require(commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::cc, {{0, 1.0f}}, std::nullopt, 74}).changed
                    && song.regions[0].ccController == 74, "changing only the controller is an edit");
        require(c.undo() && song.regions[0].ccController == 11, "one Undo brings the controller back");
        require(!commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::cc, {{0, 1.0f}}, std::nullopt, 120}).ok,
                "channel mode messages are refused");
        juce::String why;
        const auto parsedCc = cmd::parse(cmd::name(cmd::Command{quiet}),
                                         juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{quiet}))), why);
        const auto* again = parsedCc ? std::get_if<cmd::SetSongClipEnvelope>(&*parsedCc) : nullptr;
        require(again && again->controller == 11, "the controller round-trips through the script form");
        const auto saved = alien::serializeSessionProject(alien::toProjectData(c.document()));
        alien::SessionProjectData loaded;
        require(alien::parseSessionProject(saved, loaded, why) && loaded.timeline.regions[0].ccController == 11
                    && static_cast<int>(juce::JSON::parse(saved).getProperty("version", 0)) >= 140,
                "the controller saves in format 140");
        auto old = juce::JSON::parse(saved);
        old.getDynamicObject()->setProperty("version", 136);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, why), "format 136 cannot hold another controller");
        require(commands.execute(cmd::SetSongClipEnvelope{id, alien::timeline::ClipEnvelopeTarget::cc, {}}).changed, "clear cc");
    }
}

// T2-03: the mastering assistant's settings are one Undo step, saved with the project, refused out of range and scriptable.
static void masteringSettingsCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();
    require(d.mastering.isDefault(), "a new project has the assistant's default settings and no reference");
    cmd::SetMasteringSettings set;
    set.settings.target = alien::mastering::Settings::customTarget;
    set.settings.customLufs = -12.5; set.settings.customTilt = 1.0; set.settings.customLow = -4.0;
    set.settings.strength = 2; set.settings.character = 1;
    set.settings.level = alien::reference::Match::asIs; set.settings.referencePath = "C:/music/reference.wav";
    require(commands.execute(set).changed && d.mastering == set.settings && c.undoLabel() == "Set mastering settings", "the command sets them");
    require(!commands.execute(set).changed, "the same settings again change nothing");
    require(c.undo() && d.mastering.isDefault() && c.redo() && d.mastering == set.settings, "one Undo step");
    for (int edit = 0; edit < 4; ++edit) {
        auto wild = set;
        if (edit == 0) wild.settings.target = 8;
        if (edit == 1) wild.settings.customLufs = -2.0;
        if (edit == 2) wild.settings.strength = 3;
        if (edit == 3) wild.settings.character = -1;
        require(!commands.execute(wild).ok && d.mastering == set.settings, "out-of-range settings are refused");
    }
    require(alien::toProjectData(d).mastering == set.settings, "they go into the saved project");
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
    const auto* back = parsed ? std::get_if<cmd::SetMasteringSettings>(&*parsed) : nullptr;
    require(back && back->settings == set.settings, "SetMasteringSettings round-trips through its script form");
    require(!cmd::parse("SetMasteringSettings", juce::JSON::parse("{\"target\": \"pop\"}"), error) && error.contains("strength"), "a part of the settings is refused");
    std::cout << "PASS: mastering settings command" << std::endl;
}

// P0 WS-2: SetSyncSource is one Undo step, is refused out of range and has a script form.
static void syncSourceCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();
    require(d.sync.isDefault(), "a new project follows the internal clock");
    cmd::SetSyncSource set; set.settings.source = alien::SyncSource::abletonLink;
    {
        const auto predicted = commands.preview(cmd::Command{set});
        require(predicted.ok && predicted.after.sync == set.settings, "preview predicts the source");
    }
    require(d.sync.isDefault(), "preview changes nothing");
    require(commands.execute(set).changed && d.sync == set.settings && c.undoLabel() == "Set sync source", "SetSyncSource sets the project's sync source");
    require(!commands.execute(set).changed, "the same source again changes nothing");
    require(c.undo() && d.sync.isDefault() && c.redo() && d.sync == set.settings, "one Undo step");
    cmd::SetSyncSource wild; wild.settings.source = static_cast<alien::SyncSource>(9);
    require(!commands.execute(wild).ok && d.sync == set.settings, "an unknown source is refused");
    require(alien::toProjectData(d).sync == set.settings, "the source goes into the saved project");
    require(cmd::describe(d, cmd::Command{set}).contains("Ableton Link"), "it describes itself");
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
    const auto* back = parsed ? std::get_if<cmd::SetSyncSource>(&*parsed) : nullptr;
    require(back && back->settings == set.settings, "SetSyncSource round-trips through its script form");
    require(!cmd::parse("SetSyncSource", juce::JSON::parse("{\"source\": \"wordclock\"}"), error) && error.contains("midiClock"), "an unknown source name is refused");
    std::cout << "PASS: sync source command" << std::endl;
}

// P0-04: SetExportSettings is one Undo step, is refused out of range and has a script form.
static void exportSettingsCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();
    require(d.exportSettings.isDefault(), "a new project exports a 48 kHz 24-bit WAV");
    const cmd::SetExportSettings set{{alien::ExportFormat::flac, 16, true, 44100}};
    require(commands.execute(set).changed && d.exportSettings == set.settings && c.undoLabel() == "Change export settings",
            "SetExportSettings sets the project's export settings");
    require(c.undo() && d.exportSettings.isDefault() && c.redo() && d.exportSettings == set.settings, "one Undo step");
    require(!commands.execute(cmd::SetExportSettings{{alien::ExportFormat::aiff, 32, false, 48000}}).ok && d.exportSettings == set.settings,
            "a 32-bit float AIFF is refused");
    require(!commands.execute(cmd::SetExportSettings{{alien::ExportFormat::wav, 24, false, 22050}}).ok, "a rate not offered is refused");
    require(alien::toProjectData(d).exportSettings == set.settings, "the settings go into the saved project");
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
    const auto* back = parsed ? std::get_if<cmd::SetExportSettings>(&*parsed) : nullptr;
    require(back && back->settings == set.settings, "SetExportSettings round-trips through its script form");
    require(!cmd::parse("SetExportSettings", juce::JSON::parse("{\"format\": \"mp3\", \"bitDepth\": 16, \"dither\": true, \"sampleRate\": 44100}"), error)
            && error.contains("flac"), "an unknown format name is refused");
    require(!cmd::parse("SetExportSettings", juce::JSON::parse("{\"format\": \"wav\", \"bitDepth\": 16}"), error), "every setting is given");
    {   // P0-04 part 3: normalize, as one Undo step, in the script form (optional there: off when left out) and the description.
        auto normalized = set; normalized.settings.normalize = true;
        require(commands.execute(normalized).changed && d.exportSettings.normalize && c.undo() && !d.exportSettings.normalize && c.redo(),
                "normalize is one Undo step");
        const auto again = cmd::parse(cmd::name(cmd::Command{normalized}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{normalized}))), error);
        const auto* got = again ? std::get_if<cmd::SetExportSettings>(&*again) : nullptr;
        require(got && got->settings.normalize, "normalize round-trips through the script form");
        const auto left = cmd::parse("SetExportSettings", juce::JSON::parse("{\"format\": \"wav\", \"bitDepth\": 24, \"dither\": false, \"sampleRate\": 48000}"), error);
        require(left && !std::get<cmd::SetExportSettings>(*left).settings.normalize, "a script that leaves normalize out does not normalize");
        require(cmd::describe(d, cmd::Command{normalized}).contains("normalized to -1 dBTP"), "it describes itself");
        auto loud = normalized; loud.settings.loudnessTarget = -16;   // T2-03
        const auto loudAgain = cmd::parse(cmd::name(cmd::Command{loud}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{loud}))), error);
        const auto* loudBack = loudAgain ? std::get_if<cmd::SetExportSettings>(&*loudAgain) : nullptr;
        require(loudBack && loudBack->settings == loud.settings, "a loudness target round-trips through the script form");
        auto wrong = loud; wrong.settings.loudnessTarget = -12;
        require(!commands.execute(wrong).ok, "a loudness target that is not offered is refused");
    }
}

// MIDI-09: SetProjectTuning is one Undo step, reaches the engine's tuning table and has a script form.
static void projectTuningCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();
    const auto& just = alien::tuning::builtIns().front();
    const cmd::SetProjectTuning set{juce::String(just.name), just.cents};
    require(commands.execute(set).changed && d.tuning == just, "SetProjectTuning sets the project tuning");
    require(std::abs(engine->tuning.frequency(67) - alien::ProjectTuning::rootHz * 1.5) < 1e-9, "the engine plays it at once");
    require(c.undo() && d.tuning.standard() && std::abs(engine->tuning.frequency(69) - 440.0) < 1e-9, "one Undo restores the standard tuning, in the engine too");
    require(c.redo() && d.tuning == just && std::abs(engine->tuning.frequency(67) - alien::ProjectTuning::rootHz * 1.5) < 1e-9, "and Redo brings it back");
    require(!commands.execute(cmd::SetProjectTuning{"bad", {700, 500}}).ok && d.tuning == just, "falling degrees are refused");
    require(commands.execute(cmd::SetProjectTuning{"", {600, 1200}}).changed && d.tuning.name == "Custom tuning", "a nameless tuning is called Custom tuning");
    require(commands.execute(cmd::SetProjectTuning{"ignored", {}}).changed && d.tuning.standard() && d.tuning.name.empty(), "no cents is the standard tuning");
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{set}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{set}))), error);
    const auto* back = parsed ? std::get_if<cmd::SetProjectTuning>(&*parsed) : nullptr;
    require(back && back->name == set.name && back->cents.size() == set.cents.size() && std::abs(back->cents[4] - set.cents[4]) < 1e-9,
            "SetProjectTuning round-trips through its script form");
    require(!cmd::parse("SetProjectTuning", juce::JSON::parse("{\"name\": \"x\", \"cents\": [\"700\"]}"), error), "cents must be numbers");
    // MIDI-09 part 3: a keyboard mapping goes with the tuning, in one Undo step, and in the script form.
    cmd::SetProjectTuning mapped{juce::String(just.name), just.cents};
    mapped.mapping.name = "A432"; mapped.mapping.reference = 69; mapped.mapping.referenceHz = 432.0;
    require(commands.execute(mapped).changed && d.tuning.mapping == mapped.mapping && std::abs(engine->tuning.frequency(69) - 432.0) < 1e-9,
            "a mapping reaches the engine: A plays 432 Hz");
    require(c.undo() && d.tuning.mapping.isDefault() && std::abs(engine->tuning.frequency(69) - 440.0) < 1e-9, "one Undo removes it");
    require(c.redo() && d.tuning.mapping == mapped.mapping, "and Redo brings it back");
    cmd::SetProjectTuning silentReference = mapped; silentReference.mapping.size = 2; silentReference.mapping.keys = {0, -1}; silentReference.mapping.reference = 61;
    const auto refused = commands.execute(silentReference);
    require(!refused.ok && refused.error.contains("reference") && d.tuning.mapping == mapped.mapping, "a silent reference key is refused, saying why");
    cmd::SetProjectTuning noScale; noScale.mapping = mapped.mapping;
    require(!commands.execute(noScale).ok, "a mapping with no tuning is refused");
    const auto mappedBack = cmd::parse(cmd::name(cmd::Command{mapped}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{mapped}))), error);
    const auto* mb = mappedBack ? std::get_if<cmd::SetProjectTuning>(&*mappedBack) : nullptr;
    require(mb && mb->mapping == mapped.mapping, "a mapping round-trips through the script form");
    require(!cmd::parse("SetProjectTuning", juce::JSON::parse("{\"name\": \"x\", \"cents\": [1200], \"mapping\": {\"keys\": []}}"), error),
            "a malformed script mapping is refused");
    std::cout << "PASS: project tuning command" << std::endl;
}


static void userScriptChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::script::UserScript script;
    constexpr auto valid = R"({
        "version": 1,
        "commands": [
            {"command": "RenameTrack", "args": {"track": 0, "name": "Script Bass"}},
            {"command": "SetTrackPan", "args": {"track": 0, "pan": -0.25}}
        ]
    })";
    const auto nameBefore = controller.document().tracks[0].name;
    const auto historyBefore = historyOf(controller);
    require(!script.apply(controller).ok, "script needs a preview");
    const auto review = script.preview(controller, valid);
    require(review.canApply && review.text.contains("Script Bass") && review.text.contains("Set pan"),
            "script shows the ordered Command Engine descriptions");
    require(controller.document().tracks[0].name == nameBefore && historyOf(controller) == historyBefore,
            "script preview preserves the project and history");

    const auto applied = script.apply(controller);
    require(applied.ok && applied.changed && controller.document().tracks[0].name == "Script Bass"
            && controller.document().tracks[0].settings.pan == -0.25 && controller.undoLabel() == "Run script",
            "script applies the entire preview as one named action");
    require(!script.apply(controller).ok, "review can only be applied once");
    require(controller.undo() && controller.document().tracks[0].name == nameBefore
            && controller.document().tracks[0].settings.pan == 0.0 && !controller.canUndo(),
            "one undo reverts every command");
    const auto undone = historyOf(controller);

    const auto invalid = script.preview(controller, R"({
        "version": 1,
        "commands": [
            {"command": "RenameTrack", "args": {"track": 0, "name": "Partial"}},
            {"command": "SetTrackPan", "args": {"track": 99, "pan": 0}}
        ]
    })");
    require(!invalid.canApply && invalid.text.startsWith("Command 2:") && !script.apply(controller).ok
            && controller.document().tracks[0].name == nameBefore && historyOf(controller) == undone,
            "a late failure preserves all edits and redo");

    require(script.preview(controller, valid).canApply, "valid review before script changes");
    require(!script.preview(controller, juce::String(valid) + " {}").canApply && !script.apply(controller).ok,
            "trailing input invalidates the previous review");
    require(!script.preview(controller, R"({"version":2,"commands":[]})").canApply,
            "unsupported script versions are refused");
    require(!script.preview(controller, R"({"version":1,"commands":[{"command":"SetRackChannelPlugin","args":{}}]})").canApply,
            "internal commands are outside the public scripting API");
    require(!script.preview(controller, R"({"version":1,"commands":[{"command":"SetTempo","args":{"bpm":9999999999999999999}}]})").canApply,
            "oversized integer input is refused before JSON decoding");
    require(!script.preview(controller, R"({"version":1,"commands":[{"command":"SetTempo","args":{"bpm":[[[[120]]]]}}]})").canApply,
            "deeply nested input is refused before JSON decoding");
    require(!script.preview(controller, juce::String::repeatedString(" ", alien::script::maxBytes) + valid).canApply,
            "oversized script input is refused");
    const auto repeated = juce::String::repeatedString(R"({"command":"SetTempo","args":{"bpm":127}},)", alien::script::maxCommands);
    require(!script.preview(controller, "{\"version\":1,\"commands\":[" + repeated
            + R"({"command":"SetTempo","args":{"bpm":127}}]})").canApply,
            "batch size is bounded");

    require(script.preview(controller, valid).canApply, "review succeeds before a project change");
    require(controller.redo(), "restore the edit made after the reviewed project state");
    require(!script.apply(controller).ok && controller.document().tracks[0].name == "Script Bass", "stale review is refused");
    require(!script.preview(controller, valid).canApply, "no-op review needs no Apply action");

    auto& rack = controller.document().channelRack;
    require(cmd::CommandEngine(controller).execute(cmd::AddRackChannel{"kick"}).changed, "rack script fixture");
    const auto step = [&] { return rack.pattern(0).steps[static_cast<std::size_t>(rack.channelCount - 1)][3]; };
    const auto rackScript = "{\"version\":1,\"commands\":["
        "{\"command\":\"SetRackStep\",\"args\":{\"pattern\":0,\"channel\":" + juce::String(rack.channelCount - 1)
        + R"(,"step":3,"on":true}}]})";
    require(script.preview(controller, rackScript).canApply && !step().on, "rack edits can be previewed");
    require(script.apply(controller).changed && step().on, "rack script switches on a step");
    require(controller.undo() && !step().on, "undo restores the previous rack step");
}

// EXT-01: JavaScript programs. ScriptHostTests covers the language host; these cover what reaches the project.
static void userProgramChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::script::UserScript script;
    require(alien::script::isJavaScript("  run('A')") && !alien::script::isJavaScript(" \n{\"version\":1}") && !alien::script::isJavaScript("  "),
            "a source that starts with { is JSON");

    const auto nameBefore = controller.document().tracks[0].name;
    const auto review = script.preview(controller, "log('tracks:', project.tracks.length);\n"
        "project.tracks.forEach((t, track) => run('SetTrackPan', { track, pan: -0.5 }));\nrun('RenameTrack', { track: 0, name: 'From JS' });");
    require(review.canApply && review.text.startsWith("Log:\ntracks: " + juce::String(controller.document().trackCount()))
            && review.text.contains("From JS") && controller.document().tracks[0].name == nameBefore && !controller.canUndo(),
            "a program previews its log and commands and changes nothing");
    require(script.apply(controller).changed && controller.document().tracks[0].name == "From JS" && controller.undoLabel() == "Run script"
            && std::all_of(controller.document().tracks.begin(), controller.document().tracks.end(), [](const auto& t) { return t.settings.pan == -0.5f; }),
            "a program applies as one action");
    require(controller.undo() && controller.document().tracks[0].name == nameBefore && !controller.canUndo(), "one undo reverts a program");

    // The same gate as JSON: the allowlist, the arguments and the depth are checked on what the program returns.
    const auto refusedWith = [&](const char* program, const char* part) {
        const auto r = script.preview(controller, program);
        require(!r.canApply && r.text.contains(part) && !script.apply(controller).ok, part);
    };
    refusedWith("run('SetRackChannelPlugin', {});", "Command 1: This command is outside the Script Console API.");
    refusedWith("run('SetTempo', { bpm: 124 }); run('SetTrackPan', { track: 99, pan: 0 });", "Command 2:");
    refusedWith("run('SetTempo', { bpm: [[[[[[1]]]]]] });", "shallow arguments");
    refusedWith("Array.prototype.join = () => '{\"command\":\"DeleteEverything\",\"args\":{}}'; run('SetTempo', { bpm: 124 });", "outside the Script Console API");
    refusedWith("let x = 1;\nx.y.z;", "Line 2: TypeError");
    refusedWith("log('hello');", "Log:\nhello\n\nThe script ran and asked for no changes.");
    refusedWith("run('SetTempo', { bpm: project.tempo });", "leave the project unchanged");
    refusedWith("for (let i = 0; i < 257; ++i) run('SetTempo', { bpm: 100 + i / 10 });", "up to 256 commands");
    require(!script.preview(controller, "//" + juce::String::repeatedString("x", alien::script::maxBytes)).canApply, "a program has the script size limit");
    require(script.preview(controller, "for (let i = 0; i < 256; ++i) run('SetTempo', { bpm: 100 + i / 10 });").canApply, "a program can run more commands than a JSON script");

    // What a program sees.
    auto& doc = controller.document();
    require(cmd::CommandEngine(controller).execute(cmd::SetProjectScale{9, 1}).ok && cmd::CommandEngine(controller).execute(cmd::CreateClip{1, 2}).ok
            && cmd::CommandEngine(controller).execute(cmd::SetRackStep{0, 2, 5, true}).ok, "program fixture");
    const auto seen = juce::JSON::parse(alien::script::projectForPrograms(doc));
    require(static_cast<double>(seen["tempo"]) == doc.bpm && static_cast<int>(seen["scale"]["root"]) == 9 && static_cast<int>(seen["scale"]["type"]) == 1
            && seen["tracks"].size() == doc.trackCount() && seen["scenes"].size() == doc.sceneCount(), "a program sees the tempo, scale, tracks and scenes");
    require(seen["tracks"][1]["clips"].size() == 1 && static_cast<int>(seen["tracks"][1]["clips"][0]["scene"]) == 2 && seen["tracks"][0]["clips"].size() == 0,
            "...which clips there are");
    require(seen["rack"]["channels"][2]["name"].toString() == juce::String(doc.channelRack.info[2].name) && seen["rack"]["patterns"][0]["steps"][2].size() == 1
            && static_cast<int>(seen["rack"]["patterns"][0]["steps"][2][0]) == 5, "...and the rack's steps");

    // Both examples run on a new project and do what they say.
    const auto patterns = doc.channelRack.patternCount;
    require(script.preview(controller, alien::script::exampleDrumPatternProgram()).canApply && script.apply(controller).changed
            && doc.channelRack.patternCount == patterns + 1, "the drum example makes a pattern");
    const auto& made = doc.channelRack.pattern(patterns);
    require(made.steps[0][0].on && made.steps[0][12].on && !made.steps[0][1].on && made.steps[2][2].on && made.steps[1][4].on && !made.steps[1][0].on,
            "...with a kick, hats and claps");
    require(script.preview(controller, alien::script::exampleTrackSetupProgram()).canApply && script.apply(controller).changed
            && doc.tracks[0].name.startsWith("01 ") && doc.tracks[1].name.startsWith("02 ") && doc.tracks[0].settings.pan < -0.39f, "the track example numbers and spreads the tracks");
    std::cout << "PASS: user script programs" << std::endl;
}

static void userExtensionChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::script::UserScript script;
    constexpr auto extension = R"({
        "version": 1,
        "commands": [
            {"command":"InstallMidiDevice","args":{"track":0,"devices":[
                {"kind":"pitch","on":true,"params":[12]},
                {"kind":"velocity","on":false,"params":[40,110,0]}]}},
            {"command":"MapController","args":{"source":"cc","channel":0,"controller":16,"target":"pan","track":0}},
            {"command":"MapController","args":{"source":"note","channel":0,"controller":36,"target":"scene","slot":0}}
        ]
    })";

    const auto oldDevice = alien::midifx::Device::make(alien::midifx::Kind::pitch);
    alien::midifx::ChainSettings oldChain;
    require(oldChain.add(oldDevice) && controller.setTrackMidiFx(0, oldChain), "fixture MIDI chain");
    controller.markAsNewBaseline();
    const auto review = script.preview(controller, extension);
    require(review.canApply && review.text.contains("Pitch > Velocity (bypassed)") && review.text.contains("launch scene 1")
            && controller.document().controllerMappings.empty(), "preview shows device order and hooks without installing them");
    require(script.apply(controller).changed && controller.document().controllerMappings.size() == 2, "install both parts in a script transaction");
    const auto& chain = controller.document().tracks[0].settings.midiFx;
    require(chain.count == 2 && chain.devices[0].param[0] == 12
            && chain.indexOfId(oldChain.devices[0].id) < 0, "install uses fresh device identities");
    auto processor = std::make_unique<alien::midifx::Chain>();
    std::vector<std::pair<int, bool>> notes;
    const auto emit = [&](int pitch, float, bool on) { notes.emplace_back(pitch, on); };
    processor->adopt(chain, emit);
    processor->note(60, 0.6f, true, emit);
    processor->note(60, 0.0f, false, emit);
    require(notes == std::vector<std::pair<int, bool>>{{72, true}, {72, false}} && processor->sounding() == 0,
            "the installed chain transforms playback and pairs note-offs");
    require(controller.undo() && controller.document().tracks[0].settings.midiFx == oldChain
            && controller.document().controllerMappings.empty(), "undo restores original MIDI graph and mappings");
    require(controller.redo(), "restore extension");

    alien::ControllerDispatcher hooks;
    alien::MidiControllerEventQueue events;
    int launches = 0;
    hooks.launchScene = [&](int scene) { if (scene == 0) ++launches; };
    events.push({16, 127});
    events.push({static_cast<std::int16_t>(alien::controller_map::noteCodeBase + 36), 127});
    events.push({static_cast<std::int16_t>(alien::controller_map::noteCodeBase + 36), 127});
    require(hooks.drain(events, controller) == 2 && launches == 1
            && controller.document().tracks[0].settings.pan == 1, "installed MIDI CC and note hooks dispatch with correct press semantics");
    require(!script.preview(controller, R"({"version":1,"commands":[
        {"command":"InstallMidiDevice","args":{"track":0,"devices":[{"kind":"pitch","on":true,"params":[99]}]}}]})").canApply,
        "out-of-range device arguments never install");
    require(!script.preview(controller, R"({"version":1,"commands":[
        {"command":"InstallMidiDevice","args":{"track":0,"devices":[{"kind":"pitch","on":true,"params":[0],"id":5}]}}]})").canApply,
        "extensions cannot supply device identities");

    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienExtensionTest", ".alienscript", false);
    juce::String loaded;
    require(file.replaceWithText(extension, false, false, "\n")
            && alien::script::readScriptFile(file, loaded).wasOk() && loaded == extension, "load a UTF-8 extension file");
    require(file.replaceWithText(juce::String::repeatedString(" ", alien::script::maxBytes + 1))
            && alien::script::readScriptFile(file, loaded).failed(), "file loading enforces its read budget");
    require(file.deleteFile(), "remove extension fixture");
}

static void userScriptSessionAllowlistChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::script::UserScript script;
    const auto tracksBefore = controller.document().trackCount();
    const auto scenesBefore = controller.document().sceneCount();
    const auto api = alien::script::describeSupportedCommands();
    require(api.contains("Script Console API") && api.contains("CreateTrack") && api.contains("SetTrackSolo")
            && api.contains("InstallMidiDevice") && !api.contains("SetClipNotes"),
            "Commands panel lists the public allowlist and keeps note payloads private");

    constexpr auto session = R"({
        "version": 1,
        "commands": [
            {"command":"CreateTrack","args":{}},
            {"command":"CreateScene","args":{}},
            {"command":"RenameScene","args":{"scene":0,"name":"Intro"}},
            {"command":"ColorTrack","args":{"track":0,"colour":2}},
            {"command":"SetTrackSolo","args":{"track":0,"soloed":true}},
            {"command":"CreateClip","args":{"track":0,"scene":0}},
            {"command":"SetLaunchQuantization","args":{"steps":4}},
            {"command":"SetMasterVolume","args":{"gain":0.9}}
        ]
    })";
    const auto review = script.preview(controller, session);
    require(review.canApply && review.text.contains("Add \"") && review.text.contains("Add scene")
            && review.text.contains("Rename scene") && review.text.contains("Create an empty MIDI clip"),
            "session setup scripts preview track and scene edits");
    require(script.apply(controller).changed
            && controller.document().trackCount() == tracksBefore + 1
            && controller.document().sceneCount() == scenesBefore + 1
            && controller.document().scenes[0].name == "Intro"
            && controller.document().tracks[0].settings.solo
            && controller.document().linkOf(0, 0) != 0
            && controller.undoLabel() == "Run script",
            "session allowlist applies create/rename/solo/clip edits as one Run script");
    require(controller.undo() && controller.document().trackCount() == tracksBefore
            && controller.document().sceneCount() == scenesBefore
            && !controller.document().tracks[0].settings.solo,
            "one undo restores the pre-script session");

    require(!script.preview(controller, R"({"version":1,"commands":[{"command":"PasteClip","args":{"track":0,"scene":0}}]})").canApply,
            "clipboard paste stays outside the Script Console API");
    require(!script.preview(controller, R"({"version":1,"commands":[{"command":"ImportClipAudio","args":{}}]})").canApply,
            "decoded-audio commands stay outside the Script Console API");

    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienScriptSave", ".alienscript", false);
    juce::String loaded;
    require(alien::script::writeScriptFile(file, session).wasOk()
            && alien::script::readScriptFile(file, loaded).wasOk() && loaded == session,
            "Save script round-trips UTF-8 script text");
    require(alien::script::writeScriptFile(file, {}).failed(), "empty scripts are refused on save");
    require(file.deleteFile(), "remove save fixture");
    std::cout << "PASS: user script session allowlist" << std::endl;
}

static void advancedTrackMappingChecks() {
    namespace cm = alien::controller_map;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    cmd::CommandEngine commands(controller);
    alien::ControllerDispatcher dispatcher;
    alien::MidiControllerEventQueue queue;
    const auto send = [&](int cc, int value, std::uint64_t token = 1) {
        require(queue.push({static_cast<std::int16_t>(cc), static_cast<std::int16_t>(value), 0, token}), "queue a hardware control");
        return dispatcher.drain(queue, controller);
    };
    const auto settings = [&] { return controller.document().tracks[0].settings; };
    const auto setMap = [&](cm::Kind kind, int slot, int cc, cm::ControlOptions options) {
        const cmd::MapController mapping{kind, 0, slot, 0, cc, 0, {}, cm::Source::cc, options};
        require(commands.execute(mapping).ok, "map a continuous track target with advanced options");
        dispatcher.sync(controller.document(), engine->controllerMappings);
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(mapping), juce::JSON::parse(juce::JSON::toString(cmd::arguments(mapping))), error);
        require(parsed && std::get<cmd::MapController>(*parsed).options == options, "advanced track options round-trip in a script");
    };
    setMap(cm::Kind::trackVolume, -1, 7, {cm::ControlMode::absolute14, 0.2, 0.8, true});
    require(engine->controllerMappings.isMapped(0, 7) && engine->controllerMappings.isMapped(0, 39),
        "both fader bytes are published to the audio thread");
    require(send(7, 64) == 0 && send(39, 0) == 1, "14-bit track volume waits for both bytes");
    const float beforeLowByte = settings().gain;
    require(send(39, 1) == 1 && settings().gain < beforeLowByte && beforeLowByte - settings().gain < 0.001f,
        "track volume uses the low byte and the inverted range");
    require(send(39, 127, 2) == 0 && send(7, 127, 2) == 1 && std::abs(settings().gain - 0.4f) < 1.0e-6f,
        "a reconnected device starts a new pair and reaches the configured endpoint");

    setMap(cm::Kind::trackPan, -1, 8, {cm::ControlMode::relativeTwosComplement, 0.25, 0.75});
    require(queue.push({8, 12}) && queue.push({8, 12}) && dispatcher.drain(queue, controller) == 2
        && settings().pan > 0.18f && settings().pan < 0.20f, "both relative pan deltas apply in input order");
    setMap(cm::Kind::send, 0, 9, {cm::ControlMode::absolute7, 0.2, 0.8});
    require(send(9, 0) == 1 && std::abs(settings().send[0] - 0.2f) < 1.0e-6f, "send CC respects the lower configured endpoint");
    setMap(cm::Kind::macro, 0, 10, {cm::ControlMode::absolute7, 0.25, 0.75, true});
    require(send(10, 0) == 1 && controller.document().tracks[0].plugins.macros[0].value == 0.75f,
        "macro CC respects the inverted configured endpoint");

    setMap(cm::Kind::trackVolume, -1, 7, {cm::ControlMode::absolute7, 0.0, 1.0, false, true});
    require(commands.execute(cmd::SetTrackVolume{0, 1.0}).ok, "set software fader to unity");
    require(send(7, 10) == 0 && send(7, 95) == 0 && settings().gain == 1.0f, "pickup suppresses initial hardware jumps");
    require(queue.push({7, 101, 0, 1}) && queue.push({7, 120, 0, 1}) && dispatcher.drain(queue, controller) == 2
        && std::abs(settings().gain - 1.44f) < 1.0e-6f, "a crossing in one queue drain latches and follows without dropping a move");
    require(commands.execute(cmd::SetTrackVolume{0, 0.25}).ok && send(7, 110) == 0,
        "a software change re-arms pickup");
    require(send(7, 49) == 1 && std::abs(settings().gain - 0.2401f) < 1.0e-6f, "pickup re-acquires across the edited value");
    require(send(7, 100, 3) == 0 && std::abs(settings().gain - 0.2401f) < 1.0e-6f,
        "a new MIDI connection cannot inherit a pickup latch");
    require(!commands.execute(cmd::MapController{cm::Kind::trackPan, 0, -1, 0, 11, 0, {}, cm::Source::cc,
        {cm::ControlMode::relativeBinaryOffset, 0, 1, false, true}}).ok, "pickup is rejected for relative encoders");

    // PARITY-15: a knob on a setting of the track's built-in synth.
    cmd::MapController synth{cm::Kind::synth, 0, -1, 0, 12, 0, "cutoff"};
    require(!settings().usesCustomPatch && commands.execute(synth).ok, "map the synth's cutoff");
    dispatcher.sync(controller.document(), engine->controllerMappings);
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(synth), juce::JSON::parse(juce::JSON::toString(cmd::arguments(synth))), error);
    require(parsed && std::get<cmd::MapController>(*parsed).target == cm::Kind::synth
        && std::get<cmd::MapController>(*parsed).parameterId == "cutoff", "a synth target round-trips in a script");
    require(send(12, 127) == 1 && settings().usesCustomPatch && settings().customPatch.cutoff == 20000.0f,
        "the knob starts a user patch and reaches the top of the cutoff");
    require(send(12, 0) == 1 && settings().customPatch.cutoff == 20.0f, "and the bottom");
    require(!commands.execute(cmd::MapController{cm::Kind::synth, 0, -1, 0, 13, 0, "nothing"}).ok,
        "an unknown synth setting is refused");
}

// A button on a hosted plug-in is pressed and let go within one drain: both moves must reach it.
static void pluginButtonTapChecks() {
    namespace cm = alien::controller_map;
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    cmd::CommandEngine commands(controller);
    alien::ControllerDispatcher dispatcher;
    alien::MidiControllerEventQueue queue;
    std::vector<float> received;
    dispatcher.setPluginParameter = [&](const alien::automation::ParameterTarget&, float value) { received.push_back(value); return true; };
    require(commands.execute(cmd::MapController{cm::Kind::pluginParameter, -1, -1, 0, 20, 5, "record1"}).ok, "map a plug-in control");
    dispatcher.sync(controller.document(), engine->controllerMappings);
    const auto push = [&](int value) { require(queue.push({20, static_cast<std::int16_t>(value), 0, 1}), "queue"); };
    push(127); push(0); push(127); push(0);
    dispatcher.drain(queue, controller);
    require(received == std::vector<float>({1.0f, 0.0f, 1.0f, 0.0f}), "every press and release of a tap arrives");
    received.clear();
    push(10); push(20); push(30);
    dispatcher.drain(queue, controller);
    require(received.size() == 1, "a fader move within one side of centre still sends only its last value");
}

static void automationFollowScriptChecks() {
    const std::array<cmd::Command, 6> moves{cmd::MoveSongClips{{9}, 240, 0, true},
        cmd::CopySongClips{{9}, 240, 0, true}, cmd::DuplicateSongClips{{9}, true},
        cmd::TrimSongClipStart{9, 240, true}, cmd::TrimSongClipEnd{9, 480, true}, cmd::DeleteSongClips{{9}, true}};
    for (const auto& move : moves) {
        juce::String error;
        const auto arguments = juce::JSON::parse(juce::JSON::toString(cmd::arguments(move)));
        const auto parsed = cmd::parse(cmd::name(move), arguments, error);
        require(parsed && cmd::songClipEdit(*parsed)->followAutomation, "clip automation opt-in round-trips in scripts");
        arguments.getDynamicObject()->removeProperty("followAutomation");
        const auto legacy = cmd::parse(cmd::name(move), arguments, error);
        require(legacy && !cmd::songClipEdit(*legacy)->followAutomation, "legacy scripts retain independent automation");
        arguments.getDynamicObject()->setProperty("followAutomation", "true");
        require(!cmd::parse(cmd::name(move), arguments, error), "script automation-follow flags must be boolean");
    }
}

// REQ-08: tracks of another project come in as new tracks, in one Undo step.
// REQ-10: key switches go out ahead of the notes that ask for them, and the list is saved and undoable.
struct SwitchRecorder {
    std::vector<std::pair<int, bool>> events;   // (note, on); a key switch is recorded as 1000 + its key
    void operator()(int note, float, bool on) { events.emplace_back(note, on); }
    void keySwitch(const alien::PianoRollNote& note, bool on) { events.emplace_back(1000 + note.performance.keySwitch, on); }
};
static void articulationChecks() {
    using namespace alien;
    PianoRollPattern pattern;
    const auto first = pattern.add(60, 0, 1), second = pattern.add(62, 2, 1), third = pattern.add(64, 4, 1);
    auto performance = [&](std::uint32_t id, int key) { for (auto& note : pattern.notes) if (note.id == id) note.performance.keySwitch = static_cast<std::int8_t>(key); };
    performance(first, 24); performance(second, 24); performance(third, 25);
    PianoRollScheduler scheduler;
    SwitchRecorder sent;
    require(scheduler.queuePattern(pattern, 0), "fixture: the clip launches");
    scheduler.beginBlock(true, 800, 120, sent);
    for (int s = 0; s < pattern.loopSteps * 100 + 100; ++s) scheduler.nextSample(sent);
    std::vector<int> ons;
    for (const auto& e : sent.events) if (e.second) ons.push_back(e.first);
    require(ons == std::vector<int>({1024, 60, 62, 1025, 64, 1024, 60}), "a switch goes out only when the articulation changes, round the loop");

    std::vector<midi_export::ExportNote> exported;
    midi_export::detail::collectPianoRollNotes(pattern, 0, static_cast<std::int64_t>(pattern.loopSteps) * PianoRollPattern::ticksPerStep, 0, 1, exported);
    std::vector<int> keys;
    for (const auto& note : exported) if (note.pitch < 30) keys.push_back(note.pitch);
    require(exported.size() == 5 && keys == std::vector<int>({24, 25}), "the exported clip carries each switch once");

    std::vector<Articulation> parsed;
    require(articulations::parse("Staccato=24, Legato = 25", parsed) && parsed.size() == 2 && parsed[1].name == "Legato" && parsed[1].key == 25
            && !articulations::parse("Bad=200", parsed) && !articulations::parse("NoKey", parsed) && parsed.size() == 2, "the list reads name=key");

    ToneEngine engine;
    ProjectController controller(engine);
    cmd::CommandEngine commands(controller);
    require(commands.execute(cmd::SetTrackArticulations{1, parsed}).ok && controller.document().tracks[1].articulations == parsed, "the list is set");
    SessionProjectData loaded;
    juce::String error;
    require(parseSessionProject(serializeSessionProject(toProjectData(controller.document())), loaded, error)
            && fromProjectData(loaded).tracks[1].articulations == parsed, "and saved");
    require(commands.undo() && controller.document().tracks[1].articulations.empty(), "undo takes it back");
}

// REQ-13: notes on a track and on a Song marker are one Undo step each, saved, and bounded.
static void noteChecks() {
    using namespace alien;
    ToneEngine engine;
    ProjectController controller(engine);
    cmd::CommandEngine commands(controller);
    const juce::String text = juce::String::fromUTF8("Retake the chorus\nSoft \xc3\xa9 vocal");
    require(commands.execute(cmd::SetTrackNotes{1, text}).ok && controller.document().tracks[1].notes == text, "track notes are set");
    require(commands.execute(cmd::AddSongMarker{0, "Verse", 1, 77}).ok && commands.execute(cmd::SetSongMarkerNote{77, "Bring the drums in"}).ok
            && controller.document().timeline.findMarker(77)->note == "Bring the drums in", "a marker takes a note");
    SessionProjectData loaded;
    juce::String error;
    const auto saved = serializeSessionProject(toProjectData(controller.document()));
    require(parseSessionProject(saved, loaded, error), "the project with notes loads");
    const auto back = fromProjectData(loaded);
    require(back.tracks[1].notes == text && back.tracks[0].notes.isEmpty() && back.timeline.markers.size() == 1
            && back.timeline.markers[0].note == "Bring the drums in", "with both notes");
    require(commands.undo() && controller.document().timeline.findMarker(77)->note.empty() && controller.document().tracks[1].notes == text, "undo takes the marker note back");
    require(!commands.execute(cmd::SetTrackNotes{1, juce::String::repeatedString("x", 2001)}).ok && controller.document().tracks[1].notes == text,
            "an over-long note is refused");
    require(!commands.execute(cmd::SetSongMarkerNote{77, juce::String::repeatedString("x", 2001)}).ok, "on a marker too");
    require(!commands.execute(cmd::SetSongMarkerNote{5, "nothing"}).ok, "and a note on a marker that is not there");
    require(commands.execute(cmd::SetTrackNotes{1, {}}).ok && controller.document().tracks[1].notes.isEmpty(), "notes can be cleared");
    const auto parsed = juce::JSON::parse(serializeSessionProject(toProjectData(controller.document())));
    const auto* settings = parsed.getProperty("trackSettings", {}).getArray();
    require(settings != nullptr && !(*settings)[1].getDynamicObject()->hasProperty("notes"), "and an empty note is not written");
}

// REQ-11: a tuned pad keeps its length, a stretched one changes length and not pitch.
static void padStretchChecks() {
    using namespace alien;
    auto source = std::make_shared<SessionAudioClip>();
    source->sampleRate = 48000; source->channels = 1; source->frames = 48000;
    for (int i = 0; i < 48000; ++i) source->left.push_back(0.5f * std::sin(i * 2.0f * 3.14159265f * 220.0f / 48000.0f));
    source->buildWaveform();
    const auto crossings = [](const SessionAudioClip& clip) {
        int n = 0;
        for (std::size_t i = 1; i < clip.frames; ++i) if ((clip.left[i - 1] < 0) != (clip.left[i] < 0)) ++n;
        return n;
    };
    DrumPadSettings tuned;
    tuned.tune = 12.0f; tuned.keepLength = true;
    const auto up = drum_stretch::render(*source, tuned);
    require(up && up->frames == source->frames && drum_stretch::playback(tuned).tune == 0.0f
            && std::abs(crossings(*up) - 2 * crossings(*source)) < crossings(*source) / 5, "tuned an octave: twice the pitch, the same length");
    DrumPadSettings longer;
    longer.stretch = 2.0f;
    const auto copy = drum_stretch::render(*source, longer);
    // Played an octave down, the copy lasts twice as long and its pitch is back where it was.
    require(copy && copy->frames == source->frames && std::abs(drum_stretch::playback(longer).tune + 12.0f) < 0.001f
            && std::abs(crossings(*copy) - 2 * crossings(*source)) < crossings(*source) / 5, "stretched: twice the length at the same pitch");
    DrumPadSettings tooFar;
    tooFar.stretch = 2.0f; tooFar.keepLength = true; tooFar.tune = 24.0f;
    require(tuned.valid() && longer.valid() && !tooFar.valid(), "a pitch beyond the range is refused");

    ToneEngine engine;
    ProjectController controller(engine);
    cmd::CommandEngine commands(controller);
    require(commands.execute(cmd::soundCommand(0, 0, longer)).ok && controller.document().tracks[0].drumPads[0].stretch == 2.0f, "the pad is set");
    SessionProjectData loaded;
    juce::String error;
    require(parseSessionProject(serializeSessionProject(toProjectData(controller.document())), loaded, error)
            && fromProjectData(loaded).tracks[0].drumPads[0] == controller.document().tracks[0].drumPads[0], "and saved");
}

static void importTrackChecks() {
    using namespace alien;
    auto source = std::make_shared<ProjectDocument>(ProjectDocument::createDefault());
    source->tracks[1].name = "Borrowed";
    source->tracks[1].settings.send[0] = 0.5f;
    source->tracks[1].settings.output = 0;
    source->buses[0].used = true;
    source->buses[0].name = "Drum bus";
    PianoRollPattern notes;
    notes.add(64, 0.0, 2.0);
    SessionClip cell;
    cell.pattern = std::make_shared<const PianoRollPattern>(notes);
    source->setClip(1, 0, cell, true);
    timeline::Region region;
    region.row = 1; region.source = -1; region.start = 7680; region.length = 3840;
    region.clip = source->addPlacementClip(std::make_shared<const PianoRollPattern>(notes), "Riff").value;
    require(source->timeline.place(region), "fixture: place a Song clip");

    auto engine = std::make_unique<ToneEngine>();
    auto owner = std::make_unique<ProjectController>(*engine);
    auto& c = *owner;
    const auto before = c.document();
    auto request = std::make_shared<project_import::Request>();
    request->source = source;
    require(!command::CommandEngine(c).execute(command::ImportProjectTracks{request}).ok, "importing no tracks is refused");
    request = std::make_shared<project_import::Request>(*request);
    request->tracks = {1};
    const auto done = command::CommandEngine(c).execute(command::ImportProjectTracks{request});
    require(done.ok && done.changed, "the track imports");
    const auto& doc = c.document();
    const int row = before.trackCount();
    require(doc.trackCount() == row + 1 && doc.tracks.back().name == "Borrowed", "it is added as a new track");
    require(doc.clip(row, 0).notes().notes.size() == 1, "with its Session clip");
    require(doc.timeline.regions.size() == 1 && doc.timeline.regions[0].row == row && doc.timeline.regions[0].start == 7680
            && doc.timeline.regions[0].ownsClip() && doc.placementContent(doc.timeline.regions[0]).notes().notes.size() == 1,
            "and its Song clip at the same place");
    const int bus = doc.tracks.back().settings.output;
    require(bus >= 0 && doc.buses[static_cast<std::size_t>(bus)].name == "Drum bus", "its group bus comes too");
    require(doc.tracks.back().settings.send[0] == 0.0f, "sends are cleared");
    require(c.undo() && sameContent(c.document(), before), "one Undo removes all of it");
}

// PARITY-43: the two scoring commands as a script writes and reads them.
static void scoringCommandScriptChecks() {
    alien::scoring::Settings settings{alien::timecode::Rate::fps2997Drop, 108000, true, "clips/scene.mp4", -1.5};
    juce::String error;
    const auto read = cmd::parse("SetScoringSettings", cmd::arguments(cmd::SetScoringSettings{settings}), error);
    require(read && std::get<cmd::SetScoringSettings>(*read).settings == settings, "the scoring settings round-trip through a script");
    const auto lock = cmd::parse("SetSongMarkerLock", cmd::arguments(cmd::SetSongMarkerLock{7, false}), error);
    require(lock && std::get<cmd::SetSongMarkerLock>(*lock).marker == 7 && !std::get<cmd::SetSongMarkerLock>(*lock).locked,
        "the marker lock round-trips through a script");
}

int main() {
    stemSeparationTests();
    juce::ScopedJuceInitialiser_GUI juce;
    importTrackChecks();
    articulationChecks();
    noteChecks();
    padStretchChecks();
    userScriptChecks();
    userProgramChecks();
    userExtensionChecks();
    userScriptSessionAllowlistChecks();
    pluginButtonTapChecks();
    advancedTrackMappingChecks();
    projectTuningCommandChecks();
    exportSettingsCommandChecks();
    syncSourceCommandChecks();
    masteringSettingsCommandChecks();
    trackFolderCommandChecks();
    trackVersionCommandChecks();
    clipEnvelopeCommandChecks();
    masterVolumeCommandChecks();
    tempoCommandChecks();
    rackChannelCommandChecks();
    rackPatternCommandChecks();
    rackRowLengthCommandChecks();
    rackRowRateCommandChecks();
    rackPatternDeletionChecks();
    rackSoundCommandChecks();
    rackContentCommandChecks();
    rackNotesTransactionChecks();
    songMarkerCommandChecks();
    songLengthCommandChecks();
    songTakeCommandChecks();
    recordedTakeCommandChecks();
    songSectionChordCommandChecks();
    songClipCommandChecks();
    automationFollowScriptChecks();
    songWarpCommandChecks();
    songPlaceCommandChecks();
    songPasteCommandChecks();
    clipNotesCommandChecks();
    rackSliceCommandChecks();
    rackKeySliceCommandChecks();
    rackMultisampleCommandChecks();
    rackKeyZoneCommandChecks();
    rackGranularCommandChecks();
    rackSampleShapeCommandChecks();
    rackSplitByChannelChecks();
    rackSplitPlaceChecks();
    rackDrumCommandChecks();
    rackStringCommandChecks();
    rackSoundFontCommandChecks();
    rackResynthesisCommandChecks();
    sceneFollowChecks();
    performanceRecordingChecks();
    rackLayerCommandChecks();
    projectSettingCommandChecks();
    sessionPlaylistChecks();
    stepCommandChecks();
    trackSoundCommandChecks();
    trackSoundSettingsChecks();
    liveSoundSettingsChecks();
    songAudioImportCommandChecks();
    trackRecordingCommandChecks();
    songPlacementCommandChecks();
    harmonicMidiCommandChecks();
    freezeCommandChecks();
    projectSettingsCommandChecks();
    drumPadCommandChecks();
    drumPadSoundChecks();
    drumPadLayerChecks(); drumPadGateChecks(); drumPadBankChecks(); drumPadRoutingChecks();
    songSectionMoveCommandChecks();
    songSectionCopyCommandChecks();
    songSectionSwapCommandChecks();
    automationCommandChecks();
    controlSurfaceChecks();
    automationWriterChecks();
    automationClipsChecks();
    automationLinksChecks();
    clipGrooveChecks();
    grooveFileChecks();
    tempoRampChecks();
    automationToolsChecks();
    removeClipAudioChecks();
    sendCommandChecks();
    returnCommandChecks();
    returnStripCommandChecks();
    busStripCommandChecks();
    busStructureCommandChecks();
    trackOutputCommandChecks();
    sidechainCommandChecks();
    deviceCommandChecks();
    pluginPresetCommandChecks();
    rackMacroCommandChecks();
    macroLfoChecks();
    macroFollowerChecks();
    macroEnvelopeChecks();
    macroShaperFormulaChecks();
    channelMacroChecks();
    rackMacroAutomationChecks();
    rackPresetChecks();
    instrumentRackPresetChecks();
    macroVariationChecks();
    clipAudioLoopChecks();
    clipFollowChecks();
    clipLaunchChecks();
    sceneTriggerChecks();
    audioToMidiChecks();
    pitchCorrectClipChecks();
    denoiseChecks();
    plugStudioChecks();
    plugStudioViewChecks();
    sampleCleanChecks();
    pitchNoteEditChecks();
    noteTimingEditChecks();
    clipTempoChecks();
    clipTempoOnImportChecks();
    audioLoopRecordingChecks();
    audioLoopOverdubChecks();
    internalInputChecks();
    convolutionResponseCommandChecks();
    masteringChainChecks();
    relinkAudioCommandChecks();
    importClipAudioNameChecks();
    importClipAudioCommandChecks();
    importClipAudioStorageChecks();
    importEntryPointChecks();
    rackCommandChecks();
    allClipDuplicateChecks();
    moveClipCommandChecks();
    clipboardClipCommandChecks();
    deleteClipCommandChecks();
    sceneCommandChecks();
    sceneReductionBoundaryChecks();
    trackStructureBoundaryChecks();
    midiClipCommandChecks();
    continuousCommandTests();
    nameTests();
    midiOutputTargetCommandTests();
    midiFxCommandTests();
    midiFxLaneTests();
    mixLaneTests();
    channelMuteBypassLaneTests();
    singleCommandTests();
    batchTests();
    crossFamilyBatchTests();
    crossFamilyPluginTransactionChecks();
    instrumentLayerCommandChecks();
    parallelChainCommandChecks();
    scoringCommandScriptChecks();
    previewTests();
    invalidArgumentTests();
    parseTests();
    parameterCommandTests();
    parameterParseTests();
    muteSoloTests();
    muteSoloParseTests();
    std::cout << "CommandEngineTests passed\n";
    return 0;
}
