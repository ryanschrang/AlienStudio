#include "StemFileExport.h"
#include "PlaceSongClipFixture.h"
#include "CommandEngine.h"

namespace rack_cmd = alien::command;
#include "StockEffects.h"
#include "AudioFileWrite.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>

// Project model and controller: dynamic tracks/scenes, engine sync and the
// version 4 project format. No audio device or window is needed.

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static alien::PianoRollPattern patternWith(int pitch) {
    alien::PianoRollPattern p;
    p.add(pitch, 0.0, 1.0);
    return p;
}

static void structureTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    require(d.trackCount() == 4 && d.sceneCount() == 4, "new project starts with 4 tracks and 4 scenes");
    c.pushDocumentToEngine();
    require(engine.activeTracks.load() == 4, "engine knows how many tracks are in use");

    for (int i = 4; i < alien::maxSessionTracks; ++i) require(c.addTrack(), "tracks can be added up to the limit");
    require(d.trackCount() == alien::maxSessionTracks && !c.addTrack(), "track count is capped");
    require(engine.activeTracks.load() == alien::maxSessionTracks, "engine follows added tracks");
    require(d.tracks[4].name == "Track 5" && d.tracks[alien::maxSessionTracks - 1].name == "Track " + juce::String(alien::maxSessionTracks),
            "new tracks get the next free name");
    for (const auto& scene : d.cells) require(static_cast<int>(scene.size()) == d.trackCount(), "every scene has a clip per track");

    // Delete a middle track: later tracks shift left and keep their content.
    alien::test::setNotes(c, 5, 0, patternWith(65));
    c.selectClip(5, 2);
    require(c.deleteTrack(2), "delete a middle track");
    require(d.trackCount() == alien::maxSessionTracks - 1 && d.tracks[4].name == "Track 6" && d.clip(4, 0).notes().notes.size() == 1
            && d.clip(4, 0).notes().notes[0].pitch == 65, "content moves with its track");
    require(d.selectedTrack == 4 && d.selectedScene == 2, "selection follows the moved track");
    while (d.trackCount() > 1) require(c.deleteTrack(0), "delete tracks");
    require(!c.deleteTrack(0) && d.trackCount() == 1, "the last track cannot be deleted");

    require(c.moveTrack(0, 1) == false, "cannot move beyond the ends");
    c.addTrack();
    c.renameTrack(0, "  Drums  ");
    require(c.moveTrack(0, 1) && d.tracks[1].name == "Drums", "tracks reorder");
    require(!c.renameTrack(1, "   "), "blank names are rejected");

    // Scenes.
    alien::test::setNotes(c, 0, 1, patternWith(72));
    require(c.duplicateScene(1) && d.sceneCount() == 5 && d.scenes[2].name == "Scene 2 copy"
            && d.clip(0, 2).notes().notes[0].pitch == 72, "duplicate scene copies its clips after it");
    // Shared immutable patterns: editing the copy must not change the original.
    alien::test::setNotes(c, 0, 2, patternWith(40));
    require(d.clip(0, 1).notes().notes[0].pitch == 72, "duplicated clips are independent");
    require(c.moveScene(2, -1) && d.scenes[1].name == "Scene 2 copy", "scenes reorder");
    require(c.deleteScene(1) && d.sceneCount() == 4, "delete scene");
    while (c.addScene()) {}
    require(d.sceneCount() == alien::maxSessionScenes, "scene count is capped");
    while (d.sceneCount() > 1) c.deleteScene(d.sceneCount() - 1);
    require(!c.deleteScene(0), "the last scene cannot be deleted");
    std::cout << "PASS: track and scene add/delete/move/rename/duplicate\n";
}

static void fileFormatTests() {
    auto doc = alien::ProjectDocument::createDefault(9, 11);
    doc.tracks[8].name = "Vox";
    doc.tracks[8].colour = 5;
    doc.tracks[8].settings = {7, 0.5f, 0.25f, false, true};
    doc.scenes[10].name = "Outro";
    { auto clip = doc.clip(8, 10); clip.pattern = std::make_shared<const alien::PianoRollPattern>(patternWith(50)); doc.setClip(8, 10, clip); }
    doc.selectedTrack = 8;
    doc.selectedScene = 10;
    const auto json = alien::serializeSessionProject(alien::toProjectData(doc));
    require(json.isNotEmpty(), "9 x 11 project serializes");
    alien::SessionProjectData parsed;
    juce::String error;
    require(alien::parseSessionProject(json, parsed, error), "version 4 project parses");
    const auto back = alien::fromProjectData(parsed);
    require(back.trackCount() == 9 && back.sceneCount() == 11 && back.tracks[8].name == "Vox"
            && back.tracks[8].colour == 5 && back.tracks[8].settings.preset == 7 && back.tracks[8].settings.solo
            && back.scenes[10].name == "Outro" && back.clip(8, 10).notes().notes[0].pitch == 50
            && back.selectedTrack == 8 && back.selectedScene == 10,
            "names, colours, presets, clips and selection round-trip");

    // Clip notes are shared, never copied, on the way to and from the file.
    const auto data = alien::toProjectData(doc);
    require(data.clips[10][8].pattern.shared() == doc.clip(8, 10).pattern && data.clips[0][0].pattern.shared() == doc.clip(0, 0).pattern,
            "save data shares each clip's notes with the document");
    std::size_t kept = 0;
    for (const auto& scene : parsed.clips) for (const auto& clip : scene) kept += clip.pattern.shared() != nullptr ? 1u : 0u;
    require(kept == 1 && parsed.clips[10][8].pattern->notes.size() == 1 && parsed.clips[0][0].pattern->notes.size() == 0
            && parsed.clips[0][0].pattern->loopSteps == alien::PianoRollPattern::defaultLoopSteps,
            "a loaded project keeps notes only for the clip that has some; empty clips read as empty");
    require(back.clip(0, 0).pattern == alien::emptyPattern() && back.clip(3, 7).pattern == alien::emptyPattern(),
            "and the document's empty clips all share the one empty pattern");
    {   // An empty clip with its own loop length is kept: it is not the default.
        auto shortLoop = alien::ProjectDocument::createDefault(1, 1);
        alien::PianoRollPattern p; p.loopSteps = 32;
        { auto clip = shortLoop.clip(0, 0); clip.pattern = std::make_shared<const alien::PianoRollPattern>(p); shortLoop.setClip(0, 0, clip); }
        alien::SessionProjectData again;
        require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(shortLoop)), again, error)
                && again.clips[0][0].pattern.shared() != nullptr && again.clips[0][0].pattern->loopSteps == 32,
                "an empty clip with a 32-step loop keeps its loop length");
    }

    // Inconsistent grids are rejected.
    auto broken = juce::JSON::parse(json);
    broken.getDynamicObject()->getProperty("scenes").getArray()->getReference(3).getArray()->remove(0);
    require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error), "ragged scenes are rejected");

    // A clip can reach the compiled note limit.
    alien::PianoRollPattern big;
    for (std::size_t i = 0; i < alien::PianoRollPattern::maxNotes; ++i)
        require(big.add(static_cast<int>(i % 128), static_cast<double>(i % 64), 0.5) != 0, "fill a clip to the note limit");
    require(big.notes.size() == alien::PianoRollPattern::maxNotes && big.valid() && big.add(60, 0, 1) == 0, "a full clip refuses another note");
    std::cout << "PASS: version 4 project format and the clip note limit\n";
}

static void pump(int ms = 50) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

static void undoTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    int restored = 0;
    c.onDocumentRestored = [&] { ++restored; };
    require(!c.canUndo() && !c.canRedo() && !c.isDirty(), "a new project is clean with no history");

    c.setStepOn(3, true);
    c.commit("Turn on step");
    require(c.canUndo() && c.undoLabel() == "Turn on step" && c.isDirty(), "an edit is undoable and unsaved");
    c.commit("Nothing changed");
    require(c.undoLabel() == "Turn on step", "commits that change nothing are ignored");

    alien::test::setNotes(c, 1, 2, patternWith(64), "Edit notes");
    c.selectClip(3, 3);
    require(c.addTrack(), "add track");
    c.commit("Add track");
    require(d.trackCount() == 5 && engine.activeTracks.load() == 5, "five tracks");

    require(c.undo() && d.trackCount() == 4 && engine.activeTracks.load() == 4, "undo add track restores the engine too");
    require(c.redoLabel() == "Add track" && c.canRedo(), "redo is available");
    require(c.undo() && d.clip(1, 2).notes().notes.size() == 0 && d.selectedTrack == 1 && d.selectedScene == 2,
            "undoing a clip edit restores the notes and shows that clip");
    require(c.undo() && !d.steps.on[3] && engine.steps[3].load() == false && !c.canUndo(),
            "undo the first edit; the engine step follows");
    require(!c.isDirty(), "undoing everything returns to the saved state");
    require(c.redo() && c.redo() && d.clip(1, 2).notes().notes[0].pitch == 64 && c.isDirty(), "redo re-applies edits");
    const auto unchanged = d.clip(1, 2).pattern;
    const auto copy = d.clip(1, 2).notes();
    alien::test::setNotes(c, 1, 2, copy);
    require(d.clip(1, 2).pattern == unchanged, "re-loading identical notes is not treated as an edit");
    alien::command::CommandEngine(c).execute(alien::command::SetTempo{130});
    require(!c.canRedo(), "a new edit clears redo");
    require(restored == 5, "every undo/redo notifies the views");

    // Rapid continuous edits merge into one step.
    for (int bpm = 131; bpm < 140; ++bpm) { alien::command::CommandEngine(c).execute(alien::command::SetTempo{static_cast<double>(bpm)}, "tempo"); }
    require(c.undo() && d.bpm == 130, "coalesced tempo changes undo in one step");

    // Undo of a reorder keeps playing slots consistent.
    c.renameTrack(0, "Kick");
    c.commit("Rename");
    require(c.moveTrack(0, 2), "move track");
    c.commit("Move track");
    require(c.undo() && d.tracks[0].name == "Kick", "undo move track");
    // T1-04 E1: the selection is kept by identity. "Kick" was selected and moved with its track; undoing the
    // move keeps it selected, now back in first place, rather than whichever track takes its old position.
    c.selectClip(0, 0);
    require(c.moveTrack(0, 2) && d.selectedTrack == 2, "fixture: the selection follows the moved track");
    c.commit("Move track");
    require(c.undo() && d.tracks[0].name == "Kick" && d.selectedTrack == 0, "undo of a move keeps the same track selected");
    require(c.redo() && d.tracks[2].name == "Kick" && d.selectedTrack == 2, "and so does redo");

    c.newProject();
    require(!c.canUndo() && !c.isDirty() && d.trackCount() == 4, "new project resets history");
    std::cout << "PASS: project undo/redo, merging, no-op skipping and unsaved state\n";
}

static void saveAndAutosaveTests() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienStudioUndoTest", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");

    ToneEngine engine;
    alien::ProjectController c(engine);
    c.addTrack();
    c.renameTrack(4, "Bass");
    c.commit("Add track");
    require(c.isDirty() && !alien::ProjectController::hasRecoverableSession(), "dirty, nothing autosaved yet");

    c.autosaveIfNeeded();
    for (int i = 0; i < 100 && !alien::ProjectController::hasRecoverableSession(); ++i) pump();
    pump(100);
    require(alien::ProjectController::hasRecoverableSession(), "autosave writes a recovery file");
    alien::SessionProjectData recovered;
    juce::String error;
    require(alien::parseSessionProject(alien::ProjectController::recoveryFile().loadFileAsString(), recovered, error)
            && recovered.trackCount() == 5 && recovered.trackNames[4] == "Bass", "autosave contains the latest edits");

    // A second instance recovers it as unsaved work.
    ToneEngine engine2;
    alien::ProjectController c2(engine2);
    bool replaced = false;
    c2.onDocumentReplaced = [&] { replaced = true; };
    c2.recoverSession();
    for (int i = 0; i < 100 && !replaced; ++i) pump();
    require(replaced && c2.document().trackCount() == 5 && c2.isDirty() && c2.currentFile() == juce::File{},
            "recovered session is restored and still needs saving");

    // Saving writes the project, clears the unsaved state and removes the autosave.
    bool saved = false, finished = false;
    const auto target = root.getChildFile("Song.alienstudio");
    c2.writeProject(target, false, [&](bool ok) { saved = ok; finished = true; });
    for (int i = 0; i < 100 && !finished; ++i) pump();
    require(saved && target.existsAsFile() && !c2.isDirty() && c2.currentFile() == target,
            "save completes and marks the project clean");
    require(!alien::ProjectController::hasRecoverableSession(), "a clean save removes the autosave");

    alien::ProjectController::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: autosave, crash recovery and save completion\n";
}

// CLOUD-01: opt-in local version history. Saves keep versions beside the project only when asked to,
// identical saves add none, the newest 20 are kept, a failure to keep one does not fail the save,
// and a kept version opens unsaved in the project's place.
static void versionHistoryTests() {
    using PC = alien::ProjectController;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioVersions", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    PC::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    ToneEngine engine; PC c(engine);
    juce::String lastStatus;
    c.onProjectStatus = [&](const juce::String& text, const juce::String&) { lastStatus = text; };
    alien::command::CommandEngine commands(c);
    const auto song = root.getChildFile("Song.alienstudio");
    auto save = [&](const juce::File& file, bool portable = false) {
        bool done = false, ok = false;
        c.writeProject(file, portable, [&](bool r) { ok = r; done = true; });
        for (int i = 0; i < 400 && !done; ++i) pump(10);
        require(done, "the save finishes");
        return ok;
    };
    auto bpmOf = [](const juce::File& file) {
        alien::SessionProjectData data; juce::String error;
        require(alien::parseSessionProject(file.loadFileAsString(), data, error), "a kept version is a project");
        return data.bpm;
    };

    require(!PC::keepsVersionHistory() && save(song) && !PC::versionDirectory(song).exists(), "off by default: a save keeps no version");
    require(PC::setKeepVersionHistory(true) && PC::keepsVersionHistory(), "the setting is stored");
    require(PC::versionDirectory(song) == root.getChildFile("Song versions"), "versions sit in a folder beside the project");
    require(commands.execute(alien::command::SetTempo{120}).ok && save(song) && PC::projectVersions(song).size() == 1, "a save keeps a version");
    require(save(song) && PC::projectVersions(song).size() == 1, "saving again without a change keeps no second copy");
    require(commands.execute(alien::command::SetTempo{133}).ok && save(song), "an edited save");
    auto versions = PC::projectVersions(song);
    require(versions.size() == 2 && bpmOf(versions[0]) == 133 && bpmOf(versions[1]) == 120, "kept versions are listed newest first");
    const auto label = PC::versionLabel(versions[0]);
    require((label.length() == 19 || label.substring(19).startsWith(" (")) && label[4] == '-' && label[13] == ':' && label[16] == ':', "a version reads as its date and time");
    require(lastStatus == "Saved Song.alienstudio", "keeping a version does not change what a save says");

    // Open the older version: it replaces the project, unsaved, and saving writes it over the project.
    bool replaced = false;
    c.onDocumentReplaced = [&] { replaced = true; };
    c.openVersion(versions[1]);
    for (int i = 0; i < 400 && (!replaced || c.isBusy()); ++i) pump(10);
    require(replaced && c.document().bpm == 120 && c.currentFile() == song && c.isDirty(), "a kept version opens in the project's place, unsaved");
    require(lastStatus.startsWith("Opened the version of Song.alienstudio from " + PC::versionLabel(versions[1])) && lastStatus.contains("save to keep it"),
            "the person is told which version is open");
    require(save(song) && bpmOf(song) == 120 && PC::projectVersions(song).size() == 3 && bpmOf(PC::projectVersions(song)[0]) == 120,
            "saving it brings the version back, and that save is kept too");
    c.onDocumentReplaced = {};

    // Only the newest 20 are kept (several in one second are told apart and kept in order).
    for (int i = 0; i < 25; ++i) {
        auto data = alien::toProjectData(c.document());
        data.bpm = 60 + i;
        juce::String error;
        require(PC::keepProjectVersion(song, data, error), "a version is kept");
    }
    versions = PC::projectVersions(song);
    require(versions.size() == static_cast<std::size_t>(PC::maxProjectVersions) && bpmOf(versions[0]) == 84 && bpmOf(versions[19]) == 65,
            "the oldest versions are removed");
    require(PC::versionLabel(versions[0]).endsWith(")") || PC::versionLabel(versions[0]).length() == 19, "versions saved in the same second are numbered");

    // A version that cannot be kept does not fail the save; a portable copy keeps none.
    const auto other = root.getChildFile("Other.alienstudio");
    require(PC::versionDirectory(other).replaceWithText("in the way"), "a file where the versions folder would go");
    require(save(other) && other.existsAsFile() && lastStatus.contains("could not keep a version"), "the save stands and the person is told");
    const auto portable = root.getChildFile("Portable.alienstudio");
    require(save(portable, true) && !PC::versionDirectory(portable).exists(), "a portable copy keeps no version");
    require(PC::setKeepVersionHistory(false) && !PC::keepsVersionHistory(), "and it can be turned off");
    require(commands.execute(alien::command::SetTempo{140}).ok && save(song) && PC::projectVersions(song).size() == static_cast<std::size_t>(PC::maxProjectVersions)
            && bpmOf(PC::projectVersions(song)[0]) == 84, "once off, saves keep no versions and the kept ones stay");

    // The clock was put back (summer time, another time zone): the save just made is still the newest, not the first to go.
    for (const auto& version : PC::projectVersions(song))
        require(version.moveFileTo(version.getSiblingFile("Song 2099" + version.getFileName().substring(9))), "versions from a later time");
    auto afterwards = alien::toProjectData(c.document()); afterwards.bpm = 99; juce::String clockError;
    require(PC::keepProjectVersion(song, afterwards, clockError) && PC::projectVersions(song).size() == static_cast<std::size_t>(PC::maxProjectVersions)
            && bpmOf(PC::projectVersions(song)[0]) == 99, "a version kept after the clock went back is the newest");
    c.discardRecovery();
    PC::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: opt-in local version history" << std::endl;
}

// REQ-31: a saved project records the versions of the plugins running in it, and opening it says which changed.
static void pluginVersionTests() {
    using PC = alien::ProjectController;
    namespace pv = alien::plugin_versions;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioPluginVersions", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    PC::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    const auto plugin = [](const char* name) {
        juce::PluginDescription d; d.name = name; d.pluginFormatName = "VST3"; d.fileOrIdentifier = juce::String("C:\\Plugins\\") + name + ".vst3"; d.version = "1.0";
        return alien::PluginState{d.createXml()->toString(), {}, false};
    };
    ToneEngine engine; PC c(engine);
    juce::String text, tip;
    int told = 0;
    c.onProjectStatus = [&](const juce::String& t, const juce::String& d) { text = t; tip = d; };
    c.onPluginVersionChanges = [&] { ++told; };
    // What this computer has. A plugin that is not running still has a version when it was scanned.
    std::map<juce::String, pv::Installed> here{{"Echo", {"1.5", true}}, {"Verb", {"1.5", false}}, {"Amp", {{}, false}}};
    c.installedPluginVersion = [&](std::uint64_t, const juce::String& xml) { return here[juce::parseXML(xml)->getStringAttribute("name")]; };

    alien::PluginRackState rack; rack.effects = {plugin("Echo"), plugin("Verb"), plugin("Amp"), plugin("Echo")};
    alien::PluginRackState master; master.effects = {plugin("Echo")};
    std::vector<alien::PluginRackState> tracks(static_cast<std::size_t>(c.document().trackCount()));
    tracks[0] = rack;
    c.setPluginRacks(tracks, master, c.returnRacks(), c.busRacks());
    const auto song = root.getChildFile("Song.alienstudio");
    const auto save = [&](const juce::File& file, bool portable = false) {
        bool done = false, ok = false;
        c.writeProject(file, portable, [&](bool r) { ok = r; done = true; });
        for (int i = 0; i < 400 && !done; ++i) pump(10);
        require(done && ok, "the save finishes");
    };
    const auto open = [&](const juce::File& file) {
        c.openProject(file, false);
        for (int i = 0; i < 400 && c.isBusy(); ++i) pump(10);
        require(!c.isBusy(), "the project opens");
    };
    const auto saved = [](const juce::File& file) {
        alien::SessionProjectData data; juce::String error;
        require(alien::parseSessionProject(file.loadFileAsString(), data, error), "the file is a project");
        juce::StringArray versions;
        for (const auto& e : data.plugins[0].effects) versions.add(pv::recordedVersion(e.descriptionXml));
        versions.add(pv::recordedVersion(data.masterPlugins.effects[0].descriptionXml));
        return versions.joinIntoString(" ");
    };
    save(song);
    require(saved(song) == "1.5 1.0 1.0 1.5 1.5", "a save records what is running; a plugin that is not keeps the version its settings came from");
    require(pv::recordedVersion(c.document().tracks[0].plugins.effects[0].descriptionXml) == "1.0", "the open project is not touched, so no plugin reloads");
    save(root.getChildFile("Portable.alienstudio"), true);
    require(saved(root.getChildFile("Portable.alienstudio")) == "1.5 1.0 1.0 1.5 1.5", "a portable copy records them too");

    // Echo matches what was saved; Verb was saved with 1.0 and 1.5 is installed; Amp is unknown here.
    open(song);
    require(c.pluginVersionChanges() == std::vector<pv::Change>{{"Verb", "1.0", "1.5", pv::Direction::newer}} && told > 0, "only a known, different version is listed");
    require(text == "Opened Song.alienstudio - 1 plugin has a different version than this project was saved with" && tip == pv::describe(c.pluginVersionChanges()),
            "opening says so, with the list in the tip");
    here["Echo"] = {"1.4", true};
    open(song);
    require(c.pluginVersionChanges().size() == 2 && c.pluginVersionChanges()[0] == pv::Change{"Echo", "1.5", "1.4", pv::Direction::older}, "a plugin used three times is listed once");
    save(song);
    require(c.pluginVersionChanges().empty() && saved(song) == "1.4 1.0 1.0 1.4 1.4", "saving records the new versions and clears the list");
    here["Verb"] = {"1.0", false};
    open(song);
    require(c.pluginVersionChanges().empty() && text == "Opened Song.alienstudio" && tip == song.getFullPathName(), "with nothing changed, opening says nothing more");

    // A shared snapshot is where two computers meet, so it records and says so too.
    const auto shared = root.getChildFile("Shared");
    require(shared.createDirectory().wasOk(), "a shared folder");
    c.publishSharedSnapshot(shared);
    for (int i = 0; i < 400 && c.isBusy(); ++i) pump(10);
    const auto snapshots = shared.findChildFiles(juce::File::findFiles, true, "*.alienstudio");
    require(snapshots.size() == 1 && saved(snapshots[0]) == "1.4 1.0 1.0 1.4 1.4", "a shared snapshot records the versions");
    here["Echo"] = {"1.6", true};
    c.openSharedSnapshot(snapshots[0]);
    for (int i = 0; i < 400 && c.isBusy(); ++i) pump(10);
    require(text == "Opened a shared snapshot as an untitled project - 1 plugin has a different version than this project was saved with" && tip.contains("Echo: saved with 1.4"),
            "and opening it names what differs here");
    here["Echo"] = {"1.4", true};

    // A Channel Rack channel's plugin, and each other place a rack can hold one.
    auto data = alien::toProjectData(c.document());
    require(data.channelRack.setPlugin(0, plugin("Echo").descriptionXml.toStdString(), 9) && data.channelRack.setPluginState(9, "state"), "a rack channel plugin");
    alien::InstrumentLayer layer; layer.instrument = plugin("Echo"); layer.effects = {plugin("Echo")};
    data.plugins[1].instrument = plugin("Echo"); data.plugins[1].layers = {layer}; data.plugins[1].midiEffect = {plugin("Echo")};
    data.plugins[1].padInserts = {alien::PadPluginSlot{2, 0, plugin("Echo")}};
    data.returnPlugins[0].effects = {plugin("Echo")}; data.busPlugins[0].effects = {plugin("Echo")};
    pv::record(data, c.installedPluginVersion);
    const auto& r = data.plugins[1];
    for (const auto* s : std::initializer_list<const alien::PluginState*>{&r.instrument, &r.layers[0].instrument, &r.layers[0].effects[0], &r.midiEffect[0], &r.padInserts[0].plugin, &data.returnPlugins[0].effects[0], &data.busPlugins[0].effects[0]})
        require(pv::recordedVersion(s->descriptionXml) == "1.4", "every place a plugin can sit records its version");
    const auto& channel = data.channelRack.info[0];
    require(pv::recordedVersion(juce::String(channel.pluginDescription())) == "1.4" && channel.pluginState() == "state" && channel.pluginInstance() == 9, "and so does a Channel Rack channel, keeping its sound");

    c.newProject();
    require(c.pluginVersionChanges().empty(), "a new project has no list");
    c.discardRecovery();
    PC::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: plugin versions recorded and compared" << std::endl;
}

// CLOUD-01: a copy of each save in a folder the person chose, each sound once, in a file that opens by itself.
static void backupTests() {
    using PC = alien::ProjectController;
    namespace pb = alien::project_backup;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioBackup", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    PC::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    std::atomic<bool> cancel{false}; juce::String error;
    const auto makeClip = [](float level) {
        auto clip = std::make_shared<alien::SessionAudioClip>();
        clip->sampleRate = 8000; clip->channels = 1; clip->frames = 80; clip->left.assign(80, level); clip->buildWaveform();
        return clip;
    };
    const auto work = root.getChildFile("Work"), away = root.getChildFile("Backups"), song = work.getChildFile("Song.alienstudio");
    const auto loop = work.getChildFile("samples/loop.wav"), kick = work.getChildFile("samples/kick.wav");
    require(loop.getParentDirectory().createDirectory().wasOk() && away.createDirectory().wasOk(), "folders");
    require(alien::writeClipWav(loop, *makeClip(0.2f), cancel, error) && alien::writeClipWav(kick, *makeClip(0.3f), cancel, error), "write samples");

    juce::String text, tip;
    ToneEngine engine; auto owner = std::make_unique<PC>(engine); PC& c = *owner;
    c.onProjectStatus = [&](const juce::String& t, const juce::String& d) { text = t; tip = d; };
    alien::command::routeDrumPadEdits(c);
    alien::command::CommandEngine commands(c);
    const auto settle = [](PC& p) { for (int i = 0; i < 800 && (p.isBusy() || p.isBackingUp()); ++i) pump(10); require(!p.isBusy() && !p.isBackingUp(), "work finishes"); };
    const auto save = [&](const juce::File& file) { bool ok = false; c.writeProject(file, false, [&](bool r) { ok = r; }); settle(c); return ok; };
    const auto tempo = [&](double bpm) { require(commands.execute(alien::command::SetTempo{bpm}).ok, "tempo"); };
    const auto names = [](const juce::File& folder) { juce::StringArray a; for (const auto& f : folder.findChildFiles(juce::File::findFiles, false)) a.add(f.getFileName()); a.sort(false); return a; };
    require(alien::command::installDecodedAudio(c, loop, 1, 2, makeClip(0.2f)).ok, "install clip");
    c.loadDrum(kick, 2, 3); settle(c);

    // Off until a folder is chosen; then every save is copied.
    const auto folder = away.getChildFile("Song"), media = folder.getChildFile("media");
    require(PC::backupFolder() == juce::File{} && save(song) && names(away).isEmpty() && !folder.exists(), "off by default");
    require(!PC::setBackupFolder(root.getChildFile("Nowhere")) && PC::backupFolder() == juce::File{}, "a folder that is not there cannot be chosen");
    require(PC::setBackupFolder(away) && PC::backupFolder() == away, "the folder is stored");
    tempo(133);
    require(save(song) && text == "Saved and backed up Song.alienstudio" && tip.startsWith(folder.getFullPathName()), "a save is backed up, and says so");
    auto backups = pb::backupsIn(folder, "Song");
    require(backups.size() == 1 && media.getNumberOfChildFiles(juce::File::findFiles) == 2, "one project file and its two sounds");
    tempo(140);
    require(save(song) && pb::backupsIn(folder, "Song").size() == 2 && media.getNumberOfChildFiles(juce::File::findFiles) == 2, "another save copies no sound again");
    require(save(song) && pb::backupsIn(folder, "Song").size() == 2, "a save without a change adds none");

    // The same content under another name is kept once; a sound that changed in place is kept again.
    const auto twin = work.getChildFile("samples/twin.wav");
    require(kick.copyFileTo(twin), "a copy of a sound"); c.loadDrum(twin, 2, 4); settle(c);
    require(save(song) && media.getNumberOfChildFiles(juce::File::findFiles) == 2, "the same content is stored once");
    require(alien::writeClipWav(kick, *makeClip(0.6f), cancel, error) && kick.setLastModificationTime(juce::Time::getCurrentTime() + juce::RelativeTime::minutes(1)), "a sound changes on disk");
    tempo(141);
    require(save(song) && media.getNumberOfChildFiles(juce::File::findFiles) == 3, "its new content is stored beside the old");

    // Another project of the same name, from another place, has its own folder.
    const auto second = work.getChildFile("Other/Song.alienstudio");
    require(second.getParentDirectory().createDirectory().wasOk() && save(second) && pb::backupsIn(away.getChildFile("Song (2)"), "Song").size() == 1
            && pb::backupsIn(folder, "Song").size() == 4, "a project of the same name does not join or replace the first");
    const auto mine = away.getChildFile("Mine");
    require(mine.createDirectory().wasOk() && mine.getChildFile("notes.txt").replaceWithText("private"), "a folder of the person's own");
    require(pb::folderFor(away, work.getChildFile("Mine.alienstudio")) == away.getChildFile("Mine (2)"), "is never used for backups");
    require(save(song), "back to the first");

    // Asked for: a clean project is copied as it is, an edited one is saved first.
    tempo(144); c.backUpSaved(); settle(c);
    require(c.isDirty() && text == "Backed up Song.alienstudio" && pb::backupsIn(folder, "Song").size() == 4, "backing up the saved file does not save the edit");
    c.backUpNow(); settle(c);
    require(!c.isDirty() && text == "Saved and backed up Song.alienstudio" && pb::backupsIn(folder, "Song").size() == 5, "backing up now saves it first");

    // Its own copy is left alone when the project itself lives in the backup folder.
    const auto within = away.getChildFile("Within.alienstudio");
    require(save(within) && !away.getChildFile("Within").exists() && text == "Saved Within.alienstudio", "a project inside the backup folder is not copied into it");
    require(save(song), "back to the first again");

    // A sound that is gone: the rest is backed up, and the person is told.
    const auto latest = [&] { return pb::backupsIn(folder, "Song").front(); };
    require(loop.moveFileTo(work.getChildFile("hidden.wav")), "a sound goes missing");
    tempo(142);
    require(save(song) && text.startsWith("Saved and backed up Song.alienstudio, but 1 sound could not be read") && tip.contains("loop.wav"), "a missing sound is named");
    require(work.getChildFile("hidden.wav").moveFileTo(loop), "and comes back");
    tempo(143); require(save(song) && text == "Saved and backed up Song.alienstudio", "complete again");

    // The folder is not there: the save stands, and the next start makes up for it.
    const auto unplugged = root.getChildFile("Unplugged");
    require(away.moveFileTo(unplugged), "the drive is pulled out");
    tempo(150);
    require(save(song) && song.existsAsFile() && !c.isDirty() && text.startsWith("Saved Song.alienstudio, but it could not be backed up") && !away.exists(), "the save stands and nothing is made up in its place");
    require(unplugged.moveFileTo(away), "and put back");
    const auto count = pb::backupsIn(folder, "Song").size();
    {
        ToneEngine later; PC next(later);
        next.resumeBackups(); settle(next);
        require(pb::backupsIn(folder, "Song").size() == count + 1, "the next start backs it up");
        next.resumeBackups(); settle(next);
        require(pb::backupsIn(folder, "Song").size() == count + 1, "once");
    }

    // Only the newest are kept, with the sounds they name. A backup that cannot be read stops sounds being deleted.
    const auto bpmOf = [](const juce::File& file) { alien::SessionProjectData d; juce::String e; require(alien::parseSessionProject(file.loadFileAsString(), d, e), "a backup is a project"); return d.bpm; };
    const auto stray = media.getChildFile("mine.wav"); stray.replaceWithText("not ours");
    const auto again = [&](double bpm, int keep) {
        alien::SessionProjectData d; juce::String e; alien::SessionProjectData w;
        require(alien::parseSessionProject(song.loadFileAsString(), d, e), "read back"); d.bpm = bpm;
        require(alien::writeSessionProjectFile(song, d, false, w, e), "changed on disk");
        const auto r = pb::run(away, song, {}, keep);
        require(r.error.isEmpty() && bpmOf(r.file) == bpm, "a backup of what is on disk");
    };
    const auto orphan = media.getChildFile("0000000000000010-0123456789abcdef_old.wav"); orphan.replaceWithText("no backup names this");
    backups = pb::backupsIn(folder, "Song");
    require(backups.size() > 3 && backups[1].replaceWithText("damaged"), "a backup that stays is damaged");
    again(151, static_cast<int>(backups.size()));
    require(!backups.back().exists() && orphan.existsAsFile(), "the oldest goes, but while a kept backup cannot be read no sound does");
    backups[1].deleteFile();
    for (int i = 0; i < 4; ++i) again(160 + i, 3);
    backups = pb::backupsIn(folder, "Song");
    require(backups.size() == 3 && bpmOf(backups[0]) == 163 && bpmOf(backups[2]) == 161, "the newest are kept, in order");
    require(media.getNumberOfChildFiles(juce::File::findFiles) == 4 && !orphan.exists() && stray.existsAsFile(), "a sound no kept backup names goes; a file that is not ours stays");

    // The clock was put back (summer time, another time zone): the save just made is still the newest, not the first to go.
    for (const auto& file : backups) require(file.moveFileTo(file.getSiblingFile("Song 2099" + file.getFileName().substring(9))), "backups from a later time");
    again(164, 3);
    backups = pb::backupsIn(folder, "Song");
    require(backups.size() == 3 && bpmOf(backups[0]) == 164 && bpmOf(backups[1]) == 163, "a backup made after the clock went back is the newest");

    // Stopping leaves nothing half done.
    tempo(170); require(save(song), "a save");
    const auto files = names(folder), sounds = names(media);
    require(alien::writeClipWav(loop, *makeClip(0.9f), cancel, error) && loop.setLastModificationTime(juce::Time::getCurrentTime() + juce::RelativeTime::minutes(2)), "another change");
    const auto stopped = pb::run(away, song, [] { return true; });
    require(stopped.cancelled && names(folder) == files && names(media) == sounds, "a backup that is stopped leaves the last one as it was");

    // It opens by itself, on a computer that has none of the original files.
    tempo(171); require(save(song), "the last save");
    const auto usb = root.getChildFile("Another computer");
    require(folder.copyDirectoryTo(usb), "carried away");
    PC::setBackupFolder({});
    require(PC::backupFolder() == juce::File{} && save(song), "and it can be turned off");
    require(text == "Saved Song.alienstudio", "a save then says only that");
    owner.reset();
    require(work.deleteRecursively() && away.deleteRecursively(), "the originals are gone");
    {
        ToneEngine other; PC opened(other);
        opened.openProject(pb::backupsIn(usb, "Song").front()); settle(opened);
        require(opened.document().bpm == 171 && opened.missingMedia().empty() && opened.document().clip(1, 2).hasAudio() && opened.document().tracks[2].drumAssets[3] != nullptr,
                "a backup opens with its sounds");
        opened.discardRecovery();
    }
    PC::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: backup folder" << std::endl;
}

static void sharedSnapshotTests() {
    using PC = alien::ProjectController;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienSharedSnapshotTest", "", false);
    require(root.createDirectory().wasOk(), "test snapshot folder");
    PC::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    auto engine = std::make_unique<ToneEngine>();
    PC controller(*engine);
    const auto wait = [&] {
        for (int i = 0; i < 400 && controller.isBusy(); ++i) pump(10);
        require(!controller.isBusy(), "snapshot operation finishes");
    };
    const auto local = root.getChildFile("Local.alienstudio");
    const auto shared = root.getChildFile("Shared");
    require(shared.createDirectory().wasOk(), "create shared destination");
    controller.writeProject(local, false);
    wait();
    require(controller.currentFile() == local && !controller.isDirty(), "project saved before sharing");
    alien::command::CommandEngine commands(controller);
    require(commands.execute(alien::command::SetTempo{132}).changed, "edit an unsaved snapshot");
    const auto undoBefore = controller.undoLabel();
    controller.publishSharedSnapshot(shared);
    wait();
    require(controller.currentFile() == local && controller.isDirty() && controller.undoLabel() == undoBefore,
            "publication preserves local path, dirty state and history");
    const auto folders = shared.findChildFiles(juce::File::findDirectories, false);
    require(folders.size() == 1, "one snapshot published");
    const auto file = folders[0].getChildFile("Session.alienstudio");
    const auto content = file.loadFileAsString();
    require(commands.execute(alien::command::SetTempo{147}).changed, "make a newer local edit");
    controller.openSharedSnapshot(file);
    wait();
    require(controller.document().bpm == 132 && controller.currentFile() == juce::File{} && controller.isDirty()
            && file.loadFileAsString() == content, "opening a snapshot restores edits as an unsaved copy");
    controller.discardRecovery();
    PC::recoveryDirectoryOverride() = juce::File();
    require(root.deleteRecursively(), "remove snapshot test folder");
}

static void recentProjectsAndTemplatesTests() {
    using PC = alien::ProjectController;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioRecentTemplates", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    PC::recoveryDirectoryOverride() = root.getChildFile("Recovery");

    ToneEngine engine;
    PC c(engine);
    juce::String lastStatus;
    c.onProjectStatus = [&](const juce::String& text, const juce::String&) { lastStatus = text; };
    alien::command::CommandEngine commands(c);

    auto waitIdle = [&] {
        for (int i = 0; i < 400 && c.isBusy(); ++i) pump(10);
        require(!c.isBusy(), "controller finishes");
    };
    auto save = [&](const juce::File& file, bool portable = false) {
        bool done = false, ok = false;
        c.writeProject(file, portable, [&](bool r) { ok = r; done = true; });
        for (int i = 0; i < 400 && !done; ++i) pump(10);
        require(done, "the save finishes");
        return ok;
    };
    auto open = [&](const juce::File& file) {
        c.openProject(file);
        waitIdle();
    };

    // 1. Recent projects lifecycle, ordering, dedup, cap, disambiguation, corruption, exclusions.
    require(PC::recentProjects().empty(), "recent projects list starts empty");
    const auto projA = root.getChildFile("ProjectsA/Alpha.alienstudio");
    const auto projB = root.getChildFile("ProjectsB/Beta.alienstudio");
    require(projA.getParentDirectory().createDirectory().wasOk() && projB.getParentDirectory().createDirectory().wasOk(), "project folders");
    require(commands.execute(alien::command::SetTempo{110}).ok && save(projA), "save project A");
    require(commands.execute(alien::command::SetTempo{125}).ok && save(projB), "save project B");
    auto recent = PC::recentProjects();
    require(recent.size() == 2 && recent[0] == projB && recent[1] == projA, "recent projects ordered most-recent-first");

    open(projA);
    require(c.document().bpm == 110 && c.currentFile() == projA, "reopen project A");
    recent = PC::recentProjects();
    require(recent.size() == 2 && recent[0] == projA && recent[1] == projB, "reopening moves project to front without duplicates");

    // Capped at maxRecentProjects (10)
    for (int i = 1; i <= 12; ++i) {
        const auto f = root.getChildFile("Cap/Track_" + juce::String(i) + ".alienstudio");
        f.getParentDirectory().createDirectory();
        require(save(f), "save cap project");
    }
    recent = PC::recentProjects();
    require(recent.size() == static_cast<std::size_t>(PC::maxRecentProjects)
            && recent.front().getFileNameWithoutExtension() == "Track_12"
            && recent.back().getFileNameWithoutExtension() == "Track_3",
            "recent projects capped at 10 newest entries");

    // Disambiguation when stems match across folders
    require(PC::clearRecentProjects() && PC::recentProjects().empty(), "clearRecentProjects removes list");
    const auto song1 = root.getChildFile("FolderOne/Song.alienstudio");
    const auto song2 = root.getChildFile("FolderTwo/Song.alienstudio");
    const auto song3 = root.getChildFile("Other/FolderTwo/Song.alienstudio");
    const auto unique = root.getChildFile("Other/UniqueName.alienstudio");
    song1.getParentDirectory().createDirectory();
    song2.getParentDirectory().createDirectory();
    song3.getParentDirectory().createDirectory();
    PC::recordRecentProject(song1);
    PC::recordRecentProject(song2);
    PC::recordRecentProject(unique);
    recent = PC::recentProjects();
    require(recent.size() == 3, "three recent entries recorded");
    require(PC::recentProjectLabel(song1, recent) == "Song (FolderOne)"
            && PC::recentProjectLabel(song2, recent) == "Song (FolderTwo)"
            && PC::recentProjectLabel(unique, recent) == "UniqueName",
            "disambiguates matching stems by parent folder name");
    PC::recordRecentProject(song3);
    recent = PC::recentProjects();
    require(PC::recentProjectLabel(song2, recent) == "Song (" + song2.getParentDirectory().getFullPathName() + ")"
            && PC::recentProjectLabel(song3, recent) == "Song (" + song3.getParentDirectory().getFullPathName() + ")",
            "disambiguates colliding parent folder names by full parent path");

    require(PC::removeRecentProject(song2), "remove single recent entry");
    recent = PC::recentProjects();
    require(recent.size() == 3 && std::none_of(recent.begin(), recent.end(), [&](const auto& f) { return f == song2; }),
            "removed entry is gone");

    // Corrupt RecentProjects.json parses cleanly as empty
    require(PC::recentProjectsFile().replaceWithText("{not valid json"), "write corrupt recent json");
    require(PC::recentProjects().empty(), "corrupt recent json returns empty safely");
    PC::clearRecentProjects();

    // Version history and autosave recovery do not enter recent projects
    require(PC::setKeepVersionHistory(true), "enable version history");
    require(commands.execute(alien::command::SetTempo{132}).ok && save(projA), "save A v1");
    require(commands.execute(alien::command::SetTempo{144}).ok && save(projA), "save A v2");
    PC::clearRecentProjects();
    const auto versions = PC::projectVersions(projA);
    require(versions.size() == 2, "two versions exist");
    c.openVersion(versions[1]);
    waitIdle();
    require(PC::recentProjects().empty(), "opening a kept version does not pollute recent projects");

    // Autosave recovery does not enter recent projects
    require(commands.execute(alien::command::SetTempo{148}).ok, "dirty edit");
    c.autosaveIfNeeded();
    for (int i = 0; i < 200 && (!PC::hasRecoverableSession() || c.isAutosaving()); ++i) pump(10);
    require(PC::hasRecoverableSession(), "autosave file written");
    c.recoverSession();
    waitIdle();
    require(PC::recentProjects().empty(), "recovering autosave does not pollute recent projects");
    c.discardRecovery();
    PC::setKeepVersionHistory(false);

    // 2. Template name sanitization
    require(PC::sanitizeTemplateName("  Club <134>: \"Mix\"/\\|?*  ") == "Club 134 Mix", "sanitizes forbidden filename chars");
    require(PC::sanitizeTemplateName("..") == "" && PC::sanitizeTemplateName("CON") == ""
            && PC::sanitizeTemplateName("nul") == "" && PC::sanitizeTemplateName("CON.v2") == "",
            "rejects empty, dots, and Windows reserved names");
    require(PC::sanitizeTemplateName("Concert") == "Concert", "preserves valid names starting with reserved prefixes");
    require(PC::templateFileForName("CON") == juce::File{}, "templateFileForName returns empty on invalid names");

    // 3. Custom templates & Default template
    require(save(projB), "save projB as current baseline");
    const auto recentBeforeTemplate = PC::recentProjects();
    // Customize open project (dirty state, BPM 134, renamed track, bus, return, Master FX)
    require(commands.execute(alien::command::SetTempo{134}).ok, "set template bpm");
    require(commands.execute(alien::command::RenameTrack{0, "Lead"}).ok, "rename track 0");
    require(commands.execute(alien::command::CreateBus{}).ok, "add bus");
    require(commands.execute(alien::command::CreateReturn{}).ok, "add return");
    const auto eqXml = alien::stock::describe(alien::stock::catalog[0]).createXml()->toString();
    require(commands.execute(alien::command::InsertDevice{alien::RackStage::master, 0, 0, alien::PluginState(eqXml, {})}).ok,
            "insert Master EQ");
    require(c.isDirty() && c.currentFile() == projB, "projB is dirty before saving template");

    const auto clubTemplate = PC::templateFileForName("Club 134");
    require(clubTemplate != juce::File{}, "valid template path");
    bool tmplDone = false, tmplOk = false;
    c.saveTemplate(clubTemplate, false, [&](bool ok) { tmplOk = ok; tmplDone = true; });
    for (int i = 0; i < 400 && !tmplDone; ++i) pump(10);
    require(tmplDone && tmplOk && clubTemplate.existsAsFile(), "template saved");
    require(c.currentFile() == projB && c.isDirty(), "saving template leaves currentFile and dirty state untouched");
    require(PC::recentProjects() == recentBeforeTemplate, "saving template does not enter recent projects");
    require(lastStatus == "Saved template Club 134", "status reports saved template");

    // Also save an alphabetically earlier template to verify sorted listing
    const auto ambientTemplate = PC::templateFileForName("Ambient");
    tmplDone = false; tmplOk = false;
    c.saveTemplate(ambientTemplate, false, [&](bool ok) { tmplOk = ok; tmplDone = true; });
    for (int i = 0; i < 400 && !tmplDone; ++i) pump(10);
    require(tmplDone && tmplOk, "second template saved");
    const auto templates = PC::projectTemplates();
    require(templates.size() == 2 && PC::templateLabel(templates[0]) == "Ambient" && PC::templateLabel(templates[1]) == "Club 134",
            "projectTemplates lists sorted templates");

    // Opening a template starts a clean untitled project with the template's configuration
    c.openTemplate(clubTemplate);
    waitIdle();
    require(c.document().bpm == 134 && c.document().tracks[0].name == "Lead"
            && c.document().buses[0].used && c.document().returns[4].used
            && c.document().masterPlugins.effects.size() == 1,
            "template restores bpm, track name, bus, return, and Master FX");
    require(c.currentFile() == juce::File{} && !c.isDirty() && !c.canUndo(),
            "template opens as clean untitled project with reset history");
    require(PC::recentProjects() == recentBeforeTemplate, "opening template does not enter recent projects");
    require(lastStatus == "New session from template Club 134", "status reports template origin");

    // Default template workflow
    require(!PC::hasDefaultTemplate(), "no default template initially");
    tmplDone = false; tmplOk = false;
    c.saveAsDefaultTemplate([&](bool ok) { tmplOk = ok; tmplDone = true; });
    for (int i = 0; i < 400 && !tmplDone; ++i) pump(10);
    require(tmplDone && tmplOk && PC::hasDefaultTemplate(), "default template saved");
    require(PC::recentProjects() == recentBeforeTemplate, "saving default template does not enter recent projects");
    require(lastStatus == "Saved default template", "status reports default template saved");

    c.newProject();
    require(c.document().bpm == 120 && c.document().tracks[0].name == "Track 1"
            && c.document().masterPlugins.effects.empty() && c.currentFile() == juce::File{} && !c.isDirty(),
            "newProject() still opens empty factory defaults");

    c.newProjectFromDefault();
    waitIdle();
    require(c.document().bpm == 134 && c.document().tracks[0].name == "Lead"
            && c.currentFile() == juce::File{} && !c.isDirty(),
            "newProjectFromDefault() loads the default template as clean untitled session");
    require(lastStatus == "New session from template Default", "status reports Default template");

    require(PC::clearDefaultTemplate() && !PC::hasDefaultTemplate(), "default template cleared");
    c.newProjectFromDefault();
    require(c.document().bpm == 120 && c.document().tracks[0].name == "Track 1" && !c.isDirty(),
            "newProjectFromDefault() falls back to empty factory defaults after clearing default template");

    // Corrupt template fails cleanly and clears openingTemplate flag
    const auto brokenTemplate = PC::templateFileForName("Broken");
    require(brokenTemplate.replaceWithText("{corrupt template json"), "write corrupt template");
    c.openTemplate(brokenTemplate);
    waitIdle();
    require(lastStatus.startsWith("Template open failed:"), "corrupt template reports template error");
    require(c.document().bpm == 120, "failed template open preserves existing session");
    open(projA);
    require(c.currentFile() == projA, "subsequent normal open is not treated as a template");

    c.discardRecovery();
    PC::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: recent projects list and custom/default project templates" << std::endl;
}

static void recoveryAndPortableRegressionTests() {
    const auto root=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienRegression","",false);
    root.createDirectory(); alien::ProjectController::recoveryDirectoryOverride()=root.getChildFile("Recovery");
    auto engine=std::make_unique<ToneEngine>(); alien::ProjectController c(*engine);
    alien::command::CommandEngine(c).execute(alien::command::SetTempo{131});c.autosaveIfNeeded();
    // Deliberately discard immediately; the worker may be queued or writing.
    c.newProject();
    for(int i=0;i<20;++i)pump(10);
    require(!alien::ProjectController::hasRecoverableSession(),"New fences an in-flight autosave");
    alien::command::CommandEngine(c).execute(alien::command::SetTempo{132});c.autosaveIfNeeded();c.discardRecovery();
    for(int i=0;i<20;++i)pump(10);
    require(!alien::ProjectController::hasRecoverableSession(),"Quit/discard fences an in-flight autosave");

    auto clip=std::make_shared<alien::SessionAudioClip>();clip->sampleRate=8000;clip->channels=1;clip->frames=80;clip->left.assign(80,0.1f);clip->buildWaveform();
    const auto original=root.getChildFile("Original.wav");std::atomic<bool> cancel{false};juce::String error;
    require(alien::writeClipWav(original,*clip,cancel,error),"create source WAV");
    require(alien::command::installDecodedAudio(c,original,0,0,clip).ok,"install source audio");
    alien::command::CommandEngine(c).execute(alien::command::SetTempo{140});
    bool done=false,ok=false;const auto portable=root.getChildFile("Portable.alienstudio");
    c.writeProject(portable,true,[&](bool result){ok=result;done=true;});
    for(int i=0;i<100 && !done;++i)pump(10);
    require(done && ok,"portable save completes");
    const auto collected=c.document().clip(0,0).audioFilePath;
    require(collected!=original.getFullPathName() && juce::File(collected).existsAsFile(),"portable audio copied");
    original.deleteFile();
    require(c.undo() && c.document().clip(0,0).audioFilePath==collected,"undo retains collected audio path");
    require(c.redo() && c.document().clip(0,0).audioFilePath==collected,"redo retains collected audio path");

    // Both historical v4 dialects and v5 load into the unified v6 format.
    auto legacy=juce::JSON::parse(alien::serializeSessionProject(alien::toProjectData(c.document())));
    auto* object=legacy.getDynamicObject();object->setProperty("version",4);
    object->removeProperty("plugins");object->removeProperty("masterPlugins");object->removeProperty("drumPaths");object->removeProperty("arrangement");object->removeProperty("timeline");
    for(auto& value:*object->getProperty("trackSettings").getArray()) value.getDynamicObject()->removeProperty("instrument");
    alien::SessionProjectData loaded;
    require(alien::parseSessionProject(juce::JSON::toString(legacy),loaded,error),"redesign v4 with no drum fields migrates");
    auto combined=alien::toProjectData(c.document());combined.drumPaths[0][2]=collected;combined.trackSettings[0].instrument=1;
    // Before version 8 the song was whole bars of Session clips, saved as "arrangement".
    auto v5=juce::JSON::parse(alien::serializeSessionProject(combined));
    {
        auto* root5=v5.getDynamicObject();root5->setProperty("version",5);root5->removeProperty("timeline");
        auto* region=new juce::DynamicObject();region->setProperty("track",3);region->setProperty("scene",3);region->setProperty("startBar",0);region->setProperty("lengthBars",4);
        juce::Array<juce::var> regions;regions.add(juce::var(region));
        auto* arrangement=new juce::DynamicObject();arrangement->setProperty("lengthBars",8);arrangement->setProperty("regions",regions);
        root5->setProperty("arrangement",juce::var(arrangement));
    }
    require(alien::parseSessionProject(juce::JSON::toString(v5),loaded,error) && loaded.drumPaths[0][2]==collected && loaded.timeline.regions.size()==1,"drum/arrangement v5 migrates");
    require(loaded.timeline.lengthBars==8 && loaded.timeline.regions[0].row==3 && loaded.timeline.regions[0].source==3
        && loaded.timeline.regions[0].start==0 && loaded.timeline.regions[0].length==4*alien::timeline::ticksPerBar,"the old bars become the same place on the timeline");
    // Damaged old arrangements are refused, not quietly repaired.
    {
        auto* root5=v5.getDynamicObject();auto* arr=root5->getProperty("arrangement").getDynamicObject();
        auto* second=new juce::DynamicObject();second->setProperty("track",3);second->setProperty("scene",1);second->setProperty("startBar",2);second->setProperty("lengthBars",2);
        auto* regionList=arr->getProperty("regions").getArray();regionList->add(juce::var(second));
        alien::SessionProjectData refused;
        require(!alien::parseSessionProject(juce::JSON::toString(v5),refused,error) && error.isNotEmpty(),"overlapping legacy regions are refused");
    }
    c.discardRecovery();alien::ProjectController::recoveryDirectoryOverride()=juce::File{};root.deleteRecursively();
    std::cout<<"PASS: recovery fencing, portable undo/redo and both legacy schemas\n";
}

// The song snapshot sent to the audio thread is large, and every republish used
// to restart arrangement playback. Edits that do not change clips or the
// timeline must not publish at all.
static void arrangementPublishTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    const auto published = [&] { return engine.arrangementMailbox.publishedCount(); };
    const auto base = published();
    require(base >= 1, "the initial song is published");
    c.pushDocumentToEngine();
    require(published() == base, "re-sending an unchanged project does not republish the song");

    c.renameTrack(0, "Bass"); c.commit("Rename track");
    c.renameScene(0, "Verse"); c.commit("Rename scene");
    alien::command::CommandEngine(c).execute(alien::command::SetTempo{133});
    c.trackSettingsEdited(0); c.commit("Change mix");
    require(published() == base, "renames, tempo and mixer edits leave the song snapshot alone");

    alien::test::setNotes(c, 0, 0, patternWith(65), "Edit notes");
    require(published() == base + 1, "changing clip contents publishes once");
    c.commit("No-op");
    require(published() == base + 1, "a commit with no change does not publish");

    require(alien::test::placeSongClip(c,0, 0, 0), "place a clip on the timeline");
    require(published() == base + 2, "changing the timeline publishes once");

    require(c.undo() && published() == base + 3, "undoing the timeline change republishes");
    require(c.undo() && published() == base + 4, "undoing the note edit republishes");
    while (c.undo()) {}
    require(published() == base + 4, "undoing renames, tempo and mix does not republish");
}

static void tempoMapControllerTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    constexpr auto bar = alien::timeline::ticksPerBar;
    const auto published = [&] { return engine.arrangementMailbox.publishedCount(); };
    const auto base = published();
    const auto tempo = [&](const alien::command::Command& edit) { return alien::command::CommandEngine(c).execute(edit).changed; };
    using alien::command::SetTempoChange; using alien::command::MoveTempoChange;
    require(tempo(SetTempoChange{2 * bar, 60.0}) && c.undoLabel() == "Tempo change" && published() == base + 1,
        "a tempo change is one undo step and republishes the song");
    require(!tempo(SetTempoChange{0, 90.0}) && !tempo(SetTempoChange{bar, 1000.0}) && !tempo(SetTempoChange{2 * bar, 60.0}),
        "tick 0, out-of-range tempos and repeats are refused");
    require(tempo(MoveTempoChange{2 * bar, bar}) && c.timeline().tempoAt(bar) == 60.0 && c.undoLabel() == "Move tempo change", "a change moves");
    require(c.undo() && c.timeline().tempoAt(bar) == 120.0 && c.timeline().tempoAt(2 * bar) == 60.0, "and the move undoes");
    require(tempo(alien::command::RemoveTempoChange{2 * bar}) && c.timeline().tempoChanges.empty(), "a change is removed");
    require(c.undo() && c.timeline().tempoChanges.size() == 1, "and the removal undoes");
    require(c.redo() && c.timeline().tempoChanges.empty() && c.undo(), "redo removes it again");
    alien::command::CommandEngine(c).execute(alien::command::SetTempo{100});
    require(c.songTempo().tempoAt(0) == 100.0 && c.songTempo().tempoAt(2 * bar) == 60.0,
        "the project tempo plays until the first change");
    require(tempo(alien::command::ClearTempoChanges{}) && c.timeline().tempoChanges.empty() && !tempo(alien::command::ClearTempoChanges{}), "all changes can be cleared");
    alien::SessionProjectData saved = alien::toProjectData(c.document());
    require(c.undo() && alien::toProjectData(c.document()).timeline.tempoChanges.size() == 1 && saved.timeline.tempoChanges.empty(),
        "the tempo map is part of the saved project");
}

static void masterVolumeTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    require(c.document().masterGain == 1.0f && engine.masterControls.gain.load() == 1.0f, "new projects start at unity master volume");
    engine.masterControls.gain.store(2.0f); // the fader writes the engine directly
    c.masterGainEdited();
    c.commit("Change master volume", -1, -1, "master-volume");
    require(c.document().masterGain == 2.0f && c.canUndo() && c.undoLabel() == "Change master volume", "master volume is an undoable edit");
    require(alien::toProjectData(c.document()).masterGain == 2.0f, "master volume is saved with the project");
    require(c.undo() && c.document().masterGain == 1.0f && engine.masterControls.gain.load() == 1.0f, "undo restores the engine's master volume");
    require(c.redo() && engine.masterControls.gain.load() == 2.0f, "redo re-applies it");
    engine.masterControls.gain.store(99.0f);
    c.masterGainEdited();
    require(c.document().masterGain == alien::maxMasterGain, "an out-of-range value is clamped before it reaches the document");
    c.newProject();
    require(engine.masterControls.gain.load() == 1.0f && c.document().masterGain == 1.0f, "a new project resets the master volume");
}

static void mediaIndexTests() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienStudioMediaIndex", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    auto touch = [&](const char* relative) {
        const auto file = root.getChildFile(relative);
        require(file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText("x"), "create index fixture");
    };
    touch("a/Kick.WAV"); touch("moved/samples/kick.wav"); touch("moved/kick.wav"); touch("moved/deep/er/snare.mp3");
    touch("moved/pads/pad.FLAC"); touch("moved/loops/break.aiff"); touch("moved/hits/rim.AIF"); touch("moved/fx/sweep.ogg");
    touch("moved/notes.txt");
    alien::MediaIndex index(root);
    require(index.filesIndexed() == 8 && !index.wasTruncated(), "all supported audio extensions (wav/mp3/flac/aiff/aif/ogg) are indexed");
    // The original lived in <something>/samples/kick.wav: the copy that keeps that folder name wins.
    auto found = index.candidates("C:\\Music\\Old Project\\samples\\KICK.wav");
    require(found.size() == 3 && found[0] == root.getChildFile("moved/samples/kick.wav"),
        "names match case-insensitively and a matching folder layout is preferred");
    require(index.candidates("/x/y/snare.mp3").size() == 1 && index.candidates("/x/y/hat.wav").empty(), "unknown names have no candidates");
    require(index.candidates("/old/pad.flac").size() == 1 && index.candidates("/old/break.AIFF").size() == 1
        && index.candidates("/old/rim.aif").size() == 1 && index.candidates("/old/sweep.OGG").size() == 1,
        "FLAC, AIFF, AIF and OGG relink candidates match case-insensitively");
    require(alien::MissingMedia::fileNameOf("C:\\a\\b\\c.wav") == "c.wav" && alien::MissingMedia::fileNameOf("rel/d.wav") == "d.wav"
        && alien::MissingMedia::fileNameOf("e.wav") == "e.wav", "file names are read from Windows and POSIX paths");
    // A file that does not decode is skipped in favour of one that does.
    auto good = std::make_shared<alien::SessionAudioClip>();
    good->sampleRate = 8000; good->channels = 1; good->frames = 80; good->left.assign(80, 0.1f); good->buildWaveform();
    std::atomic<bool> cancel{false}; juce::String error;
    require(alien::writeClipWav(root.getChildFile("moved/kick.wav"), *good, cancel, error), "write a real WAV");
    const auto decoded = alien::decodeFirstCandidate(index.candidates("samples/kick.wav"));
    require(decoded.clip != nullptr && decoded.file == root.getChildFile("moved/kick.wav"), "undecodable candidates are skipped");
    {
        juce::AudioBuffer<float> tone(1, 2000);
        for (int i = 0; i < 2000; ++i) tone.setSample(0, i, 0.2f * std::sin(i * 0.1f));
        auto writeRelinkFmt = [&](const juce::File& target, juce::AudioFormat& fmt, int bits, int quality = 0) {
            target.deleteFile();
            std::unique_ptr<juce::OutputStream> stream(target.createOutputStream());
            if (!stream) return false;
            auto opts = juce::AudioFormatWriterOptions().withSampleRate(44100.0).withNumChannels(1)
                .withBitsPerSample(bits).withQualityOptionIndex(quality);
            auto w = fmt.createWriterFor(stream, opts);
            const bool ok = w && w->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples());
            w.reset();
            return ok;
        };
        juce::FlacAudioFormat flacFmt; juce::AiffAudioFormat aiffFmt; juce::OggVorbisAudioFormat oggFmt;
        require(writeRelinkFmt(root.getChildFile("moved/pads/pad.FLAC"), flacFmt, 16), "write relink FLAC");
        require(writeRelinkFmt(root.getChildFile("moved/loops/break.aiff"), aiffFmt, 16), "write relink AIFF");
        require(writeRelinkFmt(root.getChildFile("moved/hits/rim.AIF"), aiffFmt, 16), "write relink AIF");
        require(writeRelinkFmt(root.getChildFile("moved/fx/sweep.ogg"), oggFmt, 32, 6), "write relink OGG");
        for (const auto* targetPath : {"pads/pad.flac", "loops/break.aiff", "hits/rim.aif", "fx/sweep.ogg"}) {
            const auto relinked = alien::decodeFirstCandidate(index.candidates(targetPath));
            require(relinked.clip != nullptr && relinked.error.isEmpty(), "relink decodes multi-format candidate");
        }
    }
    require(alien::decodeFirstCandidate({}).clip == nullptr, "no candidates, no audio");
    root.deleteRecursively();
}

// A moved or deleted audio file used to make the whole project refuse to open.
static void missingAudioTests() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienStudioMissingAudio", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    std::atomic<bool> cancel{false}; juce::String error;
    auto makeClip = [](float level) {
        auto clip = std::make_shared<alien::SessionAudioClip>();
        clip->sampleRate = 8000; clip->channels = 1; clip->frames = 80; clip->left.assign(80, level); clip->buildWaveform();
        return clip;
    };
    const auto loop = root.getChildFile("samples/sub/loop.wav"), kick = root.getChildFile("samples/kick.wav");
    require(loop.getParentDirectory().createDirectory().wasOk(), "sample folders");
    require(alien::writeClipWav(loop, *makeClip(0.2f), cancel, error) && alien::writeClipWav(kick, *makeClip(0.3f), cancel, error), "write samples");
    const auto song = root.getChildFile("Song.alienstudio");
    auto waitIdle = [](alien::ProjectController& c) { for (int i = 0; i < 400 && c.isBusy(); ++i) pump(10); require(!c.isBusy(), "controller finishes"); };

    {
        ToneEngine engine; alien::ProjectController c(engine);
        alien::command::routeDrumPadEdits(c);
        require(alien::command::installDecodedAudio(c,loop, 1, 2, makeClip(0.2f)).ok, "install clip");
        c.loadDrum(kick, 2, 3); waitIdle(c);
        require(c.document().tracks[2].drumAssets[3] != nullptr, "drum pad loaded");
        alien::test::setNotes(c, 0, 0, patternWith(65)); alien::command::CommandEngine(c).execute(alien::command::SetTempo{133});
        bool done = false, ok = false;
        c.writeProject(song, false, [&](bool r) { ok = r; done = true; });
        for (int i = 0; i < 200 && !done; ++i) pump(10);
        require(done && ok, "initial save");
    }
    // The sample folder is moved away after the project was saved.
    const auto moved = root.getChildFile("moved");
    require(root.getChildFile("samples").moveFileTo(moved), "move samples away");
    const auto elsewhere = root.getChildFile("empty");
    require(elsewhere.createDirectory().wasOk(), "empty search folder");

    ToneEngine engine; alien::ProjectController c(engine);
    juce::String lastStatus, lastTip;
    c.onProjectStatus = [&](const juce::String& text, const juce::String& tip) { lastStatus = text; lastTip = tip; };
    c.openProject(song); waitIdle(c);
    require(c.currentFile() == song && c.document().bpm == 133 && c.document().clip(0, 0).notes().notes.size() == 1,
        "the project opens even though audio is missing, with everything else intact");
    const auto missing = c.missingMedia();
    require(missing.size() == 2 && !missing[0].drumPad && missing[0].track == 1 && missing[0].slot == 2
        && missing[0].fileName() == "loop.wav" && missing[1].drumPad && missing[1].track == 2 && missing[1].slot == 3,
        "missing clip and drum pad are listed");
    const auto& offline = c.document().clip(1, 2);
    require(offline.audioOffline() && !offline.hasAudio() && offline.isAudioClip() && !offline.isEmpty() && offline.audioFileName == "loop.wav",
        "the clip is offline but keeps its reference and is not treated as empty or MIDI");
    require(lastStatus.contains("offline") && lastTip.contains("loop.wav") && lastTip.contains("kick.wav"), "the user is told what is offline");
    require(!alien::command::CommandEngine(c).execute(alien::command::RemoveClipAudio{0, 0}).changed, "an ordinary MIDI clip has no audio to remove");

    // Saving keeps the references so nothing is lost; a portable save cannot copy what is missing and says so.
    bool done = false, ok = false;
    const auto resaved = root.getChildFile("Resaved.alienstudio");
    c.writeProject(resaved, false, [&](bool r) { ok = r; done = true; });
    for (int i = 0; i < 200 && !done; ++i) pump(10);
    alien::SessionProjectData reread;
    require(done && ok && alien::parseSessionProject(resaved.loadFileAsString(), reread, error)
        && reread.clips[2][1].audioFilePath.endsWith("loop.wav") && reread.drumPaths[2][3].endsWith("kick.wav"),
        "saving a project with offline audio keeps the file references");
    done = false;
    c.writeProject(root.getChildFile("Portable.alienstudio"), true, [&](bool r) { ok = r; done = true; });
    for (int i = 0; i < 200 && !done; ++i) pump(10);
    require(done && !ok && lastStatus.contains("Missing audio"), "a portable save reports the missing file instead of dropping it");

    // Searching the wrong folder changes nothing.
    alien::command::relinkMissingAudio(c, elsewhere); waitIdle(c);
    require(c.missingMedia().size() == 2 && lastStatus.contains("Relinked 0 of 2"), "nothing is relinked from a folder without the files");
    const auto undoDepthMarker = c.undoLabel();

    // Searching the folder that now holds them restores both in one undoable step.
    alien::command::relinkMissingAudio(c, moved); waitIdle(c);
    require(c.missingMedia().empty() && lastStatus.contains("Relinked 2 of 2"), "both files are found by name");
    require(c.document().clip(1, 2).hasAudio() && !c.document().clip(1, 2).audioOffline()
        && c.document().clip(1, 2).audioFilePath == moved.getChildFile("sub/loop.wav").getFullPathName()
        && c.document().tracks[2].drumAssets[3] != nullptr
        && c.document().tracks[2].drumPaths[3] == moved.getChildFile("kick.wav").getFullPathName(), "clip and drum pad point at the found files");
    require(engine.drumKits[2].samples[3].load() == c.document().tracks[2].drumAssets[3].get(), "the drum sampler is given the relinked sample");
    require(c.undoLabel() == "Relink audio" && c.isDirty(), "relinking is one undoable, unsaved edit");
    require(c.undo() && c.missingMedia().size() == 2 && c.undoLabel() == undoDepthMarker, "undo returns both to offline");
    require(c.redo() && c.missingMedia().empty(), "redo brings them back");
    alien::command::relinkMissingAudio(c, moved); waitIdle(c);
    require(lastStatus == "No audio is missing." || c.missingMedia().empty(), "relinking with nothing missing is harmless");

    c.discardRecovery();
    alien::ProjectController::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: missing audio opens offline, keeps references, and relinks by name\n";
}

// PARITY-32 (format 163): audio in a parked Session playlist through saving, moving, losing and relinking its file.
static void parkedPlaylistAudioTests() {
    namespace cmd = alien::command;
    using K = alien::session_playlist::Kind;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioParkedAudio", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    std::atomic<bool> cancel{false}; juce::String error;
    const auto makeClip = [](float level) {
        auto clip = std::make_shared<alien::SessionAudioClip>();
        clip->sampleRate = 8000; clip->channels = 1; clip->frames = 800; clip->left.assign(800, level); clip->buildWaveform();
        return clip;
    };
    const auto waitIdle = [](alien::ProjectController& c) { for (int i = 0; i < 800 && c.isBusy(); ++i) pump(10); require(!c.isBusy(), "controller finishes"); };
    const auto save = [&](alien::ProjectController& c, const juce::File& file, bool portable) {
        bool done = false, ok = false;
        c.writeProject(file, portable, [&](bool r) { ok = r; done = true; });
        for (int i = 0; i < 800 && !done; ++i) pump(10);
        require(done, "the save finishes");
        return ok;
    };
    // Track 2's first playlist is the parked one: take.wav in scene 1 (its own file) and loop.wav in scene 2 (also in track 1's grid).
    const auto parked = [](const alien::ProjectController& c, int scene) {
        const auto& d = c.document();
        return d.contentOf(d.playlistsOf(d.tracks[1].id)[0]->column[static_cast<std::size_t>(scene)]);
    };
    const auto samples = root.getChildFile("samples");
    const auto take = samples.getChildFile("take.wav"), loop = samples.getChildFile("loop.wav");
    require(samples.createDirectory().wasOk() && alien::writeClipWav(take, *makeClip(0.2f), cancel, error)
        && alien::writeClipWav(loop, *makeClip(0.3f), cancel, error), "write samples");
    const auto song = root.getChildFile("Song.alienstudio"), portable = root.getChildFile("portable/Song.alienstudio");
    require(portable.getParentDirectory().createDirectory().wasOk(), "portable folder");
    {
        ToneEngine engine; alien::ProjectController c(engine); cmd::CommandEngine commands(c);
        require(cmd::installDecodedAudio(c, loop, 0, 0, makeClip(0.3f)).ok && cmd::installDecodedAudio(c, take, 1, 0, makeClip(0.2f)).ok
            && cmd::installDecodedAudio(c, loop, 1, 1, makeClip(0.3f)).ok, "install clips");
        require(commands.execute(cmd::EditSessionPlaylist{K::create, 1, -1, "Alt"}).changed, "park the audio column");
        require(save(c, song, false), "save with parked audio");
        require(save(c, portable, true), "collect the parked audio too");
        require(parked(c, 0).audioFilePath.contains("_media_") && juce::File(parked(c, 0).audioFilePath).existsAsFile(), "the open project follows the collected file");
        require(c.document().clip(0, 0).audioFilePath == parked(c, 1).audioFilePath, "a file two clips use is collected once");
    }
    // The file asks for a loop and a new pitch on the parked take.
    {
        alien::SessionProjectData data;
        require(alien::parseSessionProject(song.loadFileAsString(), data, error), "read the project");
        data.sessionPlaylists[0].column[0].audioLoop = true;
        data.sessionPlaylists[0].column[0].audioPitch = {5, 0};
        require(song.replaceWithText(alien::serializeSessionProject(data)), "write it back");
    }
    const auto linkedSong = root.getChildFile("Linked.alienstudio");
    {
        ToneEngine engine; alien::ProjectController c(engine); cmd::CommandEngine commands(c);
        c.openProject(song); waitIdle(c);
        while (c.document().sceneCount() < 9) require(c.addScene(), "make room for the linked cells");
        require(c.copyCell(0, 0), "copy the grid's decoded source");
        for (int s = 1; s < 9; ++s)
            require(commands.execute(cmd::PasteLinkedClip{0, s}).changed, "link the recording into another scene");
        require(save(c, linkedSong, false), "save nine linked cells and the parked pitch render");
    }
    {
        ToneEngine engine; alien::ProjectController c(engine);
        const auto before = c.availableAudioBytes();
        c.openProject(linkedSong); waitIdle(c);
        require(c.currentFile() == linkedSong && c.missingMedia().empty(), "reopen the linked recording");
        const auto source = c.document().clip(0, 0).audio;
        require(source && c.document().linkedCells(0, 0) == 9, "all nine linked cells survive the round trip");
        for (int s = 1; s < 9; ++s)
            require(c.document().clip(0, s).audio == source, "linked grid cells reuse the same decoded source");
        const auto pitched = parked(c, 0);
        require(parked(c, 1).audio == source && pitched.audio && pitched.audioPitchRender
            && pitched.playbackAudio()->streamed() && pitched.playbackAudio()->decodedBytes() == 0,
            "a parked clip shares the grid source and pitch playback uses a disk cache");
        require(c.availableAudioBytes() == before - source->decodedBytes() - pitched.audio->decodedBytes(),
            "the budget charges exactly the two distinct decoded files");
    }
    {
        ToneEngine engine; alien::ProjectController c(engine); cmd::CommandEngine commands(c);
        c.openProject(song); waitIdle(c);
        require(c.currentFile() == song && c.missingMedia().empty() && parked(c, 0).hasAudio() && parked(c, 0).audioLoop
            && parked(c, 0).audioPitchRender != nullptr && parked(c, 0).playbackAudio() != parked(c, 0).audio, "parked audio opens decoded, looped and pitched");
        require(parked(c, 1).audio == c.document().clip(0, 0).audio, "a file the grid also plays is decoded once");
        require(!c.isDirty(), "opening is not an edit");
        const auto audio = parked(c, 0).audio;
        require(commands.execute(cmd::EditSessionPlaylist{K::switchTo, 1, 0, {}}).changed && c.document().clip(1, 0).audio == audio && c.document().clip(1, 0).audioLoop, "switching to it shows the clip");
    }
    require(samples.moveFileTo(root.getChildFile("moved")), "move the samples away");
    {
        ToneEngine engine; alien::ProjectController c(engine); cmd::CommandEngine commands(c);
        c.openProject(portable); waitIdle(c);
        require(c.missingMedia().empty() && parked(c, 0).hasAudio() && parked(c, 1).hasAudio(), "the portable copy still has all of its audio");

        juce::String lastTip;
        c.onProjectStatus = [&](const juce::String&, const juce::String& tip) { lastTip = tip; };
        c.openProject(song); waitIdle(c);
        const auto missing = c.missingMedia();
        require(missing.size() == 3 && missing[0].playlist.isEmpty() && missing[1].playlist == "Playlist 1" && missing[1].track == 1 && missing[1].slot == 0
            && missing[1].fileName() == "take.wav" && missing[2].slot == 1, "parked clips are listed as missing after the grid's");
        require(lastTip.contains("in playlist \"Playlist 1\"") && parked(c, 0).audioOffline(), "the message says which playlist");
        require(save(c, root.getChildFile("Resaved.alienstudio"), false), "it saves with the audio offline");
        alien::SessionProjectData reread;
        require(alien::parseSessionProject(root.getChildFile("Resaved.alienstudio").loadFileAsString(), reread, error)
            && reread.sessionPlaylists[0].column[0].audioFilePath.endsWith("take.wav") && reread.sessionPlaylists[0].column[0].audioPitch.active(), "and keeps the reference");
        cmd::relinkMissingAudio(c, root.getChildFile("moved")); waitIdle(c);
        require(c.missingMedia().empty() && parked(c, 0).hasAudio() && parked(c, 0).audioPitchRender != nullptr
            && parked(c, 0).audioFilePath == root.getChildFile("moved/take.wav").getFullPathName(), "relinking finds parked files too");
        require(c.undo() && c.missingMedia().size() == 3 && c.redo() && c.missingMedia().empty(), "in one Undo step");
        require(commands.execute(cmd::EditSessionPlaylist{K::switchTo, 1, 0, {}}).changed && c.document().clip(1, 0).hasAudio(), "and the relinked clip can be shown");
        c.discardRecovery();
    }
    alien::ProjectController::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: audio in parked Session playlists saves, opens, collects and relinks\n";
}

// The timeline inside the controller: refused while busy, checked against the real project, lengths
// that follow the tempo, and clips that stay attached to the right track, scene and pattern.
static void stereoSplitTests() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioSplit", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    std::atomic<bool> cancel{false}; juce::String error;
    auto source = std::make_shared<alien::SessionAudioClip>();
    source->sampleRate = 48000; source->channels = 2; source->frames = 9600;
    for (std::size_t i = 0; i < source->frames; ++i) {
        source->left.push_back(0.4f * std::sin(0.02f * static_cast<float>(i)));
        source->right.push_back(0.25f * std::sin(0.07f * static_cast<float>(i)));
    }
    source->buildWaveform();
    const auto wav = root.getChildFile("stereo.wav");
    require(alien::writeClipWav(wav, *source, cancel, error), "write a stereo sample");

    auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000);
    alien::ProjectController c(*engine); c.pushDocumentToEngine();
    auto waitIdle = [&] { for (int i = 0; i < 400 && c.isBusy(); ++i) pump(10); require(!c.isBusy(), "controller finishes"); };
    alien::command::importSampleToSong(c, wav, 0, 0); waitIdle();
    require(c.timeline().regions.size() == 1, "the sample is on the Song");
    const auto original = c.timeline().regions[0];

    auto render = [&] {
        std::vector<float> out;
        engine->patternMode.store(2); engine->timelineSeek.store(0); engine->playing.store(true);
        std::array<float, 256> l{}, r{};
        for (int block = 0; block < 40; ++block) {
            float* channels[]{l.data(), r.data()};
            engine->audioDeviceIOCallbackWithContext(nullptr, 0, channels, 2, 256, {});
            out.insert(out.end(), l.begin(), l.end()); out.insert(out.end(), r.begin(), r.end());
        }
        engine->playing.store(false);
        float* channels[]{l.data(), r.data()};
        for (int block = 0; block < 40; ++block) engine->audioDeviceIOCallbackWithContext(nullptr, 0, channels, 2, 256, {});
        return out;
    };
    const auto before = render();
    float loudest = 0;
    for (const float v : before) loudest = std::max(loudest, std::abs(v));
    require(loudest > 0.05f, "the stereo clip is heard");

    juce::String result = "pending";
    c.splitStereoClip(original.id, root.getChildFile("takes"), [&](const juce::String& e) { result = e; });
    waitIdle();
    require(result.isEmpty(), "the split succeeds");
    const auto& d = c.document();
    require(d.trackCount() == 6 && d.tracks[4].name.endsWith(" L") && d.tracks[5].name.endsWith(" R"), "two named tracks");
    require(d.tracks[4].settings.pan == -1.0f && d.tracks[5].settings.pan == 1.0f, "panned hard left and right");
    require(c.timeline().regions.size() == 3 && c.timeline().find(original.id)->muted, "the original is muted");
    for (const auto& region : c.timeline().regions) if (region.row >= 4) {
        require(!region.muted && region.start == original.start && region.length == original.length && region.offset == original.offset, "same place and trim");
        const auto audio = d.placementContent(region).audio;
        require(audio && audio->channels == 1 && audio->frames == source->frames, "mono audio of the same length");
        const auto& wanted = region.row == 4 ? source->left : source->right;
        for (std::size_t i = 0; i < source->frames; i += 97) require(std::abs(audio->left[i] - wanted[i]) < 1.0e-4f, "the channel's own samples");
    }
    const auto after = render();
    require(after.size() == before.size(), "same length");
    // The first blocks are the strips' levels ramping in, so the comparison starts after them.
    for (std::size_t i = 8 * 512; i < after.size(); ++i) require(std::abs(after[i] - before[i]) < 1.0e-3f, "the two tracks sound like the original");
    result = "pending";
    c.splitStereoClip(c.timeline().regions.back().id, root.getChildFile("takes"), [&](const juce::String& e) { result = e; });
    require(result.isNotEmpty(), "a mono clip is refused");
    require(c.undo() && c.document().trackCount() == 4 && c.timeline().regions.size() == 1 && !c.timeline().regions[0].muted, "one Undo step");

    // PARITY-35: separating the same clip, with a stand-in model that gives every stem a quarter of the mix.
    const auto quarter = [](const std::vector<float>&, const std::vector<float>&, std::vector<float>& masks) {
        using namespace alien::stem_separation;
        masks.assign(maskValues, 0.0f);
        std::fill_n(masks.begin(), maskValues / 2, 0.25f);   // the real halves
        return true;
    };
    std::vector<std::pair<juce::File, int>> written;   // the four stem files and a track for each
    result = "pending";
    c.separateStemsClip(original.id, [&](const juce::File& file) {
        alien::ProjectController::StemFiles made;
        const auto folder = root.getChildFile("takes");
        folder.createDirectory();
        const auto done = alien::stem_separation::exportFiles(file, folder, quarter, {});
        made.error = done.error;
        for (std::size_t stem = 0; stem < made.files.size(); ++stem)
            made.files[stem] = done.directory.getChildFile(alien::stem_separation::stemFileNames[stem]);
        for (std::size_t stem = 0; stem < made.files.size(); ++stem) written.emplace_back(made.files[stem], 4 + static_cast<int>(stem));
        return made;
    }, [&](const juce::String& e) { result = e; });
    // The spectrograms of even one chunk take several seconds in a Debug build on a slow computer.
    for (int i = 0; i < 12000 && c.isBusy(); ++i) pump(10);
    waitIdle();
    require(result.isEmpty(), "the separation succeeds");
    require(d.trackCount() == 8 && d.tracks[4].name.endsWith(" Drums") && d.tracks[5].name.endsWith(" Bass")
            && d.tracks[6].name.endsWith(" Other") && d.tracks[7].name.endsWith(" Vocals"), "four named tracks");
    require(c.timeline().regions.size() == 5 && c.timeline().find(original.id)->muted, "the original clip is muted");
    for (const auto& region : c.timeline().regions) if (region.row >= 4)
        require(!region.muted && region.start == original.start && region.length == original.length && region.audioOffset == original.audioOffset,
                "each stem is lined up with the clip");
    const auto stems = render();
    // The stems are made at 44.1 kHz from a 48 kHz clip, so the samples next to the clip's abrupt end ring a little.
    for (std::size_t i = 8 * 512; i < stems.size(); ++i) {
        const std::size_t frame = i / 512 * 256 + i % 256;   // each block is 256 left samples, then 256 right
        if (frame + 64 >= source->frames && frame < source->frames + 64) continue;
        require(std::abs(stems[i] - before[i]) < 5.0e-3f, "the four stems together sound like the original");
    }
    require(c.undo() && c.document().trackCount() == 4 && c.timeline().regions.size() == 1 && !c.timeline().regions[0].muted,
            "one Undo removes all four tracks and unmutes the clip");

    result = "pending";
    c.separateStemsClip(original.id, [](const juce::File&) { alien::ProjectController::StemFiles made; made.cancelled = true; return made; },
                        [&](const juce::String& e) { result = e; });
    waitIdle();
    require(result.containsIgnoreCase("cancelled") && d.trackCount() == 4 && !c.timeline().regions[0].muted, "cancelling changes nothing");

    // A folder of stems goes onto four tracks; the files load one after another, and every one of them has to land.
    for (int track = 0; track < 4; ++track) alien::command::CommandEngine(c).execute(alien::command::CreateTrack{});
    alien::command::importSamplesToSong(c, written, 0);
    for (int i = 0; i < 2000 && c.isBusy(); ++i) pump(10);
    waitIdle();
    for (int row = 4; row < 8; ++row)
        require(std::any_of(c.timeline().regions.begin(), c.timeline().regions.end(), [row](const auto& r) { return r.row == row; }),
                "each stem file is on its track");
    root.deleteRecursively();
}

static void timelineIntegrationTests() {
    using namespace alien::timeline;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioTimelineCtl", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    std::atomic<bool> cancel{false}; juce::String error;
    auto makeClip = [](int rate, std::size_t frames) {
        auto clip = std::make_shared<alien::SessionAudioClip>();
        clip->sampleRate = rate; clip->channels = 1; clip->frames = frames; clip->left.assign(frames, 0.25f); clip->buildWaveform();
        return clip;
    };
    auto waitIdle = [](alien::ProjectController& c) { for (int i = 0; i < 400 && c.isBusy(); ++i) pump(10); require(!c.isBusy(), "controller finishes"); };
    auto closeTo = [](double a, double b, const char* message) { require(std::abs(a - b) < 1.0e-9, message); };

    {   // Nothing on the timeline changes while a file is loading.
        const auto wav = root.getChildFile("busy.wav");
        require(alien::writeClipWav(wav, *makeClip(8000, 80), cancel, error), "write a sample");
        ToneEngine engine; alien::ProjectController c(engine); c.pushDocumentToEngine();
        alien::command::importAudioFile(c, wav, 0, 0);
        require(c.isBusy(), "an import is under way");
        require(!alien::test::placeSongClip(c,0, 0, 0) && c.timeline().regions.empty(), "the timeline cannot be edited while a file is loading");
        waitIdle(c);
        require(alien::test::placeSongClip(c,0, 0, 0) && c.timeline().regions.size() == 1, "and can be once it has finished");
    }
    {   // Only what the project has can be placed, and an edit that changes nothing is not an edit.
        ToneEngine engine; alien::ProjectController c(engine); c.pushDocumentToEngine();
        const auto label = c.undoLabel();
        require(c.document().trackCount() == 4 && c.document().sceneCount() == 4 && c.channelRack().patternCount == 1, "a new project's size");
        require(!alien::test::placeSongClip(c,5, 0, 0), "no clip on a track the project does not have");
        require(!alien::test::placeSongClip(c,0, 9, 0), "no clip from a scene the project does not have");
        require(!alien::test::placeSongClip(c,rackRowBase, 3, 0), "no pattern the rack does not have");
        require(c.timeline().regions.empty() && c.undoLabel() == label, "and nothing was recorded");
        const auto same = alien::command::CommandEngine(c).execute(alien::command::SetSongLength{c.timeline().lengthBars});
        require(same.ok && !same.changed && c.undoLabel() == label, "an edit that leaves the timeline as it was reports no change");
    }
    {   // Audio lasts as long as the project tempo says, rounded up to the next sixteenth, and trims by that tempo too.
        const auto wav = root.getChildFile("tempo.wav");
        require(alien::writeClipWav(wav, *makeClip(8000, 10400), cancel, error), "write a 1.3 second sample");
        ToneEngine engine; alien::ProjectController c(engine); c.pushDocumentToEngine();
        require(alien::command::installDecodedAudio(c,wav, 1, 0, makeClip(8000, 10400)).ok, "install the audio");
        alien::command::CommandEngine(c).execute(alien::command::SetTempo{100});
        require(c.naturalLength(1, 0) == 9 * ticksPerStep, "1.3 seconds at 100 BPM is 2080 ticks, rounded up to 9 sixteenths");
        std::uint32_t id = 0;
        require(alien::test::placeSongClip(c,1, 0, 0, &id) && c.timeline().find(id) != nullptr && c.timeline().find(id)->length == 9 * ticksPerStep, "a placed audio clip has that length");
        require(alien::command::CommandEngine(c).batch({alien::command::TrimSongClipStart{id, 480}}, "Trim").changed, "trim the front");
        closeTo(c.timeline().find(id)->audioOffset, 0.3, "480 ticks at 100 BPM is 0.3 seconds of the audio");
        require(c.naturalLength(rackRowBase, 0) == 16 * ticksPerStep, "a rack pattern lasts its length in steps");
    }
    {   // Clips stay attached to their track, scene and pattern as those are moved, added and deleted.
        ToneEngine engine; alien::ProjectController c(engine); c.pushDocumentToEngine();
        std::uint32_t a = 0, b = 0, p0 = 0, p1 = 0, p2 = 0;
        require(alien::test::placeSongClip(c,2, 1, 0, &a) && alien::test::placeSongClip(c,3, 2, ticksPerBar, &b), "two clips");
        require(rack_cmd::CommandEngine(c).batch({rack_cmd::CreateRackPattern{},
                rack_cmd::CreateRackPattern{}}, "Two more patterns").changed, "three patterns");
        require(alien::test::placeSongClip(c,rackRowBase, 0, 0, &p0) && alien::test::placeSongClip(c,rackRowBase + 1, 1, 0, &p1) && alien::test::placeSongClip(c,rackRowBase + 2, 2, 0, &p2), "three patterns on three lanes");
        auto rowOf = [&](std::uint32_t id) { const auto* r = c.timeline().find(id); return r != nullptr ? r->row : -1; };
        auto sourceOf = [&](std::uint32_t id) { const auto* r = c.timeline().find(id); return r != nullptr ? r->source : -1; };

        require(c.moveTrack(2, 1) && rowOf(a) == 3 && rowOf(b) == 2, "clips follow their tracks when two tracks swap places");
        require(c.duplicateScene(0) && sourceOf(a) == 2 && sourceOf(b) == 3, "a scene added in front pushes later clips along");
        require(c.moveScene(3, -1) && sourceOf(a) == 3 && sourceOf(b) == 2, "clips follow their scenes when two scenes swap places");
        require(c.deleteScene(2) && c.timeline().find(b) == nullptr && sourceOf(a) == 2, "deleting a scene removes its clips and renumbers the rest");
        require(c.deleteTrack(0) && rowOf(a) == 2, "deleting a track renumbers the tracks after it");
        require(c.deleteTrack(2) && c.timeline().find(a) == nullptr, "and removes the clips of the track that went");
        require(!alien::command::CommandEngine(c).execute(alien::command::DeleteRackPattern{1}).ok && c.timeline().find(p1) != nullptr,
                "a bank source with explicit Song uses is protected");
        require(alien::command::CommandEngine(c).batch({alien::command::DeleteSongClips{{p1}}}, "Remove placement").changed && alien::command::CommandEngine(c).execute(alien::command::DeleteRackPattern{1}).changed
                && sourceOf(p2) == 1 && sourceOf(p0) == 0, "after clearing its uses, deletion remaps other sources by identity");
        require(c.timeline().valid(c.document().trackCount(), c.document().sceneCount(), c.channelRack().patternCount), "the timeline is still valid for the project");
        require(!rack_cmd::CommandEngine(c).batch({rack_cmd::DeleteRackPattern{1}}, "Remove a pattern").changed, "named rack commands also protect used sources");
        require(alien::command::CommandEngine(c).batch({alien::command::DeleteSongClips{{p2}}}, "Remove placement").changed
            && rack_cmd::CommandEngine(c).batch({rack_cmd::DeleteRackPattern{1}}, "Remove a pattern").changed, "clear the placement before removing its bank source");
        require(c.timeline().find(p2) == nullptr && c.timeline().find(p0) != nullptr
                && c.timeline().valid(c.document().trackCount(), c.document().sceneCount(), c.channelRack().patternCount),
                "a clip of a pattern that no longer exists is dropped, not left pointing at nothing");
    }
    {   // A clip whose audio file is missing plays nothing, not the notes it also happens to hold.
        const auto wav = root.getChildFile("offline.wav"), song = root.getChildFile("Offline.alienstudio");
        require(alien::writeClipWav(wav, *makeClip(8000, 80), cancel, error), "write a sample");
        {
            ToneEngine engine; alien::ProjectController c(engine);
            alien::test::setNotes(c, 0, 0, patternWith(65));
            alien::test::setNotes(c, 1, 1, patternWith(67));
            require(alien::command::installDecodedAudio(c,wav, 0, 0, makeClip(8000, 80)).ok, "install the audio on a clip that has notes");
            c.commit("Edit");
            bool done = false, ok = false;
            c.writeProject(song, false, [&](bool r) { ok = r; done = true; });
            for (int i = 0; i < 200 && !done; ++i) pump(10);
            require(done && ok, "save");
            const auto live = c.captureArrangement();
            require(live->clips[0][0].audio != nullptr && live->clips[1][1].pattern->notes.size() == 1, "the live song has the audio and the MIDI clip");
        }
        require(wav.deleteFile(), "the audio goes missing");
        ToneEngine engine; alien::ProjectController c(engine);
        c.openProject(song); waitIdle(c);
        require(c.document().clip(0, 0).audioOffline() && c.document().clip(0, 0).notes().notes.size() == 1, "the clip is offline and still holds its notes");
        const auto captured = c.captureArrangement();
        require(captured->clips[0][0].audio == nullptr && captured->clips[0][0].pattern->notes.size() == 0, "but the song plays nothing for it");
        require(captured->clips[1][1].pattern->notes.size() == 1, "an ordinary MIDI clip keeps its notes");
        require(captured->clips[1][1].pattern.shared() == c.document().clip(1, 1).pattern,
                "the song snapshot shares the clip's notes with the document instead of copying them");
        c.discardRecovery();
    }
    alien::ProjectController::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
    std::cout << "PASS: timeline in the controller\n";
}


static void automationUndoTests() {
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController controller(*engine);
    controller.pushDocumentToEngine();
    {
        namespace command = alien::command;
        const alien::automation_edit::LaneRef volume{0, alien::automation::Parameter::volume};
        require(command::CommandEngine(controller).batch({command::AddAutomationPoint{volume, 0, 0.25f}, command::AddAutomationPoint{volume, 960, 1.0f}}, "Automation point").changed,
                "automation is an undoable timeline edit");
    }
    require(controller.captureArrangement()->timeline.automationLanes.size() == 1, "automation reaches playback snapshot");
    require(controller.undo() && controller.timeline().automationLanes.empty(), "undo removes the automation lane");
    require(controller.redo() && controller.timeline().automationLanes.size() == 1, "redo restores the automation lane");
    const auto lanes = controller.timeline().automationLanes;
    const int tracks = controller.document().trackCount();
    require(controller.deleteTrack(0) && controller.timeline().automationLanes.empty(), "track deletion removes automation");
    // Structural controller methods mutate the document; their caller commits
    // the completed operation, unlike a command, which owns its history entry.
    controller.commit("Delete track");
    require(controller.undo() && controller.document().trackCount() == tracks
        && controller.timeline().automationLanes == lanes, "undo track deletion restores exact automation");
    require(controller.captureArrangement()->timeline.automationLanes == lanes, "restored automation reaches playback");
    require(controller.redo() && controller.document().trackCount() == tracks - 1
        && controller.timeline().automationLanes.empty(), "redo track deletion removes automation again");
}

static void parameterAutomationUndoTests() {
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine);
    auto data = alien::toProjectData(c.document());
    data.plugins[0].effects = {{"<PLUGIN name=\"Effect\"/>", {}, false}};
    c.setPluginRacks(data.plugins, data.masterPlugins);
    const auto id = c.document().tracks[0].plugins.effects[0].instanceId;
    {
        namespace command = alien::command;
        alien::automation_edit::LaneRef lane; lane.plugin = {id, "cutoff"};
        require(command::CommandEngine(c).batch({command::AddAutomationPoint{lane, 0, 0.25f}, command::AddAutomationPoint{lane, 960, 0.75f}}, "Parameter lane").changed,
                "parameter lanes use document undo history");
    }
    const auto lanes = c.timeline().parameterLanes;
    require(c.captureArrangement()->timeline.parameterLanes == lanes, "parameter lanes reach arrangement snapshots");
    require(c.undo() && c.timeline().parameterLanes.empty(), "undo removes parameter lane");
    require(c.redo() && c.timeline().parameterLanes == lanes, "redo restores parameter lane exactly");
    data.plugins[0].effects.clear();
    c.setPluginRacks(data.plugins, data.masterPlugins);
    require(c.timeline().parameterLanes == lanes, "removal keeps orphan automation");
    require(c.undo() && c.document().tracks[0].plugins.effects[0].instanceId == id
        && c.timeline().parameterLanes == lanes, "undo removal restores original plugin identity and lane");
}

// T1-03 increment B1: the clip library owns every Session cell's content.
static void clipLibraryOwnershipTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    // The only clip in a new project is the Channel Rack's empty pattern (T1-03 increment C).
    require(d.library.clipCount() == 1 && !d.cellClip(0, 0) && d.clip(0, 0).isEmpty(), "a new project has empty cells and no Session clips");
    // A cell gets a clip when it gets content; later edits are new revisions of the same clip.
    alien::test::setNotes(c, 0, 0, patternWith(60), "Notes");
    const auto first = d.cellClip(0, 0);
    const auto pattern = d.library.clip(first)->pattern;
    require(first && d.library.clipCount() == 2 && d.clip(0, 0).notes().notes[0].pitch == 60, "the cell's notes live in the library");
    alien::test::setNotes(c, 0, 0, patternWith(62), "Notes");
    require(d.cellClip(0, 0) == first && d.library.clip(first)->pattern == pattern && d.library.pattern(pattern)->revision == 2
            && d.clip(0, 0).notes().notes[0].pitch == 62, "an edit is a new revision of the same clip, not a new clip");
    // Undo and redo restore the revision.
    require(c.undo() && d.clip(0, 0).notes().notes[0].pitch == 60 && d.library.pattern(pattern)->revision == 1, "undo restores the earlier revision");
    require(c.redo() && d.clip(0, 0).notes().notes[0].pitch == 62, "redo the later one");
    // Duplicating a scene copies its clips independently.
    alien::test::setNotes(c, 1, 0, patternWith(48), "Notes");
    require(c.duplicateScene(0), "duplicate the scene");
    c.commit("Duplicate scene");
    const auto copy = d.cellClip(0, 1);
    require(copy && copy != first && !d.library.linked(first, copy) && d.clip(0, 1).notes().notes[0].pitch == 62 && d.cellClip(2, 1) == alien::library::ClipId{},
            "the copied scene has clips of its own with the same notes, and empty cells stay empty");
    alien::test::setNotes(c, 0, 1, patternWith(70), "Notes");
    require(d.clip(0, 0).notes().notes[0].pitch == 62 && d.clip(0, 1).notes().notes[0].pitch == 70, "editing the copy leaves the original alone");
    // Moving scenes and tracks moves clips with their cells; deleting a scene drops its clips.
    require(c.moveScene(1, -1) && d.cellClip(0, 0) == copy && d.cellClip(0, 1) == first, "moving a scene moves its clips");
    c.commit("Move scene");
    require(c.moveTrack(0, 1) && d.cellClip(1, 1) == first && d.clip(1, 1).notes().notes[0].pitch == 62, "moving a track moves its clips");
    c.commit("Move track");
    const auto clips = d.library.clipCount();
    require(c.deleteScene(0) && d.library.clipCount() == clips - 2 && d.library.clip(copy) == nullptr && d.library.valid(),
            "deleting a scene drops the clips only it used");
    c.commit("Delete scene");
    require(c.undo() && d.library.clip(copy) != nullptr && d.cellClip(1, 0) == copy, "undo brings them back with the same ids");
    // Clearing a cell drops its clip; an empty clip with its own loop length is kept.
    alien::PianoRollPattern longLoop; longLoop.loopSteps = 32;
    alien::test::setNotes(c, 3, 0, longLoop);
    require(d.cellClip(3, 0) && d.clip(3, 0).notes().loopSteps == 32 && d.clip(3, 0).isEmpty(), "an empty 32-step clip is still a clip");
    alien::test::setNotes(c, 3, 0, alien::PianoRollPattern{});
    require(!d.cellClip(3, 0) && d.library.valid(), "a default empty clip empties the cell");
    // Audio: one media entry per file a clip plays, dropped with the last clip that plays it.
    auto audio = std::make_shared<alien::SessionAudioClip>();
    audio->sampleRate = 8000; audio->channels = 1; audio->frames = 800; audio->left.assign(800, 0.25f); audio->buildWaveform();
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("clip-library-test.wav");
    require(alien::command::installDecodedAudio(c,file, 2, 0, audio).ok && d.clip(2, 0).audio == audio && d.clip(2, 0).audioFilePath == file.getFullPathName()
            && d.media.size() == 1, "imported audio is a media entry its clip plays");
    require(alien::command::CommandEngine(c).execute(alien::command::RemoveClipAudio{2, 0}).changed && d.media.empty() && !d.clip(2, 0).isAudioClip(), "removing it drops the media entry");
    // Saving writes each cell's content; opening gives every non-empty cell its own clip.
    alien::test::setNotes(c, 2, 1, patternWith(62));
    auto reopened = alien::fromProjectData(alien::toProjectData(d));
    require(alien::sameContent(reopened, d) || [&] {
                for (int s = 0; s < d.sceneCount(); ++s) for (int t = 0; t < d.trackCount(); ++t)
                    if (!alien::samePianoRollPattern(d.clip(t, s).notes(), reopened.clip(t, s).notes())) return false;
                return true; }(), "a save round trip keeps every cell's content");
    require(reopened.cellClip(1, 1) && reopened.cellClip(2, 1) && reopened.cellClip(1, 1) != reopened.cellClip(2, 1)
            && !reopened.library.linked(reopened.cellClip(1, 1), reopened.cellClip(2, 1)) && reopened.library.valid(),
            "cells with equal notes open as separate, unlinked clips");
    std::puts("PASS: the clip library owns Session cells");
}

// T1-03 increment B2a: cells that share one clip's content, saved from format 22.
static void linkedClipTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    const auto pitch = [&](int t, int s) { return d.clip(t, s).notes().notes.size() != 0 ? d.clip(t, s).notes().notes[0].pitch : -1; };
    alien::test::setNotes(c, 0, 0, patternWith(60), "Notes");
    require(!c.canPasteLinked() && !alien::command::CommandEngine(c).execute(alien::command::PasteLinkedClip{1, 1}).changed && c.copyCell(0, 0) && c.canPasteLinked(), "Copy enables the pastes");
    // Paste linked: a new clip sharing the content.
    require(alien::command::CommandEngine(c).execute(alien::command::PasteLinkedClip{1, 1}).changed && c.undoLabel() == "Paste linked clip", "Paste linked is one undo step");
    require(d.cellClip(1, 1) && d.cellClip(1, 1) != d.cellClip(0, 0) && d.linkOf(1, 1) == d.linkOf(0, 0) && d.linkedCells(0, 0) == 2 && pitch(1, 1) == 60,
            "the pasted cell has a clip of its own that shares the content");
    require(!alien::command::CommandEngine(c).execute(alien::command::PasteLinkedClip{1, 1}).changed, "pasting the same link again changes nothing");
    alien::test::setNotes(c, 1, 1, patternWith(64), "Notes");
    require(pitch(0, 0) == 64 && pitch(1, 1) == 64 && d.linkedCells(0, 0) == 2, "editing either cell edits both");
    // Paste a copy: independent.
    require(alien::command::CommandEngine(c).execute(alien::command::PasteClip{2, 0}).changed && c.undoLabel() == "Paste clip" && pitch(2, 0) == 60 && d.linkOf(2, 0) != d.linkOf(0, 0),
            "Paste is an independent copy of what was copied (as it was when copied)");
    alien::test::setNotes(c, 2, 0, patternWith(48), "Notes");
    require(pitch(0, 0) == 64 && pitch(2, 0) == 48, "editing the copy leaves the original alone");
    // A third link, then Make unique forks just one cell.
    require(alien::command::CommandEngine(c).execute(alien::command::PasteLinkedClip{3, 3}).changed && d.linkedCells(0, 0) == 3, "three cells linked");
    require(alien::command::CommandEngine(c).execute(alien::command::MakeClipUnique{1, 1}).changed && c.undoLabel() == "Make clip independent" && d.linkedCells(1, 1) == 1 && d.linkedCells(0, 0) == 2 && pitch(1, 1) == 64,
            "Make unique gives one cell its own copy; the others stay linked");
    require(!alien::command::CommandEngine(c).execute(alien::command::MakeClipUnique{1, 1}).changed, "a cell that shares nothing is already unique");
    alien::test::setNotes(c, 1, 1, patternWith(72), "Notes");
    require(pitch(0, 0) == 64 && pitch(3, 3) == 64, "its edits are its own");
    // Clearing a linked cell leaves the others their content.
    require(alien::command::CommandEngine(c).execute(alien::command::DeleteClip{3, 3}).changed && !d.cellClip(3, 3) && pitch(0, 0) == 64 && d.linkedCells(0, 0) == 1, "clearing one linked cell empties only that cell");
    require(c.undo() && d.linkedCells(0, 0) == 2 && pitch(3, 3) == 64, "undo brings the link back");
    // Linking two cells that already hold equal notes is still an edit.
    alien::test::setNotes(c, 2, 3, patternWith(64), "Notes");
    require(c.copyCell(0, 0) && alien::command::CommandEngine(c).execute(alien::command::PasteLinkedClip{2, 3}).changed && c.undoLabel() == "Paste linked clip" && d.linkedCells(0, 0) == 3,
            "linking equal content is an undoable edit");
    // Saving: links survive, written only where content is shared, from format 22.
    const auto data = alien::toProjectData(d);
    require(data.clips[0][0].link != 0 && data.clips[0][0].link == data.clips[3][3].link && data.clips[1][1].link == 0 && data.valid(),
            "linked cells save one link; unshared cells none");
    const auto json = alien::serializeSessionProject(data);
    alien::SessionProjectData parsed; juce::String error;
    require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 22 && alien::parseSessionProject(json, parsed, error), "written and read as format 22");
    auto reopened = alien::fromProjectData(parsed);
    require(reopened.linkedCells(0, 0) == 3 && reopened.linkOf(3, 3) == reopened.linkOf(0, 0) && reopened.linkedCells(1, 1) == 1 && reopened.library.valid(),
            "links survive a save and reopen");
    auto edited = reopened.clip(3, 3); edited.pattern = std::make_shared<const alien::PianoRollPattern>(patternWith(50)); reopened.setClip(3, 3, edited);
    require(reopened.clip(0, 0).notes().notes[0].pitch == 50 && reopened.clip(2, 3).notes().notes[0].pitch == 50, "and still edit together");
    // Damaged and older files.
    auto broken = juce::JSON::parse(json);
    auto* scenes = broken.getProperty("scenes", {}).getArray();
    scenes->getReference(3).getArray()->getReference(3).getDynamicObject()->setProperty("loopSteps", 32);
    require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error), "linked cells with different content are rejected");
    broken = juce::JSON::parse(json);
    broken.getProperty("scenes", {}).getArray()->getReference(0).getArray()->getReference(0).getDynamicObject()->setProperty("link", "zz");
    require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error), "a link that is not an id is rejected");
    auto old = juce::JSON::parse(json);
    old.getDynamicObject()->setProperty("version", 21);
    for (auto& scene : *old.getProperty("scenes", {}).getArray()) for (auto& cell : *scene.getArray()) cell.getDynamicObject()->removeProperty("link");
    require(alien::parseSessionProject(juce::JSON::toString(old), parsed, error) && alien::fromProjectData(parsed).linkedCells(0, 0) == 1,
            "a format 21 project opens with every cell its own");
    std::puts("PASS: linked Session clips");
}

static void placementUniqueTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    using alien::timeline::ticksPerBar;
    alien::test::setNotes(c, 0, 0, patternWith(60), "Notes");
    std::uint32_t first = 0, second = 0;
    require(alien::test::placeSongClip(c,0, 0, 0, &first) && alien::test::placeSongClip(c,0, 0, 4 * ticksPerBar, &second), "two placements of one cell");
    require(c.placementShared(first) && c.placementShared(second), "they share what they play");
    const auto scenes = d.sceneCount();
    const auto clips = d.library.clipCount();
    require(alien::command::CommandEngine(c).execute(alien::command::MakeSongClipUnique{second}).changed && c.undoLabel() == "Make placement unique", "Make placement unique is one undo step");
    const auto* own = d.timeline.find(second);
    require(own != nullptr && own->ownsClip() && own->source == -1 && d.sceneCount() == scenes && d.library.clipCount() == clips + 1
            && d.timeline.find(first)->playsCell(), "a MIDI placement gets a clip of its own, with no Session cell or new scene");
    require(d.placementContent(*own).notes().notes[0].pitch == 60 && d.placementName(own->clip) == d.scenes[0].name,
            "an independent copy of the same notes, named after the scene it came from");
    require(alien::command::CommandEngine(c).execute(alien::command::SetPlacementClipNotes{own->clip, std::make_shared<const alien::PianoRollPattern>(patternWith(70))}).changed,
        "the piano roll edits a placement clip through the command");
    require(d.clip(0, 0).notes().notes[0].pitch == 60 && d.placementContent(*d.timeline.find(second)).notes().notes[0].pitch == 70,
            "editing it leaves the cell and the other placement alone");
    require(!alien::command::CommandEngine(c).execute(alien::command::MakeSongClipUnique{second}).changed && !c.placementShared(first) && !c.placementShared(second), "neither placement shares anything now");
    require(c.undo() && d.placementContent(*d.timeline.find(second)).notes().notes[0].pitch == 60, "undo takes the edit back");
    require(c.undo() && d.timeline.find(second)->playsCell() && d.timeline.find(second)->source == 0 && d.library.clipCount() == clips,
            "undo puts it back on the shared cell, and its clip is gone");
    require(c.redo() && d.timeline.find(second)->ownsClip(), "redo makes it unique again");
    std::puts("PASS: making one placement unique");
}

static void placementClipTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    using alien::timeline::ticksPerBar;
    alien::test::setNotes(c, 1, 0, patternWith(48), "Notes");
    std::uint32_t a = 0, b = 0;
    require(alien::test::placeSongClip(c,1, 0, 0, &a) && alien::test::placeSongClip(c,1, 0, 2 * ticksPerBar, &b) && alien::command::CommandEngine(c).execute(alien::command::MakeSongClipUnique{a}).changed, "a placement clip");
    const auto clip = d.timeline.find(a)->clip;
    const auto cell = d.cellClip(1, 0);
    require(!alien::command::CommandEngine(c).execute(alien::command::SetPlacementClipNotes{0, std::make_shared<const alien::PianoRollPattern>(patternWith(70))}).ok
            && !alien::command::CommandEngine(c).execute(alien::command::SetPlacementClipNotes{cell.value, std::make_shared<const alien::PianoRollPattern>(patternWith(70))}).ok
            && d.clip(1, 0).notes().notes[0].pitch == 48, "placement edits refuse zero and Session clip ids without changing cells");
    // Copies of a placement share its clip, as copies of a cell's placement share the cell.
    require(alien::command::CommandEngine(c).batch({alien::command::DuplicateSongClips{{a}}}, "Duplicate").changed, "duplicate the placement");
    std::uint32_t copy = 0;
    for (const auto& r : d.timeline.regions) if (r.id != a && r.clip == clip) copy = r.id;
    require(copy != 0 && c.placementShared(a) && c.placementShared(copy), "the duplicate shares the placement clip");
    require(alien::command::CommandEngine(c).execute(alien::command::SetPlacementClipNotes{clip, std::make_shared<const alien::PianoRollPattern>(patternWith(55))}).changed,
        "edit the shared clip through the command");
    require(d.placementContent(*d.timeline.find(copy)).notes().notes[0].pitch == 55 && d.clip(1, 0).notes().notes[0].pitch == 48,
            "both placements hear the edit; the cell does not");
    // The engine gets the placement clip with the song.
    const auto song = c.captureArrangement();
    require(alien::ArrangementMailbox::validSnapshot(*song) && song->placements.size() == 1
            && song->clipFor(*d.timeline.find(copy), 1).pattern->notes[0].pitch == 55
            && song->clipFor(*d.timeline.find(b), 1).pattern->notes[0].pitch == 48, "the song snapshot plays each region's own content");
    auto missing = *song; missing.placements.clear();
    require(!alien::ArrangementMailbox::validSnapshot(missing), "a snapshot without a region's placement clip is refused");
    // A placement clip belongs to no scene: deleting or moving scenes leaves it where it is.
    const auto regions = d.timeline.regions.size();
    require(c.deleteScene(0), "delete the scene the clip came from");
    c.commit("Delete scene");
    require(d.timeline.regions.size() == regions - 1 && d.timeline.find(a) != nullptr && d.timeline.find(copy) != nullptr && d.timeline.find(b) == nullptr,
            "the cell's placement goes with its scene; the placement clips stay");
    require(c.undo() && d.timeline.find(b) != nullptr, "undo brings the scene back");
    // Removing every region that plays it drops the clip; undo brings it back.
    const auto clips = d.library.clipCount();
    require(alien::command::CommandEngine(c).batch({alien::command::DeleteSongClips{{a, copy}}}, "Delete").changed && d.library.clipCount() == clips - 1,
            "a placement clip nothing plays is dropped");
    require(c.undo() && d.library.clip(alien::library::ClipId{clip}) != nullptr && d.placementContent(*d.timeline.find(a)).notes().notes[0].pitch == 55,
            "undo restores it with its notes");
    std::puts("PASS: placement clips (copies, engine, scenes, pruning)");
}

static void placementClipFileTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    using alien::timeline::ticksPerBar;
    alien::test::setNotes(c, 0, 0, patternWith(60), "Notes");
    std::uint32_t a = 0, b = 0;
    require(alien::test::placeSongClip(c,0, 0, 0, &a) && alien::test::placeSongClip(c,0, 0, ticksPerBar, &b) && alien::command::CommandEngine(c).execute(alien::command::MakeSongClipUnique{a}).changed, "a placement clip");
    require(alien::command::CommandEngine(c).batch({alien::command::DuplicateSongClips{{a}}}, "Duplicate").changed, "and a copy of it");
    require(alien::command::CommandEngine(c).execute(alien::command::SetPlacementClipNotes{d.timeline.find(a)->clip, std::make_shared<const alien::PianoRollPattern>(patternWith(66))}).changed,
        "with notes of its own through the command");
    require(c.deleteReturn(1) && c.addReturn("Song echo") == 1 && c.addReturn("Extra return") == 4,
            "placement project supports renamed and extra returns");
    require(c.deleteReturn(2), "placement project supports a removed return");
    const auto data = alien::toProjectData(d);
    require(data.valid() && data.placementClips.size() == 1, "saved once, however many regions play it");
    const auto json = alien::serializeSessionProject(data);
    alien::SessionProjectData parsed; juce::String error;
    require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 24 && alien::parseSessionProject(json, parsed, error), "written and read as format 24 or later");
    const auto reopened = alien::fromProjectData(parsed);
    int own = 0; std::uint64_t shared = 0; bool same = true;
    for (const auto& r : reopened.timeline.regions) if (r.ownsClip()) { ++own; same = same && (shared == 0 || shared == r.clip); shared = r.clip; }
    require(own == 2 && same && reopened.placementContent(*std::find_if(reopened.timeline.regions.begin(), reopened.timeline.regions.end(),
            [](const auto& r) { return r.ownsClip(); })).notes().notes[0].pitch == 66 && reopened.placementName(shared) == "Scene 1",
            "both regions reopen sharing one clip with its notes and name");
    require(reopened.library.valid() && alien::toProjectData(reopened).valid(), "the reopened library is consistent");
    require(reopened.returns[1].used && reopened.returns[1].name == "Song echo" && !reopened.returns[2].used
            && reopened.returns[4].used && reopened.returns[4].name == "Extra return",
            "format 24 preserves renamed, removed and extra return slots alongside placement clips");
    // Damaged and older files.
    auto broken = juce::JSON::parse(json);
    broken.getProperty("placementClips", {})[0].getDynamicObject()->setProperty("id", "0000000000000000");
    require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error), "a Song clip with id 0 is rejected");
    broken = juce::JSON::parse(json);
    broken.getDynamicObject()->removeProperty("placementClips");
    require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error), "a region naming a missing Song clip is rejected");
    broken = juce::JSON::parse(json);
    broken.getProperty("placementClips", {})[0].getDynamicObject()->setProperty("audioFilePath", "C:/x.wav");
    require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error), "a Song clip with audio is rejected");
    broken = juce::JSON::parse(json);
    broken.getDynamicObject()->setProperty("version", 22);
    require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error), "Song clips in an older format are rejected");
    std::puts("PASS: placement clips save and reopen (format 24)");
}

// T1-03 increment C: the Channel Rack's patterns live in the clip library; the rack is their view.
static void rackLibraryTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    using alien::library::ClipId;
    namespace rk = alien::rack;
    const auto clipOf = [&](int slot) { return ClipId{d.channelRack.clips[static_cast<std::size_t>(slot)]}; };
    const auto revisionOf = [&](int slot) { return d.library.pattern(d.library.clip(clipOf(slot))->pattern)->revision; };
    require(clipOf(0) && d.library.clip(clipOf(0)) != nullptr && d.rackMatchesLibrary(), "a new project's pattern is a library clip");
    require(d.library.clip(clipOf(0))->info.name == "Pattern 1", "named after the pattern");

    // A step edit is a new revision of the same clip.
    const auto first = clipOf(0);
    const auto revision = revisionOf(0);
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true}}, "Step").changed, "turn a step on");
    require(clipOf(0) == first && revisionOf(0) == revision + 1 && d.rackMatchesLibrary(), "a step edit is a new revision of the pattern's clip");
    // Notes on a channel are kept as notes, with the dormant steps.
    alien::PianoRollPattern notes; notes.loopSteps = 16; notes.add(62, 1, 3, 0.7f); notes.add(65, 1, 3, 0.6f);
    require(alien::command::CommandEngine(c).execute(alien::command::SetRackChannelNotes{0, 1, std::make_shared<const alien::PianoRollPattern>(notes)}).changed,
        "notes on channel 2 through the command");
    const auto content = d.library.content(first);
    require(content->lanes.size() == 2 && std::get<alien::library::StepLane>(content->lanes[1].content).notes != nullptr && d.rackMatchesLibrary(),
            "the note row is in the clip as notes");

    // A copied pattern is an independent clip.
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::CloneRackPattern{0}}, "Copy pattern").changed, "copy the pattern");
    require(clipOf(1) && clipOf(1) != first && !d.library.linked(first, clipOf(1)) && d.library.clip(clipOf(1))->info.name == "Pattern 2",
            "the copy is a clip of its own");
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{1, 0, 4, true}}, "Step").changed, "edit the copy");
    require(!d.channelRack.pattern(0).steps[0][4].on && d.rackMatchesLibrary(), "the original keeps its steps");

    // Moving a channel changes no content; removing one is an edit of every pattern that used it.
    const auto before = revisionOf(0);
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::MoveRackChannel{0, (0) + (1)}}, "Move channel").changed, "move channel 1 down");
    require(revisionOf(0) == before && d.channelRack.pattern(0).steps[1][0].on && d.rackMatchesLibrary(), "a moved channel keeps its row and the clip its revision");
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::RemoveRackChannel{1}}, "Remove channel").changed, "remove that channel");
    require(revisionOf(0) == before + 1 && d.library.content(first)->lanes.size() == 1 && d.rackMatchesLibrary(), "its lane is gone from the content");
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::AddRackChannel{"kick"},
            rack_cmd::RenameRackChannel{(c).channelRack().channelCount, "New"}}, "Add channel").changed, "add a channel");
    require(!d.channelRack.pattern(0).steps[3][0].on && d.rackMatchesLibrary(), "a new channel does not inherit the removed row");

    // Deleting a pattern drops its clip; undo brings it back.
    const auto copy = clipOf(1);
    const auto copied = d.channelRack.patterns[1];
    require(alien::command::CommandEngine(c).execute(alien::command::DeleteRackPattern{1}).changed && d.library.clip(copy) == nullptr && d.channelRack.patternCount == 1, "deleting a pattern drops its clip");
    require(c.undo() && d.library.clip(copy) != nullptr && d.channelRack.pattern(1) == *copied && d.rackMatchesLibrary(), "undo restores it");

    // Save and reopen: the content comes from the library, and every pattern is its own clip again.
    const auto data = alien::toProjectData(d);
    require(data.valid() && data.channelRack.sameContent(d.channelRack), "a save writes the library's content");
    const auto json = alien::serializeSessionProject(data);
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(json, parsed, error), "reads back");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.rackMatchesLibrary() && reopened.channelRack.sameContent(d.channelRack)
            && reopened.channelRack.clips[0] != 0 && reopened.channelRack.clips[0] != reopened.channelRack.clips[1], "reopens as independent library clips");

    // Ids from another document never name a clip here.
    alien::test::setNotes(c, 0, 0, patternWith(60), "Notes");
    auto withCell = c.document();
    auto stray = withCell.channelRack; stray.clips[0] = withCell.cellClip(0, 0).value;
    stray.clips[1] = 0;
    require(withCell.setRack(stray) && withCell.clip(0, 0).notes().notes[0].pitch == 60 && withCell.rackMatchesLibrary(),
            "a rack naming a Session cell's clip gets a clip of its own, and the cell keeps its notes");
    // Nothing changes when the rack is invalid.
    auto broken = withCell.channelRack; broken.lanes[0] = 0;
    const auto clips = withCell.library.clipCount();
    require(!withCell.setRack(broken) && withCell.library.clipCount() == clips && withCell.rackMatchesLibrary(), "an invalid rack is refused");
    std::puts("PASS: Channel Rack patterns are library clips");
}

static void savedRackBindingTests() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    require([&] {
        alien::PianoRollPattern chord; chord.loopSteps = 16; chord.add(60, .5, 2); chord.add(64, .5, 2);
        return rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 0, true},
            rack_cmd::SetRackStepValue{0, 0, 100, "ratchet", 3}, // dormant, beyond the loop
            rack_cmd::SetRackChannelNotes{0, 1, std::make_shared<const alien::PianoRollPattern>(chord)},
            rack_cmd::CloneRackPattern{0}}, "Rack source").changed;
    }(), "two independent rack sources");
    auto source = c.channelRack().clips[1];
    require(alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{0, 0, source}).changed && alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{0, 1, source}).changed, "two saved assignments share one rack source");
    const auto unchanged = d;
    require(alien::command::CommandEngine(c).execute(alien::command::AssignRackClip{1, 0, c.channelRack().clips[0]}).changed && c.undo() && alien::sameContent(unchanged, d),
            "a scene can bind different sources on independent rows, with one-step undo");
    engine.patternMode.store(1); c.launchClip(3, 2);
    require(engine.requestedTrackRackClip[3].load() == alien::rack::RackPlayer::noLaunchRequest,
        "an ordinary row with no rack occurrence does not queue a spurious rack stop");
    c.launchClip(0, 0);
    require(engine.requestedTrackRackClip[0].load() == source && engine.playing.load(), "a bound Session cell launches its composite source");
    c.stopTrack(0); require(engine.requestedTrackRackClip[0].load() == 0, "the anchor row's stop controls its rack launch");
    c.launchScene(0); require(engine.sceneTrackRackClip[0].load() == source, "a scene queues its composite source with the synchronized launch");
    c.launchClip(1, 2); require(engine.sceneTrackRackClip[0].load() == source && engine.requestedRackClip.load() == alien::rack::RackPlayer::noLaunchRequest,
        "ordinary launch on an unrelated row leaves the rack alone");
    c.launchClip(0, 2); require(engine.requestedTrackRackClip[0].load() == 0, "ordinary launch on the rack's anchor row stops that instance");
    c.launchScene(2); require(engine.sceneTrackRackClip[0].load() == 0, "a scene without a rack assignment queues synchronized rack stop");
    std::uint32_t region{};
    require(alien::test::placeSongClip(c,0, 0, 0, &region) && d.timeline.find(region)->isPattern() && d.timeline.find(region)->rackClip == source,
            "placing a rack cell creates an explicit rack-lane Song reference");
    require(alien::command::CommandEngine(c).execute(alien::command::SetSongClipsMuted{{region}, true}).changed
        && d.timeline.find(region)->source == 1 && d.timeline.find(region)->rackClip == source,
        "a Song edit of a rack reference keeps its identity and source");
    require(c.undo() && c.redo(), "rack reference edits support undo and redo");
    {
        auto malformed = d;
        malformed.timeline.find(region)->rackClip = 0;
        const auto before = malformed;
        require(!malformed.setRack(malformed.channelRack) && alien::sameContent(before, malformed),
            "document rack edits cannot recover missing ownership from an index cache");
    }
    require(alien::command::CommandEngine(c).execute(alien::command::DeleteRackPattern{0}).changed && d.timeline.find(region)->source == 0 && d.timeline.find(region)->rackClip == source,
            "deleting an unused preceding slot remaps the Song cache by identity");
    require(!alien::command::CommandEngine(c).execute(alien::command::DeleteRackPattern{0}).ok, "a source with Session/Song uses cannot be deleted");
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{0, 0, 1, true}}, "Shared edit").changed, "edit shared rack source");
    require(d.clip(0, 0).rackClip == d.clip(0, 1).rackClip && d.timeline.find(region)->rackClip == source && d.rackMatchesLibrary(),
            "Create, Session and Song retain one content owner");
    require(c.copyCell(0, 0) && alien::command::CommandEngine(c).execute(alien::command::PasteClip{1, 2}).changed, "independent rack paste");
    const auto independent = d.clip(1, 2).rackClip;
    require(independent != source && rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackStep{1, 0, 1, false}}, "Independent edit").changed
        && c.channelRack().pattern(0).steps[0][1].on && !c.channelRack().pattern(1).steps[0][1].on,
        "an independent copy changes only its own content");
    alien::test::setNotes(c, 2, 0, patternWith(66), "Ordinary notes");
    require(c.duplicateScene(0), "duplicate scene with a composite assignment"); c.commit("Duplicate scene");
    const auto sceneCopy = d.clip(0, 1).rackClip;
    require(sceneCopy != source && c.rackPatternForClip(sceneCopy) >= 0 && d.clip(2, 1).notes().notes.size() == 1
        && d.clip(2, 1).notes().notes[0].pitch == 66 && c.undo() && c.redo(),
            "scene copies get independent rack sources, with undo and redo");
    require(alien::command::CommandEngine(c).execute(alien::command::MakeSongClipUnique{region}).changed && d.timeline.find(region)->rackClip != source && c.undo()
        && d.timeline.find(region)->rackClip == source, "Song Make unique forks the composite source in one undo step");
    const auto data = alien::toProjectData(d);
    const auto json = alien::serializeSessionProject(data);
    alien::SessionProjectData parsed; juce::String error;
    require(data.valid() && !json.isEmpty() && alien::parseSessionProject(json, parsed, error), "format 26 rack bindings round trip");
    require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 26, "rack bindings use format 26 or later");
    const auto reopened = alien::fromProjectData(parsed);
    const auto reopenedSource = reopened.clip(0, 0).rackClip;
    require(reopenedSource != 0 && reopened.clip(0, 2).rackClip == reopenedSource
        && reopened.timeline.regions[0].rackClip == reopenedSource && reopened.clip(1, 3).rackClip != reopenedSource
        && reopened.rackMatchesLibrary() && alien::toProjectData(reopened).valid(), "saved references rebind together; copies stay independent");
    require(reopened.channelRack.lanes == data.channelRack.lanes && reopened.channelRack.pattern(0).steps[0][100].ratchet == 3
        && reopened.channelRack.pattern(0).notes[1]->notes.size() == 2, "lane identities, dormant steps and full note rows survive");
    const auto beforeDamage = alien::serializeSessionProject(parsed);
    const auto damage = [&](const auto& edit, const char* message) {
        auto broken = juce::JSON::parse(json); edit(broken);
        require(!alien::parseSessionProject(juce::JSON::toString(broken), parsed, error)
            && alien::serializeSessionProject(parsed) == beforeDamage, message);
    };
    damage([](juce::var& v) { v.getProperty("scenes", {})[0][0].getDynamicObject()->setProperty("rackClip", "ffffffffffffffff"); }, "missing rack source refused atomically");
    damage([](juce::var& v) { v.getProperty("channelRack", {}).getProperty("patterns", {})[1].getDynamicObject()->setProperty("clip",
        v.getProperty("channelRack", {}).getProperty("patterns", {})[0].getProperty("clip", {})); }, "duplicate rack clip ids refused");
    damage([](juce::var& v) { v.getProperty("channelRack", {}).getProperty("channels", {})[0].getDynamicObject()->setProperty("lane", "0000000000000000"); }, "zero lane ids refused");
    damage([](juce::var& v) { v.getProperty("timeline", {}).getProperty("regions", {})[0].getDynamicObject()->setProperty("rackClip",
        v.getProperty("channelRack", {}).getProperty("patterns", {})[1].getProperty("clip", {})); }, "mismatched Song source cache refused");
    damage([](juce::var& v) { v.getDynamicObject()->setProperty("version", 25); }, "bindings hidden in an older format refused");
    auto legacy = juce::JSON::parse(json); legacy.getDynamicObject()->setProperty("version", 25);
    for (auto& scene : *legacy.getProperty("scenes", {}).getArray()) for (auto& cell : *scene.getArray()) cell.getDynamicObject()->removeProperty("rackClip");
    for (auto& r : *legacy.getProperty("timeline", {}).getProperty("regions", {}).getArray()) r.getDynamicObject()->removeProperty("rackClip");
    require(alien::parseSessionProject(juce::JSON::toString(legacy), parsed, error)
        && alien::fromProjectData(parsed).rackMatchesLibrary(), "format 25 migrates independent legacy bank slots and Song placements");
    c.newProject(); require(!c.canPasteLinked() && !c.hasCopiedCell(), "clipboard ids cannot alias a new document's sources");
    std::puts("PASS: saved rack bindings, linked/independent uses, migration and strict validation (format 26)");
}

static void universalTrackIdentityTests() {
    using alien::TrackRole;
    ToneEngine engine;
    alien::ProjectController c(engine);
    const auto& d = c.document();
    const auto session = d.trackId(TrackRole::session, 1), rack = d.trackId(TrackRole::rack, 0);
    const auto master = d.trackId(TrackRole::master), ret = d.trackId(TrackRole::returnTrack, 0);
    require(session && rack && master && ret && session != rack && rack != master && master != ret,
            "one registry supplies distinct typed identities for every document stage");
    auto channel = d.channelRack.channels[0]; channel.output = 1;
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::SetRackChannelOutput{0, channel.output}}, "Route").changed, "route rack stage through existing Session fader");
    c.commit("Initial routes");
    require(c.moveTrack(1, 1), "reorder Session track"); c.commit("Move identity");
    require(d.trackId(TrackRole::session, 2) == session && d.trackSlot(session, TrackRole::session) == 2
            && d.channelRack.channels[0].output == 2, "track identity and rack output follow Session reorder");
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::MoveRackChannel{0, (0) + (1)}}, "Move rack").changed, "reorder rack row");
    require(d.trackId(TrackRole::rack, 1) == rack, "rack device identity follows its stable lane");
    require(rack_cmd::CommandEngine(c).batch({rack_cmd::DuplicateRackChannel{1}}, "Duplicate rack").changed, "duplicate rack channel");
    const auto copy = d.trackId(TrackRole::rack, 2);
    require(copy && copy != rack, "duplicate rack stage gets its own identity without copying ownership");
    const int bus = c.addBus("Group"); require(bus >= 0, "add universal bus stage");
    const auto busId = d.trackId(TrackRole::bus, bus);
    require(c.setTrackOutput(2, bus), "route Session stage through group"); c.commit("Route group");
    alien::test::setNotes(c, 2, 0, patternWith(64));
    require(alien::test::placeSongClip(c,2, 0, 0), "Song region retains its universal track owner");
    c.commit("Prepare identity fixture");
    const auto json = alien::serializeSessionProject(alien::toProjectData(d));
    alien::SessionProjectData parsed; juce::String error;
    require(json.isNotEmpty() && alien::parseSessionProject(json, parsed, error), "format 29 saves and parses shared track registry");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.trackId(TrackRole::session, 2) == session && reopened.trackId(TrackRole::rack, 1) == rack
        && reopened.trackId(TrackRole::rack, 2) == copy && reopened.trackId(TrackRole::bus, bus) == busId
        && reopened.trackId(TrackRole::master) == master && reopened.trackId(TrackRole::returnTrack, 0) == ret,
        "save/reopen preserves identities for all stage roles");
    require(reopened.channelRack.channels[1] == d.channelRack.channels[1] && reopened.tracks[2].settings.output == bus
        && reopened.rackMatchesLibrary(), "identity adapters preserve devices, both faders, routes and rack content");
    const auto before = alien::serializeSessionProject(parsed);
    const auto damage = [&](auto mutate, const char* message) {
        auto value = juce::JSON::parse(json); mutate(value);
        const bool accepted = alien::parseSessionProject(juce::JSON::toString(value), parsed, error);
        if (accepted) std::cerr << "Unexpected accepted fixture " << message << ": "
            << juce::JSON::toString(value.getProperty("trackReferences", {}), true) << '\n';
        require(!accepted && alien::serializeSessionProject(parsed) == before, message);
    };
    damage([](auto& v) { auto& entries = *v.getProperty("trackRegistry", {}).getProperty("entries", {}).getArray();
        entries[1].getDynamicObject()->setProperty("id", entries[0].getProperty("id", {})); }, "duplicate TrackIds fail atomically");
    damage([](auto& v) { v.getDynamicObject()->removeProperty("trackRegistry"); }, "format 29 requires registry");
    damage([](auto& v) { v.getProperty("trackRegistry", {}).getDynamicObject()->setProperty("next", "0000000000000001"); }, "allocator cannot alias existing identities");
    damage([](auto& v) { v.getProperty("trackRegistry", {}).getProperty("entries", {})[0].getDynamicObject()->setProperty("id", "0000000000000000"); }, "zero identity refused");
    damage([](auto& v) { auto refs = v.getProperty("trackReferences", {}); auto outputs = refs.getProperty("rackOutputs", {});
        outputs.getArray()->set(1, juce::var("000000000000dead")); refs.getDynamicObject()->setProperty("rackOutputs", outputs); }, "unknown saved route identity refused");
    damage([](auto& v) { v.getProperty("channelRack", {}).getProperty("channels", {})[1].getDynamicObject()->setProperty("output", 0); }, "route cache cannot redirect a persistent reference");
    damage([](auto& v) { v.getProperty("trackRegistry", {}).getProperty("entries", {})[0].getDynamicObject()->setProperty("role", 4); }, "wrong role or missing owner refused");
    auto legacy = juce::JSON::parse(json); legacy.getDynamicObject()->setProperty("version", 28);
    legacy.getDynamicObject()->removeProperty("trackRegistry"); legacy.getDynamicObject()->removeProperty("trackReferences");
    require(alien::parseSessionProject(juce::JSON::toString(legacy), parsed, error), "format 28 migrates to one registry");
    const auto migrated = alien::fromProjectData(parsed);
    const auto migratedJson = alien::serializeSessionProject(alien::toProjectData(migrated));
    require(alien::parseSessionProject(migratedJson, parsed, error)
        && alien::fromProjectData(parsed).trackId(TrackRole::rack, 1) == migrated.trackId(TrackRole::rack, 1),
        "legacy identities are allocated once and retained on next save");
    require(c.deleteTrack(2), "delete routed identity"); c.commit("Delete identity");
    require(d.trackSlot(session, TrackRole::session) == -1 && d.channelRack.channels[1].output == -1,
        "deleted track is retired and legacy rack route falls back to master");
    require(c.undo() && d.trackId(TrackRole::session, 2) == session && d.channelRack.channels[1].output == 2,
        "undo restores exact identity and output binding");
    require(c.redo() && d.trackSlot(session, TrackRole::session) == -1, "redo retires identity");
    require(c.addTrack() && d.trackId(TrackRole::session, d.trackCount() - 1) != session, "new track cannot inherit deleted identity");
    c.commit("Add new identity"); const auto issued = d.trackId(TrackRole::session, d.trackCount() - 1);
    require(c.undo() && c.addTrack() && d.trackId(TrackRole::session, d.trackCount() - 1) != issued,
        "branching after undo never reissues an identity");
    require(c.deleteReturn(0) && c.addReturn() == 0 && d.trackId(TrackRole::returnTrack, 0) != ret,
        "a reused return slot has a fresh identity");
    require(c.deleteBus(bus) && c.addBus() == bus && d.trackId(TrackRole::bus, bus) != busId,
        "a reused bus slot has a fresh identity");
    auto invalid = parsed;
    invalid.channelRack.channels[0].output = alien::maxSessionTracks - 1;
    require(alien::serializeSessionProject(invalid).isEmpty(), "a rack output cannot name an absent Session owner");
    invalid = parsed;
    invalid.channelRack.channelCount = std::numeric_limits<int>::max();
    require(alien::serializeSessionProject(invalid).isEmpty(), "invalid in-memory capacity is refused before building owner adapters");
    alien::TrackRegistry registry;
    require(!registry.synchronize({{TrackRole::master, 1}, {TrackRole::master, 1}}) && registry.entries().empty(),
        "duplicate owner adapter fails without partial mutation");
    require(registry.restore({{alien::TrackId{1}, {TrackRole::master, 1}}}, std::numeric_limits<std::uint64_t>::max()), "exhausted allocator fixture");
    require(!registry.synchronize({{TrackRole::master, 1}, {TrackRole::session, 1}}) && registry.entries().size() == 1,
        "identity exhaustion refuses a new owner atomically");
    std::puts("PASS: persistent universal track identities, migration, references and undo lifecycle");
}

static void browserImportTests() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienBrowserImport", "", false);
    require(root.createDirectory().wasOk(), "browser import directory");
    alien::SessionAudioClip clip; clip.sampleRate = 8000; clip.channels = 1; clip.frames = 8000; clip.left.assign(clip.frames, .2f); clip.buildWaveform();
    std::atomic<bool> cancel{false}; juce::String error; const auto wav = root.getChildFile("sample.wav");
    require(alien::writeClipWav(wav, clip, cancel, error), "browser import fixture");
    ToneEngine engine; alien::ProjectController c(engine); c.pushDocumentToEngine();
    auto wait = [&] { for (int i = 0; i < 400 && c.isBusy(); ++i) pump(10); require(!c.isBusy(), "browser import completes"); };
    alien::test::setNotes(c, 0, 0, patternWith(62), "Fixture");
    const auto before = c.undoLabel(); alien::command::importSampleToCell(c, wav, 0, 0); require(!c.isBusy() && c.undoLabel() == before && !c.document().clip(0, 0).isAudioClip(), "browser refuses occupied Session destination");
    alien::command::importSampleToCell(c, wav, 0, 1); require(c.isBusy(), "browser decode runs asynchronously"); wait();
    require(c.document().clip(0, 1).isAudioClip(), "browser imports into empty cell");
    c.undo(); require(!c.document().cellClip(0, 1), "one undo removes Session import"); c.redo();
    alien::command::importSampleToSong(c, wav, 0, 3840); wait();
    require(c.timeline().regions.size() == 1 && c.timeline().regions[0].start == 3840 && c.timeline().regions[0].source != 0 && c.timeline().regions[0].source != 1, "Song import uses independent empty source and requested cursor");
    c.undo(); require(c.timeline().regions.empty() && c.document().clip(0, 1).isAudioClip(), "one undo removes only Song import");
    const auto label = c.undoLabel(); alien::command::importSampleToCell(c, root.getChildFile("missing.wav"), 1, 1); wait(); require(c.undoLabel() == label, "failed decode has no history changes");
    require(root.deleteRecursively(), "remove import fixtures");
}

static void chorusHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("chorus"); require(effect != nullptr, "chorus available");
    const auto stateFor = [&](float depth) {
        auto* parameter = effect->parameters.getParameter(alien::stock::chorus::depth); parameter->setValueNotifyingHost(depth);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[8]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto depthOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "chorus state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getRawParameterValue(alien::stock::chorus::depth)->load();
    };
    controller.undo(); require(std::abs(depthOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores chorus parameter state");
    controller.redo(); require(std::abs(depthOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores chorus parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "chorus project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(depthOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains chorus identity and parameters");
}

static void phaserHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("phaser"); require(effect != nullptr, "phaser available");
    const auto stateFor = [&](float depth) {
        auto* parameter = effect->parameters.getParameter(alien::stock::phaser::depth); parameter->setValueNotifyingHost(depth);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[9]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto depthOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "phaser state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getRawParameterValue(alien::stock::phaser::depth)->load();
    };
    controller.undo(); require(std::abs(depthOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores phaser parameter state");
    controller.redo(); require(std::abs(depthOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores phaser parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "phaser project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(depthOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains phaser identity and parameters");
}

static void flangerHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("flanger"); require(effect != nullptr, "flanger available");
    const auto stateFor = [&](float depth) {
        auto* parameter = effect->parameters.getParameter(alien::stock::flanger::depth); parameter->setValueNotifyingHost(depth);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[13]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto depthOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "flanger state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getRawParameterValue(alien::stock::flanger::depth)->load();
    };
    controller.undo(); require(std::abs(depthOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores flanger parameter state");
    controller.redo(); require(std::abs(depthOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores flanger parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "flanger project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(depthOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains flanger identity and parameters");
}

static void crusherHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("bitcrusher"); require(effect != nullptr, "crusher available");
    const auto stateFor = [&](float depth) {
        auto* parameter = effect->parameters.getParameter(alien::stock::crusher::mix); parameter->setValueNotifyingHost(depth);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[11]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto depthOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "crusher state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getRawParameterValue(alien::stock::crusher::mix)->load();
    };
    controller.undo(); require(std::abs(depthOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores crusher parameter state");
    controller.redo(); require(std::abs(depthOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores crusher parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "crusher project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(depthOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains crusher identity and parameters");
}

static void imagerHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("imager"); require(effect != nullptr, "imager available");
    const auto stateFor = [&](float mix) {
        auto* parameter = effect->parameters.getParameter(alien::stock::imager::mix); parameter->setValueNotifyingHost(mix);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[12]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto mixOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "imager state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getRawParameterValue(alien::stock::imager::mix)->load();
    };
    controller.undo(); require(std::abs(mixOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores imager parameter state");
    controller.redo(); require(std::abs(mixOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores imager parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "imager project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(mixOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains imager identity and parameters");
}

static void convolutionHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("convolution"); require(effect != nullptr, "convolution available");
    const auto stateFor = [&](float mix) {
        auto* parameter = effect->parameters.getParameter(alien::stock::convolution::mix); parameter->setValueNotifyingHost(mix);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[16]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto mixOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "convolution state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getRawParameterValue(alien::stock::convolution::mix)->load();
    };
    controller.undo(); require(std::abs(mixOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores convolution parameter state");
    controller.redo(); require(std::abs(mixOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores convolution parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "convolution project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(mixOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains convolution identity and parameters");
}

static void multibandHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("multiband"); require(effect != nullptr, "multiband available");
    const auto stateFor = [&](float mix) {
        auto* parameter = effect->parameters.getParameter(alien::stock::multiband::mix); parameter->setValueNotifyingHost(mix);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[15]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto mixOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "multiband state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getRawParameterValue(alien::stock::multiband::mix)->load();
    };
    controller.undo(); require(std::abs(mixOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores multiband parameter state");
    controller.redo(); require(std::abs(mixOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores multiband parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "multiband project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(mixOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains multiband identity and parameters");
}

static void deesserHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("deesser"); require(effect != nullptr, "deesser available");
    const auto stateFor = [&](float mix) {
        auto* parameter = effect->parameters.getParameter(alien::stock::deesser::mix); parameter->setValueNotifyingHost(mix);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[14]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto mixOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "deesser state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getRawParameterValue(alien::stock::deesser::mix)->load();
    };
    controller.undo(); require(std::abs(mixOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores deesser parameter state");
    controller.redo(); require(std::abs(mixOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores deesser parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "deesser project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(mixOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains deesser identity and parameters");
}

static void transientHistoryTests() {
    ToneEngine engine; alien::ProjectController controller(engine);
    auto effect = alien::stock::create("transient"); require(effect != nullptr, "transient available");
    const auto stateFor = [&](float normalisedAttack) {
        auto* parameter = effect->parameters.getParameter(alien::stock::transient::attack); parameter->setValueNotifyingHost(normalisedAttack);
        juce::MemoryBlock data; effect->getStateInformation(data); return data.toBase64Encoding();
    };
    std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(controller.document().trackCount())); alien::PluginRackState master;
    alien::PluginState state(alien::stock::describe(alien::stock::catalog[10]).createXml()->toString(), stateFor(.25f));
    racks[0].effects = {state}; controller.setPluginRacks(racks, master);
    racks[0].effects[0].stateBase64 = stateFor(.8f); controller.setPluginRacks(racks, master);
    const auto attackOf = [&](const alien::PluginState& saved) {
        juce::MemoryBlock data; require(data.fromBase64Encoding(saved.stateBase64), "transient state base64"); effect->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        return effect->parameters.getParameter(alien::stock::transient::attack)->getValue();
    };
    controller.undo(); require(std::abs(attackOf(controller.document().tracks[0].plugins.effects[0]) - .25f) < 1e-6, "Undo restores transient parameter state");
    controller.redo(); require(std::abs(attackOf(controller.document().tracks[0].plugins.effects[0]) - .8f) < 1e-6, "Redo restores transient parameter state");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(controller.document())), parsed, error), "transient project serializes and parses");
    const auto reopened = alien::fromProjectData(parsed);
    require(reopened.tracks[0].plugins.effects[0].instanceId == state.instanceId && std::abs(attackOf(reopened.tracks[0].plugins.effects[0]) - .8f) < 1e-6, "save/reopen retains transient identity and parameters");
}

#include "AudioImportPlanTests.h"
#include "ProjectScaleTests.h"
#include "DrumSliceControllerTests.h"
#include "ProjectPreviewChecks.h"
#include "HistoryChecks.h"
#include "FileNamingChecks.h"
#include "DrumTransientControllerTests.h"
#include "DrumKitTests.h"
#include "EuclideanEditorTests.h"
#include "SeedMelodyEditorTests.h"
#include "BassLineEditorTests.h"
#include "PatternSuggestEditorTests.h"
#include "AssistantPanelTests.h"
#include "AssistantSketchTests.h"
#include "SessionPlayersPanelTests.h"
#include "GenreTemplatesTests.h"
#include "LegatoEditorTests.h"
#include "FlamEditorTests.h"
#include "RecombineEditorTests.h"
#include "ShapeMelodyEditorTests.h"
#include "ConnectEditorTests.h"
#include "TimeWarpEditorTests.h"
#include "VelocityRampEditorTests.h"
#include "PitchMirrorEditorTests.h"
#include "DoubleEditorTests.h"
#include "StretchEditorTests.h"
#include "InKeyEditorTests.h"
#include "ScoringControllerTests.h"


int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    projectPreviewChecks();
    historyChecks();
    fileNamingChecks();
    euclideanEditorTests();
    seedMelodyEditorTests();
    bassLineEditorTests(); patternSuggestEditorTests(); assistantPanelTests(); assistantSketchTests(); sessionplayertests::all(); genretemplatetests::all();
    legatoEditorTests();
    flamEditorTests();
    recombineEditorTests();
    shapeMelodyEditorTests();
    connectEditorTests();
    timeWarpEditorTests();
    velocityRampEditorTests();
    pitchMirrorEditorTests();
    doubleEditorTests();
    stretchEditorTests();
    inKeyEditorTests();
    scoringControllerTests();
    drumTransientControllerTests();
    drumSliceBoundaryTests();
    drumSliceControllerTests();
    drumKitTests();
    projectScaleTests();
    audioImportPlanChecks();
    transientHistoryTests();
    convolutionHistoryTests();
    multibandHistoryTests();
    deesserHistoryTests();
    imagerHistoryTests();
    crusherHistoryTests();
    flangerHistoryTests();
    phaserHistoryTests();
    chorusHistoryTests();
    browserImportTests();
    universalTrackIdentityTests();
    automationUndoTests();
    parameterAutomationUndoTests();
    masterVolumeTests();
    mediaIndexTests();
    missingAudioTests(); parkedPlaylistAudioTests();
    versionHistoryTests();
    pluginVersionTests();
    backupTests();
    sharedSnapshotTests();
    recentProjectsAndTemplatesTests();
    stereoSplitTests();
    timelineIntegrationTests();
    arrangementPublishTests();
    tempoMapControllerTests();
    clipLibraryOwnershipTests();
    linkedClipTests();
    placementUniqueTests();
    placementClipTests();
    placementClipFileTests();
    rackLibraryTests();
    savedRackBindingTests();
    structureTests();
    fileFormatTests();
    undoTests();
    saveAndAutosaveTests();
    recoveryAndPortableRegressionTests();
    return 0;
}
