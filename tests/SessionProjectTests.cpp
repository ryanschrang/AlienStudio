#include "SessionProject.h"
#include "PortableProject.h"
#include "SharedProjectSnapshot.h"
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <utility>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

static void portableProjectTests() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienPortableTest", "", false);
    const auto originals = root.getChildFile("originals");
    const auto projectDir = root.getChildFile("project");
    require(originals.createDirectory().wasOk() && projectDir.createDirectory().wasOk(), "create test directories");
    const auto first = originals.getChildFile("first/kick.wav"), second = originals.getChildFile("second/kick.wav");
    require(first.getParentDirectory().createDirectory().wasOk()
        && second.getParentDirectory().createDirectory().wasOk(), "create duplicate basename directories");
    require(first.replaceWithText("first audio bytes") && second.replaceWithText("second audio bytes"), "create source assets");
    alien::SessionProjectData source, saved;
    source.clips[0][0].audioFilePath = first.getFullPathName();
    source.clips[0][1].audioFilePath = second.getFullPathName();
    source.clips[1][0].audioFilePath = first.getFullPathName();
    source.drumPaths[0][0] = first.getFullPathName();
    source.drumSlices[0][0] = {1, 3};
    alien::timeline::Region archived; archived.row = 0; archived.source = 0;
    require(source.timeline.recordTake(archived), "portable fixture has original take");
    source.timeline.regions.clear(); // The original is not part of the active comp.
    source.clips[2][0].audioFilePath=first.getFullPathName();
    require(source.timeline.place(archived),"portable frozen original");
    source.timeline.freezeBaseLengthBars=source.timeline.lengthBars;
    require(source.timeline.freezeTrack(0,2,4000,2.0),"portable freeze cache");
    source.trackSettings[0].freezeScene=2;


    juce::String error;
    const auto target = projectDir.getChildFile("Song.alienstudio");
    require(alien::writeSessionProjectFile(target, source, true, saved, error), "collect portable project");
    require(!juce::File::isAbsolutePath(saved.clips[0][0].audioFilePath)
        && saved.clips[0][0].audioFilePath == saved.clips[1][0].audioFilePath
        && saved.clips[0][0].audioFilePath != saved.clips[0][1].audioFilePath,
        "relative media paths deduplicate reused sources and preserve duplicate basenames");
    require(saved.drumPaths[0][0] == saved.clips[0][0].audioFilePath, "kit samples collected and deduplicated with clips");
    require(saved.drumSlices[0][0] == source.drumSlices[0][0], "portable collection preserves slice boundaries");
    const auto priorJson = target.loadFileAsString();
    source.clips[1][1].audioFilePath = originals.getChildFile("missing.wav").getFullPathName();
    require(!alien::writeSessionProjectFile(target, source, true, saved, error)
        && target.loadFileAsString() == priorJson, "failed collection leaves existing project intact");
    require(projectDir.findChildFiles(juce::File::findDirectories, false).size() == 1,
        "failed collection cleans only its newly created media folder");
    require(originals.deleteRecursively(), "remove all original audio");
    const auto moved = root.getChildFile("moved");
    require(projectDir.moveFileTo(moved), "move whole project folder");
    const auto movedTarget = moved.getChildFile("Song.alienstudio");
    alien::SessionProjectData loaded;
    require(alien::parseSessionProject(movedTarget.loadFileAsString(), loaded, error), "open moved portable project");
    require(loaded.trackSettings[0].freezeScene==2 && loaded.timeline.frozenOriginals.size()==1
        && alien::resolveProjectAudio(movedTarget,loaded.clips[2][0].audioFilePath).existsAsFile(),"portable move retains frozen cache and original arrangement");

    require(alien::resolveProjectAudio(movedTarget, loaded.clips[0][0].audioFilePath).loadFileAsString() == "first audio bytes"
        && alien::resolveProjectAudio(movedTarget, loaded.clips[0][1].audioFilePath).loadFileAsString() == "second audio bytes",
        "moved project resolves exact audio without original files");
    // The application stores resolved absolute paths in memory; a normal Save
    // must convert owned media back to relative paths to retain portability.
    for (auto& scene : loaded.clips) for (auto& clip : scene)
        if (clip.audioFilePath.isNotEmpty()) clip.audioFilePath = alien::resolveProjectAudio(movedTarget, clip.audioFilePath).getFullPathName();
    for (auto& kit : loaded.drumPaths) for (auto& path : kit)
        if (path.isNotEmpty()) path = alien::resolveProjectAudio(movedTarget, path).getFullPathName();
    require(alien::writeSessionProjectFile(movedTarget, loaded, false, saved, error)
        && !juce::File::isAbsolutePath(saved.clips[0][0].audioFilePath), "normal save retains portable references");
    require(alien::resolveProjectAudio(movedTarget, "../outside.wav") == juce::File{}, "reject escaping relative reference");
    const auto shared = root.getChildFile("shared");
    require(shared.createDirectory().wasOk(), "create a shared folder fixture");
    const auto snapshot = alien::project_sharing::publish(shared, "Song", loaded, error);
    const auto secondSnapshot = alien::project_sharing::publish(shared, "Song", loaded, error);
    require(alien::project_sharing::isSnapshotFile(snapshot) && snapshot.existsAsFile()
            && secondSnapshot.existsAsFile() && snapshot != secondSnapshot, "published snapshots are distinct");
    auto sharedData = std::make_unique<alien::SessionProjectData>();
    require(alien::parseSessionProject(snapshot.loadFileAsString(), *sharedData, error)
            && alien::project_sharing::mediaAvailable(snapshot, *sharedData), "snapshot is self-contained");
    const auto media = alien::resolveProjectAudio(snapshot, sharedData->clips[0][0].audioFilePath);
    require(media.loadFileAsString() == "first audio bytes" && media.deleteFile()
            && !alien::project_sharing::mediaAvailable(snapshot, *sharedData), "incomplete sync refuses the snapshot");
    sharedData->clips[0][0].audioFilePath = movedTarget.getFullPathName();
    require(!alien::project_sharing::mediaAvailable(snapshot, *sharedData), "shared snapshots cannot reference external audio");
    loaded.clips[0][0].audioFilePath = moved.getChildFile("unavailable.wav").getFullPathName();
    require(alien::project_sharing::publish(shared, "Song", loaded, error) == juce::File{}
            && shared.findChildFiles(juce::File::findDirectories, false).size() == 2,
            "failed publication leaves existing snapshots and removes its staging folder");
    require(root.deleteRecursively(), "remove owned test directory");
}

// Sampler-style plugins can legitimately save many megabytes of state. Anything
// that saves must reopen, so the per-plugin cap and the whole-file cap are
// checked together.
static void pluginStateLimitTests() {
    const juce::String description = "<PLUGIN name=\"Big Sampler\" format=\"VST3\" uniqueId=\"1\"/>";
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienPluginLimitTest", "", false);
    require(root.createDirectory().wasOk(), "create plugin limit directory");
    const auto target = root.getChildFile("Song.alienstudio");
    juce::String error;
    alien::SessionProjectData saved;

    // 8 Mi characters (6 MiB of state) exceeded the old 4 Mi limit and must now round-trip.
    const auto big = juce::String::repeatedString("QUJD", 2 * 1024 * 1024);
    alien::SessionProjectData source;
    source.plugins[0].instrument = {description, big, false};
    require(source.valid(), "multi-megabyte plugin state is accepted");
    require(alien::writeSessionProjectFile(target, source, false, saved, error), "save multi-megabyte plugin state");
    alien::SessionProjectData loaded;
    require(alien::parseSessionProject(target.loadFileAsString(), loaded, error)
        && loaded.plugins[0].instrument.stateBase64 == big, "multi-megabyte plugin state reopens intact");

    // One character over the per-plugin cap is rejected and the culprit is named.
    alien::PluginRackState rack;
    rack.effects.push_back({description, juce::String::repeatedString("A", alien::maxPluginStateChars + 1), false});
    require(!rack.valid() && alien::oversizedPluginName(rack) == "Big Sampler", "oversized plugin state is named");
    require(alien::oversizedPluginName(source.plugins[0]).isEmpty(), "in-limit plugin is not blamed");
    // The stock Looper saves its loops, so it has a higher cap of its own.
    const juce::String looperXml = "<PLUGIN name=\"Alien Looper\" format=\"AlienStock\" file=\"looper\"/>";
    alien::PluginRackState loops;
    loops.effects.push_back({looperXml, juce::String::repeatedString("A", alien::maxPluginStateChars + 1), false});
    require(loops.valid() && alien::oversizedPluginName(loops).isEmpty(), "a looper may save more than other plugins");
    loops.effects[0].stateBase64 = juce::String::repeatedString("A", alien::maxLooperStateChars + 1);
    require(!loops.valid() && alien::oversizedPluginName(loops) == "Alien Looper", "but not without limit");
    require(alien::maxStateCharsFor(description) == alien::maxPluginStateChars, "other plugins keep the usual cap");

    alien::SessionProjectData tooBig;
    tooBig.plugins[0] = rack;
    require(!tooBig.valid() && !alien::writeSessionProjectFile(target, tooBig, false, saved, error),
        "plugin state over the cap is refused");

    // Individually legal states can still add up to a file this version could not reopen.
    // Saving must refuse rather than write an unopenable project, and keep the old file.
    const auto before = target.loadFileAsString();
    const auto chunk = juce::String::repeatedString("A", 22 * 1024 * 1024);
    alien::SessionProjectData huge;
    for (int i = 0; i < 6; ++i) huge.plugins[0].effects.push_back({description, chunk, false});
    require(huge.valid(), "each state fits the per-plugin cap");
    error.clear();
    require(!alien::writeSessionProjectFile(target, huge, false, saved, error) && error.contains("128 MiB"),
        "a save larger than the open limit is refused with an explanation");
    require(target.loadFileAsString() == before, "refused save leaves the existing project untouched");
    require(root.deleteRecursively(), "remove plugin limit directory");
}

// PARITY-32 (format 163): a parked playlist keeps an audio clip's file, loop and pitch; loop or pitch without audio is refused.
static void parkedAudioTests() {
    alien::SessionProjectData source(2, 2), loaded;
    alien::SessionPlaylistData active{1, "A", true, {}}, parked{1, "B", false, std::vector<alien::SessionProjectClip>(2)};
    parked.column[1].audioFilePath = "C:/songs/take.wav";
    parked.column[1].audioLoop = true;
    parked.column[1].audioPitch = {3, -20};
    parked.column[1].link = 9;
    source.sessionPlaylists = {active, parked};
    juce::String error;
    const auto text = alien::serializeSessionProject(source);
    require(source.valid() && alien::parseSessionProject(text, loaded, error), "parked audio saves and opens");
    const auto& clip = loaded.sessionPlaylists[1].column[1];
    require(clip.audioFilePath == "C:/songs/take.wav" && clip.audioLoop && clip.audioPitch == source.sessionPlaylists[1].column[1].audioPitch
        && alien::serializeSessionProject(loaded) == text, "with its file, loop and pitch");
    // A format 162 project with MIDI playlists and an audio clip in the grid opens with the same content.
    auto before = source;
    auto notes = std::make_shared<alien::PianoRollPattern>();
    require(notes->add(64, 2.0, 1.5) != 0, "a note");
    before.sessionPlaylists[1].column[1] = {};
    before.sessionPlaylists[1].column[1].pattern = *notes;
    before.sessionPlaylists[1].column[1].link = 9;
    before.clips[0][0].audioFilePath = "C:/songs/grid.wav";
    before.clips[0][0].audioLoop = true;
    const auto current = alien::serializeSessionProject(before);
    auto older = juce::JSON::parse(current);
    older.getDynamicObject()->setProperty("version", 162);
    require(alien::parseSessionProject(juce::JSON::toString(older), loaded, error) && alien::serializeSessionProject(loaded) == current,
        "a format 162 project opens unchanged");
    auto bad = source; bad.sessionPlaylists[1].column[1].audioFilePath.clear();
    require(!bad.valid(), "a loop or pitch without audio is refused");
    bad = source; bad.sessionPlaylists[1].column[1].rackClip = 5;
    require(!bad.valid(), "a Channel Rack clip is still refused");
}

// LIVE-04 (format 162): the supported profile is 128 scenes and 4,096 notes a clip.
static void capacityLimitTests() {
    require(alien::supportedSessionScenes == 128, "the supported profile has 128 scenes");
    require(alien::PianoRollPattern::maxNotes == 4096, "a clip holds 4,096 notes");
    if constexpr (alien::maxSessionScenes >= alien::supportedSessionScenes) {
        auto source = std::make_unique<alien::SessionProjectData>(1, alien::supportedSessionScenes);
        auto big = std::make_shared<alien::PianoRollPattern>();
        for (std::size_t i = 0; i < alien::PianoRollPattern::maxNotes; ++i)
            require(big->add(static_cast<int>(i % 128), static_cast<double>(i % 64), 0.5) != 0, "the big clip fills");
        require(big->add(60, 0, 1) == 0, "note 4,097 is refused");
        source->clips[static_cast<std::size_t>(alien::supportedSessionScenes - 1)][0].pattern = *big;
        const auto text = alien::serializeSessionProject(*source);
        auto loaded = std::make_unique<alien::SessionProjectData>();
        juce::String error;
        require(alien::parseSessionProject(text, *loaded, error) && loaded->sceneCount() == alien::supportedSessionScenes, "128 scenes save and open");
        require(alien::serializeSessionProject(*loaded) == text, "and open equal");
        auto older = juce::JSON::parse(alien::serializeSessionProject(alien::SessionProjectData{}));
        older.getDynamicObject()->setProperty("version", 161);
        require(alien::parseSessionProject(juce::JSON::toString(older), *loaded, error), "a format 161 file still opens");
    }
}

// Master volume is optional in the file so older projects keep opening unchanged.
static void masterVolumeFormatTests() {
    alien::SessionProjectData source;
    juce::String error;
    require(source.masterGain == 1.0f, "default master volume is unity");
    source.masterGain = 1.75f;
    alien::SessionProjectData loaded;
    require(alien::parseSessionProject(alien::serializeSessionProject(source), loaded, error) && loaded.masterGain == 1.75f,
        "master volume round-trips");
    source.masterGain = alien::maxMasterGain;
    require(alien::parseSessionProject(alien::serializeSessionProject(source), loaded, error) && loaded.masterGain == alien::maxMasterGain,
        "the +12 dB maximum round-trips");

    auto withField = [&](const juce::var& value, bool remove) {
        alien::SessionProjectData fresh;
        auto json = juce::JSON::parse(alien::serializeSessionProject(fresh));
        if (remove) json.getDynamicObject()->removeProperty("masterGain");
        else json.getDynamicObject()->setProperty("masterGain", value);
        alien::SessionProjectData parsed; juce::String message;
        const bool ok = alien::parseSessionProject(juce::JSON::toString(json), parsed, message);
        return std::make_pair(ok, parsed.masterGain);
    };
    require(withField({}, true) == std::make_pair(true, 1.0f), "a file without master volume opens at unity");
    require(withField(2, false) == std::make_pair(true, 2.0f), "an integer master volume is accepted");
    require(!withField(-0.5, false).first && !withField(4.5, false).first, "out-of-range master volume is rejected");
    require(!withField("loud", false).first, "non-numeric master volume is rejected");
    alien::SessionProjectData invalid;
    invalid.masterGain = std::numeric_limits<float>::quiet_NaN();
    require(!invalid.valid() && alien::serializeSessionProject(invalid).isEmpty(), "a non-finite master volume is never written");
}

// Recording settings are an optional object in the file, so older projects keep opening unchanged.
static void recordingSettingsFormatTests() {
    juce::String error;
    alien::SessionProjectData source;
    require(source.recording == alien::RecordSettings{} && source.recording.countInBars == 1 && !source.recording.metronome,
        "default recording settings");
    source.recording.metronome = true; source.recording.metronomeVolume = 0.8f; source.recording.countInBars = 2;
    source.recording.latencyOffsetMs = -35; source.recording.replace = true;
    source.recording.audioLatencyOffsetMs = 25; source.recording.punch = true;
    alien::SessionProjectData loaded;
    require(alien::parseSessionProject(alien::serializeSessionProject(source), loaded, error) && loaded.recording == source.recording,
        "recording settings round-trip");

    auto withRecording = [&](const std::function<void(juce::DynamicObject&)>& edit, bool remove) {
        alien::SessionProjectData fresh;
        fresh.recording = source.recording;
        auto json = juce::JSON::parse(alien::serializeSessionProject(fresh));
        if (remove) json.getDynamicObject()->removeProperty("recording");
        else edit(*json.getDynamicObject()->getProperty("recording").getDynamicObject());
        alien::SessionProjectData parsed; juce::String message;
        const bool ok = alien::parseSessionProject(juce::JSON::toString(json), parsed, message);
        return std::make_pair(ok, parsed.recording);
    };
    const auto none = withRecording({}, true);
    require(none.first && none.second == alien::RecordSettings{}, "a file without recording settings opens with the defaults");
    require(withRecording([](juce::DynamicObject& o) { o.setProperty("countInBars", 0); }, false).first, "count-in can be switched off");
    require(withRecording([](juce::DynamicObject& o) { o.setProperty("metronomeVolume", 1); }, false).first, "an integer volume is accepted");
    for (const auto& [name, value] : std::vector<std::pair<const char*, juce::var>>{
             {"countInBars", 3}, {"countInBars", -1}, {"countInBars", 1.5}, {"countInBars", "one"},
             {"latencyOffsetMs", 101}, {"latencyOffsetMs", -101}, {"latencyOffsetMs", 2.5},
             {"metronomeVolume", 1.5}, {"metronomeVolume", -0.1}, {"metronomeVolume", "loud"},
             {"metronome", 1}, {"metronome", "yes"}, {"replace", 0}, {"replace", "no"},
             {"audioLatencyOffsetMs", 101}, {"audioLatencyOffsetMs", 2.5}, {"audioLatencyOffsetMs", "x"}, {"punch", 1}, {"punch", "on"}}) {
        require(!withRecording([&](juce::DynamicObject& o) { o.setProperty(name, value); }, false).first,
            "recording settings that are out of range or of the wrong type are rejected");
    }
    require(!withRecording([](juce::DynamicObject& o) { o.removeProperty("replace"); }, false).first, "a recording object missing a field is rejected");
    {
        const auto older = withRecording([](juce::DynamicObject& o) { o.removeProperty("audioLatencyOffsetMs"); o.removeProperty("punch"); }, false);
        require(older.first && older.second.audioLatencyOffsetMs == 0 && !older.second.punch && older.second.countInBars == 2,
            "a project saved before audio takes opens with no audio offset and no punch");
    }
    {
        alien::SessionProjectData fresh;
        auto json = juce::JSON::parse(alien::serializeSessionProject(fresh));
        json.getDynamicObject()->setProperty("recording", 5);
        alien::SessionProjectData parsed; juce::String message;
        require(!alien::parseSessionProject(juce::JSON::toString(json), parsed, message), "a recording value that is not an object is rejected");
    }
    alien::SessionProjectData invalid;
    invalid.recording.countInBars = 7;
    require(!invalid.valid() && alien::serializeSessionProject(invalid).isEmpty(), "invalid recording settings are never written");
}


// P0 WS-3 (format 67): the MIDI controller mapping table is saved only when it has mappings, and loads back.
static void controllerMappingFormatTests() {
    namespace cm = alien::controller_map;
    alien::SessionProjectData source;
    require(!alien::serializeSessionProject(source).contains("controllerMappings"), "a project with no mappings writes none");
    source.controllerMappings = {{0, 7, {cm::Kind::trackVolume, 0x1234, -1}}, {1, 24, {cm::Kind::scene, 0, 2}},
                                 {15, 127, {cm::Kind::stopAll}}, {3, 40, {cm::Kind::send, 0x55, 1}}};
    const auto json = alien::serializeSessionProject(source);
    alien::SessionProjectData loaded; juce::String error;
    require(alien::parseSessionProject(json, loaded, error) && loaded.controllerMappings == source.controllerMappings, "controller mappings round-trip");
    const auto damaged = [&](const std::function<void(juce::DynamicObject&)>& change) {
        auto root = juce::JSON::parse(json);
        change(*root.getDynamicObject());
        alien::SessionProjectData refused;
        return !alien::parseSessionProject(juce::JSON::toString(root), refused, error);
    };
    const auto first = [](juce::DynamicObject& root) { return root.getProperty("controllerMappings").getArray()->getReference(0).getDynamicObject(); };
    require(damaged([](juce::DynamicObject& root) { root.setProperty("version", 66); }), "mappings in a format 66 file are refused");
    require(damaged([&](juce::DynamicObject& root) { first(root)->setProperty("target", "fader"); }), "an unknown target is refused");
    require(damaged([&](juce::DynamicObject& root) { first(root)->setProperty("channel", 16); }), "an out-of-range channel is refused");
    require(damaged([&](juce::DynamicObject& root) { first(root)->removeProperty("track"); }), "a track target without its track is refused");
    require(damaged([&](juce::DynamicObject& root) { first(root)->setProperty("track", "not hex"); }), "a malformed track is refused");
    require(damaged([&](juce::DynamicObject& root) { first(root)->setProperty("controller", 24); first(root)->setProperty("channel", 1); }),
            "two mappings on one control are refused");
    {   // format 68: a control mapped to a track rack's macro.
        auto macros = source; macros.controllerMappings.push_back({2, 30, {cm::Kind::macro, 0x77, 6}});
        const auto macroJson = alien::serializeSessionProject(macros);
        alien::SessionProjectData back;
        require(alien::parseSessionProject(macroJson, back, error) && back.controllerMappings == macros.controllerMappings, "a macro mapping round-trips");
        auto root = juce::JSON::parse(macroJson); root.getDynamicObject()->setProperty("version", 67);
        require(!alien::parseSessionProject(juce::JSON::toString(root), back, error) && error.contains("format 68"), "a macro mapping in a format 67 file is refused");
        require(alien::parseSessionProject(json, back, error), "and a format 67 table without one still loads");
        auto badSlot = macros; badSlot.controllerMappings.back().target.slot = 8;
        require(!badSlot.valid(), "a macro past 8 is invalid");
    }
    {   // format 69: a control mapped to a plugin parameter, by instance identity and parameter ID.
        auto plugins = source; plugins.controllerMappings.push_back({4, 60, {cm::Kind::pluginParameter, 0, -1, 0xabcdef0123456789ull, "Filter Cutoff"}});
        const auto pluginJson = alien::serializeSessionProject(plugins);
        alien::SessionProjectData back;
        require(alien::parseSessionProject(pluginJson, back, error) && back.controllerMappings == plugins.controllerMappings, "a plugin parameter mapping round-trips");
        auto root = juce::JSON::parse(pluginJson); root.getDynamicObject()->setProperty("version", 68);
        require(!alien::parseSessionProject(juce::JSON::toString(root), back, error) && error.contains("format 69"), "a plugin mapping in a format 68 file is refused");
        auto noId = plugins; noId.controllerMappings.back().target.parameterId.clear();
        require(!noId.valid(), "a plugin target needs its parameter ID");
        auto onTrack = plugins; onTrack.controllerMappings.back().target.track = 0x55;
        require(!onTrack.valid(), "a plugin target takes no track");
        auto stray = source; stray.controllerMappings[0].target.instance = 0x99;
        require(!stray.valid(), "only a plugin target takes an instance");
    }
    {   // format 72: a control mapped to one Session clip, by its track's identity and its scene.
        auto clips = source; clips.controllerMappings.push_back({9, 36, {cm::Kind::clip, 0x66, 3}});
        const auto clipJson = alien::serializeSessionProject(clips);
        alien::SessionProjectData back;
        require(alien::parseSessionProject(clipJson, back, error) && back.controllerMappings == clips.controllerMappings, "a clip mapping round-trips");
        auto root = juce::JSON::parse(clipJson); root.getDynamicObject()->setProperty("version", 71);
        require(!alien::parseSessionProject(juce::JSON::toString(root), back, error) && error.contains("format 72"), "a clip mapping in a format 71 file is refused");
        auto noTrack = clips; noTrack.controllerMappings.back().target.track = 0;
        require(!noTrack.valid(), "a clip target needs its track");
        auto noScene = clips; noScene.controllerMappings.back().target.slot = -1;
        require(!noScene.valid(), "a clip target needs its scene");
        auto farScene = clips; farScene.controllerMappings.back().target.slot = alien::maxSessionScenes;
        require(!farScene.valid(), "a clip target's scene must exist in the capacity profile");
    }
    {   // format 73: a control that sends a note (a pad), beside the CC of the same number.
        auto notes = source;
        cm::Mapping pad{9, 36, {cm::Kind::clip, 0x66, 3}};
        pad.source = cm::Source::note;
        notes.controllerMappings.push_back(pad);
        notes.controllerMappings.push_back({9, 36, {cm::Kind::play}});
        const auto noteJson = alien::serializeSessionProject(notes);
        alien::SessionProjectData back;
        require(alien::parseSessionProject(noteJson, back, error) && back.controllerMappings == notes.controllerMappings, "a note mapping round-trips beside the CC of its number");
        require(!json.contains("\"source\"") && noteJson.contains("\"source\""), "only a note mapping writes a source");
        auto root = juce::JSON::parse(noteJson); root.getDynamicObject()->setProperty("version", 72);
        require(!alien::parseSessionProject(juce::JSON::toString(root), back, error) && error.contains("format 73"), "a note mapping in a format 72 file is refused");
        require(alien::parseSessionProject(json, back, error), "and a format 72 table of CCs still loads");
        auto unknown = juce::JSON::parse(noteJson);
        for (auto& item : *unknown.getDynamicObject()->getProperty("controllerMappings").getArray())
            if (item.getDynamicObject()->hasProperty("source")) item.getDynamicObject()->setProperty("source", "knob");
        require(!alien::parseSessionProject(juce::JSON::toString(unknown), back, error), "an unknown source is refused");
        auto volume = notes; volume.controllerMappings.front().source = cm::Source::note;   // the first mapping is a track's volume
        require(!volume.valid() && alien::serializeSessionProject(volume).isEmpty(), "a note on a continuous target is invalid and never written");
        auto loaded = juce::JSON::parse(json);
        loaded.getDynamicObject()->getProperty("controllerMappings").getArray()->getReference(0).getDynamicObject()->setProperty("source", "note");
        require(!alien::parseSessionProject(juce::JSON::toString(loaded), back, error), "a file giving a note to a volume is refused");
    }
    {
        auto scaled = source;
        scaled.controllerMappings.push_back({4, 12, {cm::Kind::pluginParameter, 0, -1, 0x42, "gain"}, cm::Source::cc,
                                             {cm::ControlMode::absolute14, 0.15, 0.85, true}});
        const auto scaledJson = alien::serializeSessionProject(scaled);
        alien::SessionProjectData back;
        require(alien::parseSessionProject(scaledJson, back, error) && back.controllerMappings == scaled.controllerMappings,
                "format 75 round-trips custom MIDI control options");
        auto root = juce::JSON::parse(scaledJson);
        root.getDynamicObject()->setProperty("version", 74);
        require(!alien::parseSessionProject(juce::JSON::toString(root), back, error) && error.contains("format 75"),
                "format 74 refuses custom options");
        root.getDynamicObject()->setProperty("version", 75);
        const auto* items = root.getDynamicObject()->getProperty("controllerMappings").getArray();
        items->getLast().getDynamicObject()->getProperty("options").getDynamicObject()->setProperty("min", 0.95);
        require(!alien::parseSessionProject(juce::JSON::toString(root), back, error),
                "reversed endpoints are rejected on load");
    }
    {
        auto advanced = source;
        advanced.controllerMappings[0].options = {cm::ControlMode::absolute14, 0.1, 0.9, true, true};
        const auto json = alien::serializeSessionProject(advanced);
        require(alien::parseSessionProject(json, loaded, error) && loaded.controllerMappings == advanced.controllerMappings,
                "format 98 round-trips advanced track controls and pickup");
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 97);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && error.contains("format 98"),
                "the previous format cannot claim to contain the new control settings");
    }
    auto invalid = source; invalid.controllerMappings.push_back({0, 8, {cm::Kind::play, 7, -1}});
    require(!invalid.valid() && alien::serializeSessionProject(invalid).isEmpty(), "an invalid table is never written");
}

static void automationFormatTests() {
    alien::SessionProjectData source;
    source.timeline.automationLanes = {
        {1, alien::automation::Parameter::volume, true, {{0, 0.25f}, {960, 1.0f}}},
        {2, alien::automation::Parameter::pan, false, {{240, -0.5f, alien::automation::Curve::hold}}},
        {1, alien::automation::Parameter::sendA, true, {{0, 0}, {960, 1}}},
        {1, alien::automation::Parameter::sendB, false, {{0, 0.3f}}},
        {1, alien::automation::Parameter::sendC, true, {{0, 0.4f, alien::automation::Curve::hold}}},
        {1, alien::automation::Parameter::sendD, true, {{0, 0.5f}}},
        {3, alien::automation::Parameter::volume, true, {{0, 0.1f, alien::automation::Curve::exponential}, {960, 1.5f}}},   // format 63
        {3, alien::automation::Parameter::pan, true, {{0, -1.0f, alien::automation::Curve::bezier, 0.0f, 1.0f}, {480, 1.0f, alien::automation::Curve::bezier}, {960, 0.0f}}, alien::automation::WriteMode::touch}   // formats 65, 66
    };
    source.timeline.parameterLanes.push_back({{42, "cutoff"}, true, {{0, 0.5f, alien::automation::Curve::bezier, 0.25f, 0.75f}, {960, 1.0f}}, alien::automation::WriteMode::write});
    source.timeline.parameterLanes.push_back({{43, "armed"}, true, {}, alien::automation::WriteMode::latch});   // armed with no points yet
    source.timeline.macroLanes.push_back({7, 2, true, {{0, 0.0f, alien::automation::Curve::exponential}, {960, 1.0f}}});
    const auto json = alien::serializeSessionProject(source);
    alien::SessionProjectData loaded; juce::String error;
    require(alien::parseSessionProject(json, loaded, error)
        && loaded.timeline.automationLanes == source.timeline.automationLanes && loaded.timeline.macroLanes == source.timeline.macroLanes
        && loaded.timeline.parameterLanes == source.timeline.parameterLanes,
        "automation lanes and curves round-trip, exponential and bezier ones too");
    {
        auto unknown = juce::JSON::parse(json);
        unknown.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("automation").getArray()->getReference(6)
            .getDynamicObject()->getProperty("points").getArray()->getReference(0).getDynamicObject()->setProperty("curve", 4);
        alien::SessionProjectData refused;
        require(!alien::parseSessionProject(juce::JSON::toString(unknown), refused, error), "an unknown automation curve is refused on load");
    }
    {   // format 65: handles are written only for a bezier point, and bad or misplaced ones are refused on load.
        const auto parsedJson = juce::JSON::parse(json);
        auto* lanes = parsedJson.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("automation").getArray();
        auto pointOf = [&](const juce::var& root, int lane, int point) {
            return root.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("automation").getArray()->getReference(lane)
                .getDynamicObject()->getProperty("points").getArray()->getReference(point).getDynamicObject();
        };
        require(lanes->size() == 8 && pointOf(parsedJson, 7, 0)->hasProperty("handles") && !pointOf(parsedJson, 7, 2)->hasProperty("handles")
                && !pointOf(parsedJson, 6, 0)->hasProperty("handles"), "only bezier points write handles");
        const auto refusedWith = [&](int lane, int point, const juce::var& handles) {
            auto damaged = juce::JSON::parse(json);
            pointOf(damaged, lane, point)->setProperty("handles", handles);
            alien::SessionProjectData refused;
            return !alien::parseSessionProject(juce::JSON::toString(damaged), refused, error);
        };
        require(refusedWith(7, 0, juce::Array<juce::var>{0.0, 1.5}), "a handle above 1 is refused on load");
        require(refusedWith(7, 0, juce::Array<juce::var>{0.5}), "a single handle is refused on load");
        require(refusedWith(7, 0, juce::var("0.5")), "text handles are refused on load");
        require(refusedWith(6, 0, juce::Array<juce::var>{0.0, 1.0}), "handles on an exponential point are refused on load");
    }
    {   // format 66: a lane's write mode is saved by name, only when it is not read, and an unknown one is refused.
        const auto parsedJson = juce::JSON::parse(json);
        auto* timelineObject = parsedJson.getDynamicObject()->getProperty("timeline").getDynamicObject();
        auto lane = [&](const char* key, int index) { return timelineObject->getProperty(key).getArray()->getReference(index).getDynamicObject(); };
        require(lane("automation", 7)->getProperty("mode") == juce::var("touch") && !lane("automation", 0)->hasProperty("mode")
                && lane("parameterAutomation", 0)->getProperty("mode") == juce::var("write") && lane("parameterAutomation", 1)->getProperty("mode") == juce::var("latch"),
                "only lanes that are not read write a mode");
        require(loaded.timeline.automationLanes[7].mode == alien::automation::WriteMode::touch && loaded.timeline.automationLanes[0].mode == alien::automation::WriteMode::read
                && loaded.timeline.parameterLanes[1].mode == alien::automation::WriteMode::latch && loaded.timeline.parameterLanes[1].points.empty(), "and load back");
        for (const auto& bad : {juce::var("record"), juce::var("read"), juce::var(2)}) {
            auto damaged = juce::JSON::parse(json);
            damaged.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("automation").getArray()->getReference(0)
                .getDynamicObject()->setProperty("mode", bad);
            alien::SessionProjectData refused;
            require(!alien::parseSessionProject(juce::JSON::toString(damaged), refused, error), "an unknown or unwritten lane mode is refused on load");
        }
        alien::SessionProjectData badMode = source;
        badMode.timeline.automationLanes[0].mode = static_cast<alien::automation::WriteMode>(9);
        require(!badMode.valid(), "a lane mode out of range is invalid");
    }
    const auto beforeDamage = loaded.timeline;
    auto badSend = juce::JSON::parse(json);
    auto* sendPoints = badSend.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("automation").getArray()->getReference(2).getDynamicObject()->getProperty("points").getArray();
    sendPoints->getReference(0).getDynamicObject()->setProperty("value", 1.5);
    require(!alien::parseSessionProject(juce::JSON::toString(badSend), loaded, error) && loaded.timeline == beforeDamage,
        "invalid send value rejected without replacing the loaded song");
    alien::SessionProjectData full;
    for (int r = 0; r < alien::maxReturns; ++r) full.returns[static_cast<std::size_t>(r)] = {true, alien::defaultReturnName(r), {}};   // a send lane needs its return
    for (int t = 0; t < full.trackCount(); ++t) for (int p = 0; p < alien::automation::parametersPerTrack; ++p)
        full.timeline.automationLanes.push_back({t, static_cast<alien::automation::Parameter>(p), true,
            {{0, alien::automation::stepped(static_cast<alien::automation::Parameter>(p)) ? 1.0f : 0.5f}}});   // a mute lane holds 0 or 1
    require(alien::parseSessionProject(alien::serializeSessionProject(full), loaded, error)
        && loaded.timeline.automationLanes == full.timeline.automationLanes, "every lane of every track (volume, pan and eight sends) survives save and load");
    auto legacy = juce::JSON::parse(json);
    auto* timeline = legacy.getDynamicObject()->getProperty("timeline").getDynamicObject();
    timeline->removeProperty("automation");
    require(!alien::parseSessionProject(juce::JSON::toString(legacy), loaded, error),
        "format 10 requires automation metadata");
    legacy.getDynamicObject()->setProperty("version", 9);
    require(alien::parseSessionProject(juce::JSON::toString(legacy), loaded, error)
        && loaded.timeline.automationLanes.empty(), "format 9 migrates with no automation");
    auto damaged = juce::JSON::parse(json);
    auto* lanes = damaged.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("automation").getArray();
    lanes->getReference(0).getDynamicObject()->setProperty("parameter", 99);
    require(!alien::parseSessionProject(juce::JSON::toString(damaged), loaded, error), "unknown automation targets rejected");
}

// QA-2: a number from the file must be refused, not used, when it is out of range.
static void outOfRangeNumberTests() {
    // JUCE reads -2147483648 as a 64-bit number, which the loader refuses as a wrong type, so the lowest int is one above.
    constexpr int lowest = std::numeric_limits<int>::min() + 1, highest = std::numeric_limits<int>::max();
    juce::String error;
    const auto json = alien::serializeSessionProject(alien::SessionProjectData{});
    alien::SessionProjectData loaded;
    for (const int version : {1, 2, alien::sessionProjectFormatVersion}) {
        for (const int preset : {lowest, -1, alien::presetCount, 65536, 5000000, highest}) {
            auto damaged = juce::JSON::parse(json);
            damaged.getDynamicObject()->setProperty("version", version);
            damaged.getDynamicObject()->setProperty("synthPreset", preset);
            error.clear();
            require(!alien::parseSessionProject(juce::JSON::toString(damaged), loaded, error)
                && error == "Project settings are outside the supported range.", "an out-of-range synth preset is refused");
        }
    }
    // Before format 8 the song was whole bars. A start near the largest int is refused (placing the region refused it
    // before too, so this holds the refusal, not the length check's arithmetic).
    auto song = juce::JSON::parse(json);
    song.getDynamicObject()->setProperty("version", 7);
    song.getDynamicObject()->removeProperty("timeline");
    song.getDynamicObject()->setProperty("arrangement", juce::JSON::parse(
        R"({"lengthBars":4,"regions":[{"track":0,"scene":0,"startBar":2147483647,"lengthBars":1}]})"));
    require(!alien::parseSessionProject(juce::JSON::toString(song), loaded, error)
        && error == "Overlapping or out-of-range arrangement region.", "a legacy region past the end of the song is refused");
}

// Every number in a saved project, one at a time, set to values no valid project holds. The loader may accept or refuse
// each one, but it must return, and what it accepts must be valid. Each field is tried once: array elements share a path.
static void damagedNumberSweep(const juce::String& json) {
    const auto root = juce::JSON::parse(json);
    juce::StringArray seen;
    using Set = std::function<void(const juce::var&)>;
    std::function<void(const juce::var&, const juce::String&, const Set&)> visit =
        [&](const juce::var& value, const juce::String& path, const Set& set) {
        if (auto* object = value.getDynamicObject()) {
            for (int i = 0; i < object->getProperties().size(); ++i) {
                const auto name = object->getProperties().getName(i);
                const juce::var child = object->getProperties().getValueAt(i);
                visit(child, path + "." + name.toString(), [object, name](const juce::var& v) { object->setProperty(name, v); });
            }
        } else if (auto* array = value.getArray()) {
            for (int i = 0; i < array->size(); ++i) {
                const juce::var child = array->getReference(i);
                visit(child, path + "[]", [array, i](const juce::var& v) { array->set(i, v); });
            }
        } else if ((value.isInt() || value.isInt64() || value.isDouble()) && !seen.contains(path)) {
            seen.add(path);
            for (const int extreme : {std::numeric_limits<int>::min(), -1, 0, 65536, 5000000, std::numeric_limits<int>::max()}) {
                set(extreme);
                alien::SessionProjectData loaded;
                juce::String error;
                const bool accepted = alien::parseSessionProject(juce::JSON::toString(root), loaded, error);
                require(accepted ? loaded.valid() : error.isNotEmpty(), ("damaged number mishandled: " + path).toRawUTF8());
            }
            set(value);
        }
    };
    visit(root, {}, [](const juce::var&) {});
    require(seen.size() > 20, "the damaged-number sweep reaches the project's fields");
}


static void meterFormatTests() {
    alien::SessionProjectData source;
    require(source.timeline.setMeterChange(0, 6, 8) && source.timeline.setMeterChange(4, 3, 4), "fixture time signatures");
    alien::SessionProjectData loaded; juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 20, "time signatures are written in format 20 or later");
    require(alien::parseSessionProject(json, loaded, error) && loaded.timeline.meterChanges == source.timeline.meterChanges
        && loaded.timeline.length() == source.timeline.length(), "time signatures round-trip");
    damagedNumberSweep(json);
    const auto prior = loaded.timeline;
    const auto damage = [&](const std::function<void(juce::Array<juce::var>&)>& change) {
        auto broken = juce::JSON::parse(json);
        auto* changes = broken.getProperty("timeline", {}).getDynamicObject()->getProperty("meterChanges").getArray();
        change(*changes);
        return juce::JSON::toString(broken);
    };
    require(!alien::parseSessionProject(damage([](auto& c) { c.getReference(1).getDynamicObject()->setProperty("denominator", 3); }), loaded, error)
        && loaded.timeline == prior, "an impossible meter is rejected without changing the loaded project");
    require(!alien::parseSessionProject(damage([](auto& c) { c.getReference(1).getDynamicObject()->setProperty("denominator", 0); }), loaded, error),
        "a meter that would divide by zero is rejected");
    require(!alien::parseSessionProject(damage([](auto& c) { c.swap(0, 1); }), loaded, error), "changes out of order are rejected");
    require(!alien::parseSessionProject(damage([](auto& c) { c.getReference(1).getDynamicObject()->setProperty("bar", 500); }), loaded, error),
        "a change past the end of the song is rejected");
    require(!alien::parseSessionProject(damage([](auto& c) { c.getReference(0).getDynamicObject()->setProperty("numerator", "six"); }), loaded, error),
        "a numerator that is not a number is rejected");
    alien::SessionProjectData oldSource;
    auto old = juce::JSON::parse(alien::serializeSessionProject(oldSource));
    old.getDynamicObject()->setProperty("version", 19);
    old.getProperty("timeline", {}).getDynamicObject()->removeProperty("meterChanges");
    require(alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && loaded.timeline.meterChanges.empty(),
        "version 19 projects open in 4/4 throughout");
}

// PARITY-24 (format 109): the project tempo may have two decimals; an older file holds a whole number.
static void fractionalTempoFormatTests() {
    alien::SessionProjectData source, loaded;
    source.bpm = 174.5;
    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, loaded, error) && loaded.bpm == 174.5, "a fractional project tempo round-trips");
    require(!alien::parseSessionProject(json.replace("\"version\": " + juce::String(alien::sessionProjectFormatVersion), "\"version\": 108"), loaded, error),
            "a fraction in a pre-109 file is refused");
}

static void tempoMapFormatTests() {
    alien::SessionProjectData source;
    source.bpm = 100;
    require(source.timeline.setTempoChange(2 * 3840, 72.5) && source.timeline.setTempoChange(5 * 3840, 180.0), "fixture tempo changes");
    alien::SessionProjectData loaded; juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(juce::JSON::parse(json).getProperty("version", 0) == juce::var(alien::sessionProjectFormatVersion), "tempo changes are written in the current format (18 or later)");
    require(alien::parseSessionProject(json, loaded, error) && loaded.timeline.tempoChanges == source.timeline.tempoChanges
        && loaded.bpm == 100, "tempo changes round-trip exactly, fractional tempos included");
    const auto prior = loaded.timeline;
    const auto damage = [&](const std::function<void(juce::Array<juce::var>&)>& change) {
        auto broken = juce::JSON::parse(json);
        auto* changes = broken.getProperty("timeline", {}).getDynamicObject()->getProperty("tempoChanges").getArray();
        change(*changes);
        return juce::JSON::toString(broken);
    };
    require(!alien::parseSessionProject(damage([](auto& c) { c.getReference(0).getDynamicObject()->setProperty("bpm", 19); }), loaded, error)
        && loaded.timeline == prior, "an out-of-range tempo is rejected without changing the loaded project");
    require(!alien::parseSessionProject(damage([](auto& c) { c.swap(0, 1); }), loaded, error), "changes out of order are rejected");
    require(!alien::parseSessionProject(damage([](auto& c) { c.getReference(0).getDynamicObject()->setProperty("tick", 0); }), loaded, error),
        "a change at tick 0 is rejected");
    require(!alien::parseSessionProject(damage([](auto& c) { c.getReference(0).getDynamicObject()->setProperty("bpm", "fast"); }), loaded, error),
        "a tempo that is not a number is rejected");
    require(!alien::parseSessionProject(damage([](auto& c) { c.getReference(1).getDynamicObject()->setProperty("tick", 400 * 3840); }), loaded, error),
        "a change past the end of the song is rejected");
    alien::SessionProjectData oldSource;
    auto old = juce::JSON::parse(alien::serializeSessionProject(oldSource));
    old.getDynamicObject()->setProperty("version", 17);
    old.getProperty("timeline", {}).getDynamicObject()->removeProperty("tempoChanges");
    require(alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && loaded.timeline.tempoChanges.empty(),
        "version 17 projects open at the project tempo throughout");
}

static void linkedFolderFormatTests() {
    using namespace alien;
    TrackFolders folders;
    const auto id = folders.create("Drums", {TrackId{1}, TrackId{2}});
    require(folders.setLinkParameters(id, true), "link a folder");
    TrackFolders read;
    require(trackFoldersFromVar(trackFoldersToVar(folders), read) && read == folders, "the link is saved");
    folders.setLinkParameters(id, false);
    require(trackFoldersFromVar(trackFoldersToVar(folders), read) && !read.all()[0].linkParameters, "and off by default");
}

static void midiEffectFormatTests() {
    using namespace alien;
    PluginRackState rack;
    const PluginState midi{"<PLUGIN name=\"Arp\" format=\"VST3\"/>", {}};
    rack.midiEffect.push_back(midi);
    PluginRackState read;
    require(rack.valid() && rackFromVar(rackToVar(rack), read) && read.midiEffect == rack.midiEffect, "the MIDI effect is saved");
    PluginRackState none, again;
    require(rackFromVar(rackToVar(none), again) && again.midiEffect.empty(), "and absent when there is none");
}

static void takeFormatTests() {
    alien::SessionProjectData source;
    alien::timeline::Region take; take.row = 0; take.source = 1; take.length = 3840;
    require(source.timeline.recordTake(take), "fixture recording pass");
    take.source = 2;
    require(source.timeline.recordTake(take), "fixture alternate pass");
    require(source.timeline.compTake(source.timeline.takes[0].id, 960, 1920), "fixture comp");
    source.clips[1][0].audioFilePath = "C:/takes/first.wav";
    source.clips[2][0].audioFilePath = "C:/takes/second.wav";
    alien::SessionProjectData loaded; juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, loaded, error) && loaded.timeline.takes.size() == 2
        && loaded.timeline.regions.size() == 3, "takes and comp round-trip");
    require(loaded.timeline.takes[0].source == 1 && loaded.timeline.takes[1].source == 2
        && loaded.clips[1][0].audioFilePath == source.clips[1][0].audioFilePath, "original source references survive");
    require(loaded.timeline.compTake(loaded.timeline.takes[1].id, 0, 3840), "restored take can replace comp");
    auto broken = juce::JSON::parse(json);
    auto* regions = broken.getProperty("timeline", {}).getDynamicObject()->getProperty("regions").getArray();
    regions->getReference(regions->size() - 1).getDynamicObject()->setProperty("take", "wrong");
    const auto prior = loaded.timeline;
    require(!alien::parseSessionProject(juce::JSON::toString(broken), loaded, error) && loaded.timeline == prior,
        "malformed take is rejected without changing loaded project");
    alien::SessionProjectData oldSource;
    auto old = juce::JSON::parse(alien::serializeSessionProject(oldSource));
    old.getDynamicObject()->setProperty("version", 14);
    require(alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && loaded.timeline.takes.empty(),
        "version 14 projects open with no recording archive");
}

static void trackVersionFormatTests() {
    alien::SessionProjectData source;
    require(source.timeline.placeBars(0, 1, 0, 1), "playlists format clip");
    source.clips[1][0].audioFilePath = "C:/playlists/loop.wav";
    require(source.timeline.newVersion(0) && source.timeline.renameVersion(0, 2, "Sparse"), "playlists format fixture");
    require(source.timeline.move({source.timeline.regions[0].id}, 3840), "playlists format edit");
    alien::SessionProjectData loaded; juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(json.isNotEmpty() && alien::parseSessionProject(json, loaded, error), "playlists round-trip");
    require(juce::JSON::parse(json).getProperty("timeline", {}).getDynamicObject()->hasProperty("playlists")
        && !juce::JSON::parse(json).getProperty("timeline", {}).getDynamicObject()->hasProperty("versions"), "format 123 writes playlists");
    require(loaded.timeline.versions.size() == 2 && loaded.timeline.versions[1].name == "Sparse" && loaded.timeline.versions[1].active
        && loaded.timeline.parked.size() == 1 && loaded.timeline.regions.size() == 1 && loaded.timeline.regions[0].start == 3840, "names, the playing one and each arrangement survive");
    require(loaded.timeline.switchVersion(0, 1) && loaded.timeline.regions[0].start == 0, "the loaded playlist 1 plays again");
    const auto prior = loaded.timeline;
    const auto damaged = [&](auto edit, const char* why) {
        auto broken = juce::JSON::parse(json);
        edit(*broken.getProperty("timeline", {}).getDynamicObject(), *broken.getDynamicObject());
        require(!alien::parseSessionProject(juce::JSON::toString(broken), loaded, error) && loaded.timeline == prior, why);
    };
    damaged([](juce::DynamicObject& t, juce::DynamicObject&) { t.getProperty("playlists").getArray()->getReference(0).getDynamicObject()->setProperty("active", true); }, "two playing playlists are refused");
    damaged([](juce::DynamicObject& t, juce::DynamicObject&) { auto* r = t.getProperty("regions").getArray(); r->getReference(r->size() - 1).getDynamicObject()->setProperty("version", 9); }, "a clip of a missing playlist is refused");
    damaged([](juce::DynamicObject& t, juce::DynamicObject&) { t.removeProperty("playlists"); }, "parked clips without their playlists are refused");
    damaged([](juce::DynamicObject&, juce::DynamicObject& root) { root.setProperty("version", 109); }, "legacy versions need format 110");
    damaged([](juce::DynamicObject&, juce::DynamicObject& root) { root.setProperty("version", 122); }, "playlists need format 123");
    // Format 110–122 projects that still write "versions" keep loading.
    auto legacy = juce::JSON::parse(json);
    legacy.getDynamicObject()->setProperty("version", 110);
    auto* timeline = legacy.getProperty("timeline", {}).getDynamicObject();
    timeline->setProperty("versions", timeline->getProperty("playlists"));
    timeline->removeProperty("playlists");
    require(alien::parseSessionProject(juce::JSON::toString(legacy), loaded, error) && loaded.timeline.versions.size() == 2, "format 110 versions still load");
}

static void clipEnvelopeFormatTests() {
    alien::SessionProjectData source;
    require(source.timeline.placeBars(0, 1, 0, 1), "envelope format clip");
    source.clips[1][0].audioFilePath = "C:/envelopes/loop.wav";
    const auto id = source.timeline.regions[0].id;
    const std::vector<alien::timeline::EnvelopePoint> volume{{0, 0.0f}, {960, 1.5f}}, pan{{480, -0.5f}};
    require(source.timeline.setEnvelope(id, alien::timeline::ClipEnvelopeTarget::volume, volume)
        && source.timeline.setEnvelope(id, alien::timeline::ClipEnvelopeTarget::pan, pan), "envelope format fixture");
    alien::SessionProjectData loaded; juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(json.isNotEmpty() && alien::parseSessionProject(json, loaded, error), "envelopes round-trip");
    require(loaded.timeline.regions[0].volumeEnvelope == volume && loaded.timeline.regions[0].panEnvelope == pan, "both envelopes survive");
    const auto prior = loaded.timeline;
    const auto damaged = [&](auto edit, const char* why) {
        auto broken = juce::JSON::parse(json);
        auto* clip = broken.getProperty("timeline", {}).getDynamicObject()->getProperty("regions").getArray()->getReference(0).getDynamicObject();
        edit(*clip, *broken.getDynamicObject());
        require(!alien::parseSessionProject(juce::JSON::toString(broken), loaded, error) && loaded.timeline == prior, why);
    };
    damaged([](juce::DynamicObject& clip, juce::DynamicObject&) { clip.setProperty("volumeEnvelope", "loud"); }, "an envelope that is not a list is refused");
    damaged([](juce::DynamicObject& clip, juce::DynamicObject&) { clip.getProperty("panEnvelope").getArray()->getReference(0).getArray()->set(1, 3.0); }, "a value out of range is refused");
    damaged([](juce::DynamicObject&, juce::DynamicObject& root) { root.setProperty("version", 110); }, "envelopes need format 111");
    // PARITY-18 residual: velocity and CC1 on a MIDI clip (format 124).
    alien::SessionProjectData midi;
    require(midi.timeline.placeBars(0, 0, 0, 1), "MIDI envelope format clip");
    const auto midiId = midi.timeline.regions[0].id;
    const std::vector<alien::timeline::EnvelopePoint> velocity{{0, 1.0f}, {1920, 0.25f}}, cc{{0, 0.0f}, {960, 1.0f}};
    require(midi.timeline.setEnvelope(midiId, alien::timeline::ClipEnvelopeTarget::velocity, velocity, 3840)
        && midi.timeline.setEnvelope(midiId, alien::timeline::ClipEnvelopeTarget::cc, cc), "MIDI envelope format fixture");
    const auto midiJson = alien::serializeSessionProject(midi);
    require(midiJson.isNotEmpty() && alien::parseSessionProject(midiJson, loaded, error), "MIDI envelopes round-trip");
    require(static_cast<int>(juce::JSON::parse(midiJson).getProperty("version", 0)) >= 124
                && loaded.timeline.regions[0].velocityEnvelope == velocity
                && loaded.timeline.regions[0].ccEnvelope == cc && loaded.timeline.regions[0].velocityLoop == 3840,
            "velocity, CC and their loops survive format 124");
    auto old = juce::JSON::parse(midiJson);
    old.getDynamicObject()->setProperty("version", 123);
    require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error), "velocity/CC envelopes need format 124");
}

static void freezeFormatTests() {
    alien::SessionProjectData source;alien::timeline::Region original;original.row=0;original.source=0;
    require(source.timeline.place(original),"freeze format original");source.timeline.freezeBaseLengthBars=source.timeline.lengthBars;
    require(source.timeline.freezeTrack(0,1,4000,2.0),"freeze format cache");
    source.trackSettings[0].freezeScene=1;source.clips[1][0].audioFilePath="C:/Freeze/cache.wav";
    source.plugins[0].effects.push_back({"<PLUGIN name=\"Original effect\"/>","YWJj",false});
    const auto instance = source.plugins[0].effects[0].instanceId;
    source.timeline.parameterLanes.push_back({{instance, "cutoff"}, true, {{0, 0.25f}, {960, 0.75f}}});
    alien::SessionProjectData loaded;juce::String error;
    const auto json=alien::serializeSessionProject(source);
    require(json.isNotEmpty() && alien::parseSessionProject(json,loaded,error),"frozen project round trip");
    require(loaded.trackSettings[0].freezeScene==1 && loaded.timeline.frozenOriginals.size()==1
        && loaded.plugins==source.plugins && loaded.timeline.regions.front().gain==2.0,"cache, originals, gain and plugin states preserved");
    require(loaded.timeline.parameterLanes == source.timeline.parameterLanes
        && loaded.plugins[0].effects[0].instanceId == instance, "frozen project keeps parameter lanes and original plugin identity");
    auto legacyFreeze = juce::JSON::parse(json);
    legacyFreeze.getDynamicObject()->setProperty("version", 16);
    legacyFreeze.getProperty("timeline", {}).getDynamicObject()->removeProperty("parameterAutomation");
    auto legacyPlugins = legacyFreeze.getProperty("plugins", {});
    auto legacyEffects = (*legacyPlugins.getArray())[0].getProperty("effects", {});
    (*legacyEffects.getArray())[0].getDynamicObject()->removeProperty("instance");
    require(alien::parseSessionProject(juce::JSON::toString(legacyFreeze), loaded, error)
        && loaded.trackSettings[0].freezeScene == 1 && loaded.timeline.frozenOriginals.size() == 1
        && loaded.timeline.frozenOriginals[0].row == source.timeline.frozenOriginals[0].row
        && loaded.timeline.frozenOriginals[0].source == source.timeline.frozenOriginals[0].source
        && loaded.timeline.frozenOriginals[0].length == source.timeline.frozenOriginals[0].length
        && loaded.plugins[0].effects[0].instanceId != 0 && loaded.timeline.parameterLanes.empty(),
        "legacy frozen project migrates without losing cache, original clips or plugin settings");
    auto damaged=juce::JSON::parse(json);damaged.getProperty("trackSettings",{}).getArray()->getReference(0).getDynamicObject()->setProperty("freezeScene",30);
    const auto previous=loaded.timeline;
    require(!alien::parseSessionProject(juce::JSON::toString(damaged),loaded,error) && loaded.timeline==previous,"invalid cache reference rejected transactionally");
    alien::SessionProjectData oldSource;auto old=juce::JSON::parse(alien::serializeSessionProject(oldSource));old.getDynamicObject()->setProperty("version",15);
    for(auto& track:*old.getProperty("trackSettings",{}).getArray())track.getDynamicObject()->removeProperty("freezeScene");
    require(alien::parseSessionProject(juce::JSON::toString(old),loaded,error) && !loaded.trackSettings[0].frozen(),"version 15 defaults unfrozen");
}

static void parameterPersistenceTests() {
    using namespace alien;
    SessionProjectData source, loaded;
    const juce::String xml = "<PLUGIN name=\"Twin\"/>";
    source.plugins[0].effects = {{xml, "YWJj", false}, {xml, {}, true}};
    auto& first = source.plugins[0].effects[0];
    first.instanceId = 0xfedcba9876543210ULL; // JSON must preserve high bits exactly.
    source.masterPlugins.effects = {{xml, {}, false}};
    source.returnPlugins[0].effects = {{xml, {}, false}};
    source.timeline.parameterLanes = {{{first.instanceId, "cutoff"}, false,
        {{0, 0.125f, automation::Curve::hold}, {960, 0.875f, automation::Curve::linear}}}};
    // Compatibility fixture: every mixer target on every track coexists with
    // a plugin parameter lane. This is deliberately beyond the old 2/track cap.
    // A send lane needs its return; the fixture is also reopened as version 15, so it keeps returns A-D.
    for (int track = 0; track < source.trackCount(); ++track)
        for (int parameter = 0; parameter < 2 + defaultReturns; ++parameter)
            source.timeline.automationLanes.push_back({track, static_cast<automation::Parameter>(parameter), true, {{0, 0.25f}}});
    juce::String error;
    require(parseSessionProject(serializeSessionProject(source), loaded, error), "parameter project reopens");
    require(loaded.plugins == source.plugins && loaded.masterPlugins == source.masterPlugins
        && loaded.returnPlugins == source.returnPlugins && loaded.timeline == source.timeline,
        "all plugin identities and parameter lane data round-trip exactly");
    auto original = loaded.timeline;
    loaded.timeline.parameterLanes[0].enabled = true;
    require(!(original == loaded.timeline) && !original.playbackEquals(loaded.timeline), "parameter edits participate in document and publish equality");
    loaded = source;
    std::swap(loaded.plugins[0].effects[0], loaded.plugins[0].effects[1]);
    require(loaded.timeline.parameterLanes[0].target.instance == loaded.plugins[0].effects[1].instanceId, "reorder retains target");
    loaded.plugins[0].effects.clear();
    require(parseSessionProject(serializeSessionProject(loaded), loaded, error)
        && loaded.timeline.parameterLanes == source.timeline.parameterLanes, "orphan lanes survive missing or removed plugins");
    loaded = source; loaded.masterPlugins.effects[0].instanceId = first.instanceId;
    require(!loaded.valid() && serializeSessionProject(loaded).isEmpty(), "duplicate identities across racks rejected");
    loaded = source; loaded.timeline.parameterLanes.push_back(loaded.timeline.parameterLanes[0]);
    require(!loaded.valid(), "duplicate target lanes rejected");
    loaded = source; loaded.timeline.parameterLanes[0].points.back().tick = loaded.timeline.length() + 1;
    require(!loaded.valid(), "out-of-song parameter points rejected");
    auto legacy = juce::JSON::parse(serializeSessionProject(source));
    legacy.getDynamicObject()->setProperty("version", 15);
    auto plugins = legacy.getProperty("plugins", {});
    auto effects = (*plugins.getArray())[0].getProperty("effects", {});
    (*effects.getArray())[0].getDynamicObject()->removeProperty("instance");
    (*effects.getArray())[1].getDynamicObject()->removeProperty("instance");
    auto timeline = legacy.getProperty("timeline", {});
    timeline.getDynamicObject()->removeProperty("parameterAutomation");
    require(parseSessionProject(juce::JSON::toString(legacy), loaded, error)
        && loaded.plugins[0].effects[0].instanceId != 0
        && loaded.plugins[0].effects[0].instanceId != loaded.plugins[0].effects[1].instanceId,
        "legacy instances acquire distinct identities");
    auto migrated = loaded.plugins;
    require(parseSessionProject(serializeSessionProject(loaded), loaded, error) && loaded.plugins == migrated,
        "legacy identities become stable after save");
    legacy.getDynamicObject()->setProperty("version", 17);
    require(!parseSessionProject(juce::JSON::toString(legacy), loaded, error), "new files cannot omit identity or lane fields");
    auto missingId = juce::JSON::parse(serializeSessionProject(source));
    auto missingEffects = (*missingId.getProperty("plugins", {}).getArray())[0].getProperty("effects", {});
    (*missingEffects.getArray())[0].getDynamicObject()->removeProperty("instance");
    require(!parseSessionProject(juce::JSON::toString(missingId), loaded, error), "new files cannot regenerate missing identities");
    auto frozenVersion = juce::JSON::parse(serializeSessionProject(source));
    frozenVersion.getDynamicObject()->setProperty("version", 16);
    require(parseSessionProject(juce::JSON::toString(frozenVersion), loaded, error), "version 16 freeze schema remains supported");
    auto damaged = juce::JSON::parse(serializeSessionProject(source));
    auto lanes = damaged.getProperty("timeline", {}).getProperty("parameterAutomation", {});
    (*lanes.getArray())[0].getDynamicObject()->setProperty("instance", "fedcba987654321z");
    require(!parseSessionProject(juce::JSON::toString(damaged), loaded, error), "malformed target identities rejected");
    PluginState replacement{xml, {}, false};
    require(replacement.instanceId != first.instanceId && PluginState{}.instanceId == 0, "new insertions have fresh identities and empty slots do not");
}

static void clipPitchFormatChecks() {
    alien::SessionProjectData project, loaded;
    alien::timeline::Region region;
    std::uint32_t clip{};
    require(project.timeline.place(region, &clip), "place a clip for pitch persistence");
    require(project.timeline.setPitch({clip}, -12, 37)
        && !project.timeline.setPitch({clip}, 25, 37), "accept an in-range pitch and refuse an invalid one");
    juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(project), loaded, error)
        && loaded.timeline.regions.size() == 1, "reopen the project with its pitched placement");
    const auto& restored = loaded.timeline.regions.front();
    require(restored.transpose == -12 && restored.detune == 37
        && restored.start == region.start && restored.length == region.length,
        "audio pitch round-trips without changing the placement");
    auto& session = project.clips[0][0];
    session.audioFilePath = "Audio/sample.wav";
    session.audioPitch = {24, -100};
    session.audioLoop = true;
    require(alien::parseSessionProject(alien::serializeSessionProject(project), loaded, error)
        && loaded.clips[0][0].audioPitch == session.audioPitch && loaded.clips[0][0].audioLoop
        && loaded.clips[0][0].audioFilePath == session.audioFilePath,
        "Session audio pitch and loop settings preserve the original source reference");
    session.audioPitch.cents = 101;
    require(!project.valid(), "reject Session pitch outside the supported range");
    session.audioPitch = {};
    require(alien::parseSessionProject(alien::serializeSessionProject(project), loaded, error)
        && !loaded.clips[0][0].audioPitch.active(), "clips without saved pitch settings play at source pitch");
}

static void warpFormatChecks() {
    alien::SessionProjectData source, loaded; juce::String error;
    alien::timeline::Region r; r.warp={{0,0},{960,.5},{3840,2}};
    require(source.timeline.place(r),"warp format fixture");
    const auto text=alien::serializeSessionProject(source);
    require(!text.isEmpty() && alien::parseSessionProject(text,loaded,error) && loaded.timeline.regions[0].warp==r.warp,"format 30 round-trips source/musical warp anchors");
    require(!loaded.timeline.regions[0].liveWarp(), "projects that only contain warp markers use pitch-preserving mode");
    auto repitch = source;
    auto& edit = repitch.timeline.regions[0];
    require(repitch.timeline.setWarp(edit.id, edit.warp, alien::timeline::WarpMode::repitch)
        && !repitch.timeline.playbackEquals(source.timeline), "a mode-only edit changes playback");
    const auto repitchText = alien::serializeSessionProject(repitch);
    require(alien::parseSessionProject(repitchText, loaded, error) && loaded.timeline.regions[0].liveWarp(),
        "Live Re-Pitch round-trips with its source markers");
    auto stretch = source;
    require(stretch.timeline.setWarp(stretch.timeline.regions[0].id, stretch.timeline.regions[0].warp, alien::timeline::WarpMode::stretch)
        && stretch.timeline.regions[0].liveStretch() && !stretch.timeline.regions[0].needsWarpCache(), "Live Stretch is a live-read mode with no cache");
    require(alien::parseSessionProject(alien::serializeSessionProject(stretch), loaded, error)
        && loaded.timeline.regions[0].warpMode == alien::timeline::WarpMode::stretch && loaded.timeline.regions[0].liveStretch(),
        "Live Stretch round-trips");
    for (const auto mode : {alien::timeline::WarpMode::beats, alien::timeline::WarpMode::texture, alien::timeline::WarpMode::complex}) {   // PARITY-16, WARP-04
        auto flavoured = source;
        require(flavoured.timeline.setWarp(flavoured.timeline.regions[0].id, flavoured.timeline.regions[0].warp, mode)
            && flavoured.timeline.regions[0].liveStretch() && !flavoured.timeline.regions[0].needsWarpCache(), "Beats, Texture and Complex are live-read modes with no cache");
        require(alien::parseSessionProject(alien::serializeSessionProject(flavoured), loaded, error)
            && loaded.timeline.regions[0].warpMode == mode && loaded.timeline.regions[0].liveStretch(), "Beats, Texture and Complex round-trip");
        require(!flavoured.timeline.playbackEquals(stretch.timeline), "the stretch flavour is part of what plays");
    }
    for (const auto mode : {alien::timeline::WarpMode::slices, alien::timeline::WarpMode::cycles}) {   // WARP-04
        auto cut = source;
        require(cut.timeline.setWarp(cut.timeline.regions[0].id, cut.timeline.regions[0].warp, mode)
            && cut.timeline.regions[0].liveSlice() && !cut.timeline.regions[0].needsWarpCache(), "Slices and Cycles are live-read modes with no cache");
        require(alien::parseSessionProject(alien::serializeSessionProject(cut), loaded, error)
            && loaded.timeline.regions[0].warpMode == mode && loaded.timeline.regions[0].liveSlice(), "Slices and Cycles round-trip");
        require(!cut.timeline.playbackEquals(stretch.timeline), "a slice mode is part of what plays");
    }
    stretch.timeline.regions[0].reversed = true;
    require(stretch.timeline.valid(), "a reversed stretch region stays valid");
    require(!stretch.timeline.regions[0].needsWarpCache() && stretch.timeline.regions[0].liveStretch(), "a reversed stretch region is read live");
    auto json=juce::JSON::parse(text);auto* root=json.getDynamicObject();
    auto* regions=root->getProperty("timeline").getDynamicObject()->getProperty("regions").getArray();
    auto* region=regions->getReference(0).getDynamicObject();
    auto original=region->getProperty("warp");
    for(int damage=0;damage<4;++damage) {
        auto copy=juce::JSON::parse(juce::JSON::toString(original));auto* a=copy.getArray();
        if(damage==0)a->getReference(1).getDynamicObject()->setProperty("tick",0);
        if(damage==1)a->getReference(1).getDynamicObject()->setProperty("seconds",-1);
        if(damage==2)a->getReference(1).getDynamicObject()->setProperty("seconds","wrong");
        if(damage==3){a->removeLast();a->removeLast();}
        region->setProperty("warp",copy);
        require(!alien::parseSessionProject(juce::JSON::toString(json),loaded,error),"damaged warp maps are rejected");
    }
    region->removeProperty("warp");root->setProperty("version",29);
    require(alien::parseSessionProject(juce::JSON::toString(json),loaded,error) && loaded.timeline.regions[0].warp.empty(),"older projects retain unstretched playback");
}

// T1-04 C2 (format 32): a Song rack lane is saved as its own number, so the saved rows of a project at the
// compiled track limit never collide with the lanes, and formats 8-31 (lanes after 16 track rows) still load.
// T1-04 C3: a project with more tracks or scenes than this build was compiled for is refused, with
// both counts in the message, and the open project is kept (no truncation).
static void capacityRefusalTests() {
    const int tracks = alien::maxSessionTracks, scenes = alien::maxSessionScenes;
    const auto json = alien::serializeSessionProject(alien::SessionProjectData(tracks, scenes));
    const auto grow = [&](bool addTrack) {
        auto root = juce::JSON::parse(json);
        auto* sceneList = root.getProperty("scenes", {}).getArray();
        require(sceneList != nullptr && sceneList->size() == scenes, "fixture: saved scenes");
        if (addTrack) { for (auto& scene : *sceneList) if (auto* cells = scene.getArray()) cells->add(cells->getFirst()); }
        else sceneList->add(sceneList->getFirst());
        return juce::JSON::toString(root);
    };
    alien::SessionProjectData open(2, 3); open.bpm = 99;
    juce::String error;
    require(!alien::parseSessionProject(grow(true), open, error)
        && error.contains(juce::String(tracks + 1) + " tracks") && error.contains("up to " + juce::String(tracks) + " tracks")
        && open.trackCount() == 2 && open.sceneCount() == 3 && open.bpm == 99,
        "one track past the compiled limit is refused with its count and the open project is kept");
    error.clear();
    require(!alien::parseSessionProject(grow(false), open, error)
        && error.contains(juce::String(scenes + 1) + " scenes") && error.contains(juce::String(scenes) + " scenes.")
        && open.trackCount() == 2 && open.sceneCount() == 3,
        "one scene past the compiled limit is refused with its count and the open project is kept");
    std::cout << "PASS: projects past the compiled track/scene capacity (" << tracks << "/" << scenes << ") are refused\n";
}

static void denseSongFormatTests() {
    using namespace alien::timeline;
    auto source = std::make_unique<alien::SessionProjectData>();
    auto& song = source->timeline;
    constexpr auto usedTicks = static_cast<std::int64_t>(maxRegions) * ticksPerStep;
    song.lengthBars = static_cast<int>((usedTicks + ticksPerBar - 1) / ticksPerBar);
    for (std::size_t i = 0; i < maxRegions; ++i) {
        Region region;
        region.id = static_cast<std::uint32_t>(i + 1);
        region.start = static_cast<std::int64_t>(i) * ticksPerStep;
        region.length = ticksPerStep;
        song.regions.push_back(region);
    }
    auto restored = std::make_unique<alien::SessionProjectData>();
    juce::String error;
    const auto json = alien::serializeSessionProject(*source);
    require(json.isNotEmpty(), "a Song at the larger region limit saves");
    if (!alien::parseSessionProject(json, *restored, error))
        require(false, error.toRawUTF8());
    require(restored->timeline.playbackEquals(song), "all of the Song regions reopen at their saved positions");
}

static void songRowFormatTests() {
    using namespace alien::timeline;
    const int tracks = alien::maxSessionTracks, scenes = alien::maxSessionScenes;
    alien::SessionProjectData source(tracks, scenes);
    require(source.channelRack.addPattern(), "fixture: a second pattern");
    source.channelRack.clips[0] = 101; source.channelRack.clips[1] = 102;
    Region last; last.row = tracks - 1; last.source = scenes - 1; last.length = ticksPerBar;
    Region lane; lane.row = rackRowBase + 3; lane.source = 1; lane.rackClip = 102; lane.length = ticksPerBar;
    require(source.timeline.place(last) && source.timeline.place(lane), "fixture: the last track and the last lane");
    const auto json = alien::serializeSessionProject(source);
    require(json.isNotEmpty(), "a project at the track and scene limits saves");
    const auto saved = juce::JSON::parse(json);
    require(static_cast<int>(saved.getProperty("version", 0)) == alien::sessionProjectFormatVersion, "current format");
    const auto* savedRegions = saved.getProperty("timeline", {}).getProperty("regions", {}).getArray();
    require(savedRegions != nullptr && savedRegions->size() == 2, "two saved regions");
    bool sawTrack = false, sawLane = false;
    for (const auto& r : *savedRegions) {
        if (static_cast<int>(r.getProperty("row", -2)) == tracks - 1 && !r.hasProperty("lane")) sawTrack = true;
        if (static_cast<int>(r.getProperty("row", -2)) == -1 && static_cast<int>(r.getProperty("lane", -1)) == 3) sawLane = true;
    }
    require(sawTrack && sawLane, "a track row saves as itself and a lane saves apart from the rows");
    alien::SessionProjectData loaded; juce::String error;
    require(alien::parseSessionProject(json, loaded, error) && loaded.trackCount() == tracks && loaded.sceneCount() == scenes
        && loaded.timeline.regions.size() == 2, "a project at the limits reopens");
    int lastRows = 0, laneRows = 0;
    for (const auto& r : loaded.timeline.regions) { lastRows += r.row == tracks - 1 && r.source == scenes - 1; laneRows += r.row == rackRowBase + 3; }
    require(lastRows == 1 && laneRows == 1, "rows and lanes reopen where they were");
    require(alien::serializeSessionProject(loaded) == json, "saving the reopened project changes nothing");

    // Formats 8-31 saved lane n as row 16 + n.
    alien::SessionProjectData small;
    require(small.channelRack.addPattern(), "fixture: a second legacy pattern");
    small.channelRack.clips[0] = 101; small.channelRack.clips[1] = 102;
    Region legacyLane; legacyLane.row = rackRowBase + 1; legacyLane.source = 1; legacyLane.rackClip = 102; legacyLane.length = ticksPerBar;
    Region track; track.row = 2; track.source = 0; track.length = ticksPerBar;
    require(small.timeline.place(legacyLane) && small.timeline.place(track), "fixture: legacy lane and track");
    auto legacy = juce::JSON::parse(alien::serializeSessionProject(small));
    legacy.getDynamicObject()->setProperty("version", 31);
    for (auto& r : *legacy.getProperty("timeline", {}).getProperty("regions", {}).getArray())
        if (r.hasProperty("lane")) {
            r.getDynamicObject()->setProperty("row", legacySavedRackRowBase + static_cast<int>(r.getProperty("lane", 0)));
            r.getDynamicObject()->removeProperty("lane");
        }
    require(alien::parseSessionProject(juce::JSON::toString(legacy), loaded, error), "a format 31 Song opens");
    bool legacyLaneFound = false, legacyTrackFound = false;
    for (const auto& r : loaded.timeline.regions) { legacyLaneFound |= r.row == rackRowBase + 1; legacyTrackFound |= r.row == 2; }
    require(legacyLaneFound && legacyTrackFound, "format 31 row 17 is lane 1 and track rows are unchanged");

    // Malformed rows are refused without replacing what is loaded.
    const auto prior = loaded.timeline;
    const auto damaged = [&](const std::function<void(juce::DynamicObject&)>& change) {
        auto broken = juce::JSON::parse(json);
        auto* regions = broken.getProperty("timeline", {}).getProperty("regions", {}).getArray();
        for (auto& r : *regions) if (r.hasProperty("lane")) change(*r.getDynamicObject());
        return !alien::parseSessionProject(juce::JSON::toString(broken), loaded, error) && loaded.timeline == prior;
    };
    require(damaged([](auto& r) { r.setProperty("lane", rackLanes); }), "a lane past the last is refused");
    require(damaged([](auto& r) { r.setProperty("lane", -1); }), "a negative lane is refused");
    require(damaged([](auto& r) { r.setProperty("lane", 1.5); }), "a fractional lane is refused");
    require(damaged([](auto& r) { r.setProperty("row", 0); }), "a region cannot be both a track row and a lane");
    require(damaged([](auto& r) { r.removeProperty("lane"); r.setProperty("row", rackRowBase); }),
        "format 32 does not read a row past the tracks as a lane");
    require(damaged([](auto& r) { r.removeProperty("lane"); }), "row -1 without a lane is refused");
}

static void drumPadSoundProjectTests() {
    alien::SessionProjectData source; source.resize(2, 1);
    source.drumPaths[0][12] = "C:/kit/ride.wav";
    alien::SessionProjectData parsed; juce::String error;
    auto json = alien::serializeSessionProject(source);
    require(!json.contains("drumPads") && alien::parseSessionProject(json, parsed, error) && parsed.drumPads[0] == alien::initialDrumPads() && parsed.drumPaths[0][12] == "C:/kit/ride.wav",
            "a kit with every pad as it started writes no pad sounds, and its sixteen pads load");
    source.drumPads[1][14] = alien::DrumPadSettings{}; source.drumPads[1][14].choke = 5; source.drumPads[1][14].tune = -7.0f; source.drumPads[1][14].reverse = true;
    source.drumPads[0][2].choke = 0;
    json = alien::serializeSessionProject(source);
    require(json.contains("drumPads") && alien::parseSessionProject(json, parsed, error) && parsed.drumPads == source.drumPads, "pad sounds, and a hat pair set free, roundtrip");
    source.drumPads[1][5].layerOf = 1; source.drumPads[1][5].velMin = 40; source.drumPads[1][5].velMax = 90;
    json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, parsed, error) && parsed.drumPads == source.drumPads, "a velocity layer roundtrips");
    source.drumPads[0][127].inserts[0] = {alien::DrumPadEffect::mono, 50};
    source.drumPads[0][127].inserts[2] = {alien::DrumPadEffect::saturation, 75};
    json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, parsed, error) && parsed.drumPads == source.drumPads,
        "pad 128 reopens with the same ordered insert slots");
    auto badFx = juce::JSON::parse(json);
    auto* rootFx = badFx.getDynamicObject();
    auto* kitFx = (*rootFx->getProperty("drumPads").getArray())[0].getArray();
    auto* inserts = (*kitFx)[127].getDynamicObject()->getProperty("inserts").getArray();
    (*inserts)[2].getDynamicObject()->setProperty("amount", 356);
    require(!alien::parseSessionProject(juce::JSON::toString(badFx), parsed, error)
        && parsed.drumPads == source.drumPads, "malformed insert strength leaves the previous project intact");
    source.drumPads[0][127].inserts = {};
    auto previous = juce::JSON::parse(alien::serializeSessionProject(source));
    previous.getDynamicObject()->setProperty("version", 98);
    require(alien::parseSessionProject(juce::JSON::toString(previous), parsed, error)
        && !parsed.drumPads[0][127].hasInserts(), "an earlier project opens with empty pad slots");
    source.drumPads[1][1].layerOf = 6;
    require(alien::serializeSessionProject(source).isEmpty(), "a layer of a layer cannot be saved");
    source.drumPads[1][1].layerOf = 0; source.drumPads[1][5].velMin = 91;
    require(alien::serializeSessionProject(source).isEmpty(), "a backwards velocity range cannot be saved");
    source.drumPads[1][5] = alien::DrumPadSettings::initial(5);
    source.drumPads[1][14].volume = 5.0f;
    require(alien::serializeSessionProject(source).isEmpty(), "an invalid pad sound cannot be saved");
    // A kit saved before format 83 has eight pads: it loads, with the other eight empty.
    alien::SessionProjectData plain; plain.resize(2, 1);
    auto root = juce::JSON::parse(alien::serializeSessionProject(plain));
    auto* object = root.getDynamicObject();
    object->setProperty("version", 82);
    for (const auto* name : {"drumPaths", "drumSlices"}) {
        auto* kits = object->getProperty(name).getArray();
        for (auto& kit : *kits) kit.getArray()->removeLast(8);
    }
    require(alien::parseSessionProject(juce::JSON::toString(root), parsed, error) && parsed.drumPads[0] == alien::initialDrumPads() && parsed.drumPaths[1][7].isEmpty() && parsed.drumPaths[1][15].isEmpty(),
            "a kit saved before format 83 loads its eight pads, the other eight empty");
    object->setProperty("version", 83);
    require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "format 83 needs all sixteen pads");
}
static void padVst3ProjectTests() {
    using namespace alien;
    SessionProjectData source;
    source.resize(2, 1);
    const PluginState plugin{R"(<PLUGIN name="Pad VST3" format="VST3" isInstrument="0"/>)", {}, true};
    source.plugins[1].padInserts.push_back({127, 2, plugin});
    source.drumPads[1][127].inserts[0] = {DrumPadEffect::saturation, 75};
    const auto json = serializeSessionProject(source);
    SessionProjectData loaded;
    juce::String error;
    require(parseSessionProject(json, loaded, error) && loaded.plugins == source.plugins && loaded.drumPads == source.drumPads,
        "VST3 state on the last pad and its stock slots survive project round trip");
    source.plugins[1].padInserts.push_back({127, 2, plugin});
    require(serializeSessionProject(source).isEmpty(), "duplicate pad slot is refused");
    source.plugins[1].padInserts.pop_back();
    source.masterPlugins.padInserts = source.plugins[1].padInserts;
    require(serializeSessionProject(source).isEmpty(), "pad VST3 slots belong only to Session tracks");
}
static void drumSliceProjectTests() {
    alien::SessionProjectData source;
    source.drumPaths[0][0] = "C:/sample.wav"; source.drumSlices[0][0] = {5, 19};
    alien::SessionProjectData parsed; juce::String error;
    auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, parsed, error) && parsed.drumSlices[0][0] == alien::DrumSlice{5, 19}, "slice boundaries roundtrip");
    auto root = juce::JSON::parse(json); root.getDynamicObject()->setProperty("version", 32); root.getDynamicObject()->removeProperty("drumSlices");
    require(alien::parseSessionProject(juce::JSON::toString(root), parsed, error) && parsed.drumSlices[0][0].whole(), "old kits migrate to whole samples");
    root.getDynamicObject()->setProperty("version", 33);
    require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "new format requires slice metadata");
    for (const alien::DrumSlice bad : {alien::DrumSlice{-1, 9}, {8, 8}, {9, 2}, {3, 0}}) {
        source.drumSlices[0][0] = bad; require(alien::serializeSessionProject(source).isEmpty(), "invalid slice cannot be saved");
    }
    source.drumSlices[0][0] = {5, 19}; source.drumPaths[0][0].clear();
    require(alien::serializeSessionProject(source).isEmpty(), "slice without source cannot be saved");
    root = juce::JSON::parse(json);
    auto kits = root.getDynamicObject()->getProperty("drumSlices");
    auto pads = (*kits.getArray())[0]; auto range = (*pads.getArray())[0];
    range.getArray()->set(1, 1.5); pads.getArray()->set(0, range); kits.getArray()->set(0, pads);
    root.getDynamicObject()->setProperty("drumSlices", kits);
    require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "fractional source frames refused");
}
static void projectScaleSerializationTests() {
    alien::SessionProjectData source, parsed; juce::String error;
    source.musicalScale = {true, 9, alien::ScaleType::naturalMinor};
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, parsed, error) && parsed.musicalScale == source.musicalScale, "project musical scale roundtrips");
    auto old = juce::JSON::parse(json); old.getDynamicObject()->setProperty("version", 33); old.getDynamicObject()->removeProperty("musicalScale");
    require(alien::parseSessionProject(juce::JSON::toString(old), parsed, error) && !parsed.musicalScale.defined, "old projects migrate without an assumed musical key");
    old.getDynamicObject()->setProperty("version", 34);
    require(!alien::parseSessionProject(juce::JSON::toString(old), parsed, error), "new format requires musical context metadata");
    for (const auto bad : {alien::ProjectMusicalScale{true, -1, alien::ScaleType::major}, {true, 12, alien::ScaleType::major}, {true, 0, static_cast<alien::ScaleType>(10)}}) {
        source.musicalScale = bad; require(alien::serializeSessionProject(source).isEmpty(), "invalid key/scale cannot be saved");
    }
    for (const auto& field : {"root", "type", "defined"}) {
        auto root = juce::JSON::parse(json); auto* scale = root.getDynamicObject()->getProperty("musicalScale").getDynamicObject();
        scale->setProperty(field, juce::String(field) == "defined" ? juce::var(1) : juce::var(1.5));
        require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "musical context fields use strict JSON types");
    }
}

// MIDI-09: the project tuning is saved by its cents (format 54); the standard tuning writes nothing.
static void projectTuningSerializationTests() {
    alien::SessionProjectData source, parsed; juce::String error;
    require(!alien::serializeSessionProject(source).contains("\"tuning\""), "the standard tuning writes nothing");
    source.tuning = alien::tuning::builtIns().front();
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, parsed, error) && parsed.tuning == source.tuning, "a project tuning round-trips exactly");
    auto old = juce::JSON::parse(json); old.getDynamicObject()->setProperty("version", 53);
    require(!alien::parseSessionProject(juce::JSON::toString(old), parsed, error) && error.contains("format 54"), "a format 53 file cannot hold a tuning");
    for (const auto& edit : {0, 1, 2, 3}) {
        auto root = juce::JSON::parse(json); auto* t = root.getDynamicObject()->getProperty("tuning").getDynamicObject();
        if (edit == 0) t->setProperty("cents", juce::Array<juce::var>{});
        if (edit == 1) t->setProperty("cents", juce::Array<juce::var>{juce::var(700.0), juce::var(500.0)});
        if (edit == 2) t->setProperty("name", juce::String());
        if (edit == 3) t->setProperty("cents", juce::Array<juce::var>{juce::var("700")});
        require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "a malformed tuning is refused");
    }
    // MIDI-09 part 3 (format 55): a keyboard mapping is saved with its tuning; the default mapping writes nothing.
    require(!json.contains("\"mapping\""), "the default keyboard mapping writes nothing");
    source.tuning.mapping = {"white keys", 12, 0, 127, 60, 69, 440.0, 12, {0, -1, 2, -1, 4, 5, -1, 7, -1, 9, -1, 11}};
    require(source.tuning.valid(), "the test mapping fits the tuning");
    const auto mappedJson = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(mappedJson, parsed, error) && parsed.tuning == source.tuning && parsed.tuning.mapping == source.tuning.mapping,
            "a keyboard mapping round-trips exactly");
    auto older = juce::JSON::parse(mappedJson); older.getDynamicObject()->setProperty("version", 54);
    require(!alien::parseSessionProject(juce::JSON::toString(older), parsed, error) && error.contains("format 55"), "a format 54 file cannot hold a mapping");
    for (const auto& edit : {0, 1, 2}) {
        auto root = juce::JSON::parse(mappedJson);
        auto* m = root.getDynamicObject()->getProperty("tuning").getDynamicObject()->getProperty("mapping").getDynamicObject();
        if (edit == 0) m->setProperty("reference", 61);       // a silent key
        if (edit == 1) m->setProperty("keys", juce::Array<juce::var>{juce::var("0")});
        if (edit == 2) m->setProperty("referenceHz", "440");
        require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "a malformed mapping is refused");
    }
    source.tuning.mapping = {};
    source.tuning.cents = {700, 500};
    require(alien::serializeSessionProject(source).isEmpty(), "an invalid tuning cannot be saved");
    std::cout << "PASS: project tunings are saved" << std::endl;
}

// MIDI-08 part 2 (format 56): a note's recorded MPE expression is saved with it; notes without it write nothing new.
static void noteExpressionSerializationTests() {
    alien::SessionProjectData source, parsed; juce::String error;
    alien::PianoRollPattern notes;
    const auto shaped = notes.add(60, 0, 4, 0.8f);
    notes.add(64, 4, 4, 0.8f);
    alien::NoteExpression e; e.present = true;
    for (int k = 0; k < alien::NoteExpression::points; ++k) {
        const auto i = static_cast<std::size_t>(k);
        e.bendCents[i] = static_cast<std::int16_t>(-4800 + k * 1300); e.pressure[i] = static_cast<std::uint8_t>(k * 18); e.slide[i] = static_cast<std::uint8_t>(127 - k * 9);
    }
    e.curveCount = 3;
    e.curve[0] = {0, -1200, 10, 64}; e.curve[1] = {12000, 2400, 120, 100}; e.curve[2] = {65535, 0, 80, 64};
    require(notes.setExpression(shaped, e), "the test shape is accepted");
    source.clips[0][0].pattern = std::make_shared<const alien::PianoRollPattern>(notes);
    const auto json = alien::serializeSessionProject(source);
    require(json.contains("\"expression\"") && json.indexOf("\"expression\"") == json.lastIndexOf("\"expression\""),
            "only the note with expression writes it");
    require(alien::parseSessionProject(json, parsed, error), "a project with expression opens");
    const alien::PianoRollPattern& loaded = parsed.clips[0][0].pattern;
    require(loaded.notes.size() == 2 && loaded.notes[0].expression == e && !loaded.notes[1].expression.present, "the shape round-trips exactly");
    auto noteObject = [](juce::var& root) {
        auto* clip = root.getDynamicObject()->getProperty("scenes")[0][0].getDynamicObject();
        return clip->getProperty("notes")[0].getDynamicObject()->getProperty("expression").getDynamicObject();
    };
    for (const auto& edit : {0, 1, 2, 3, 4, 5, 6}) {
        auto root = juce::JSON::parse(json); auto* x = noteObject(root);
        require(x != nullptr, "the saved note has an expression object");
        if (edit == 0) x->setProperty("bendCents", juce::Array<juce::var>{juce::var(0)});
        if (edit == 1) { auto list = *x->getProperty("pressure").getArray(); list.set(2, 128); x->setProperty("pressure", list); }
        if (edit == 2) { auto list = *x->getProperty("bendCents").getArray(); list.set(0, -4801); x->setProperty("bendCents", list); }
        if (edit == 3) { auto list = *x->getProperty("slide").getArray(); list.set(1, juce::var("64")); x->setProperty("slide", list); }
        if (edit == 4) x->removeProperty("slide");
        if (edit == 5) { auto list = *x->getProperty("curvePositions").getArray(); list.set(2, list[1]); x->setProperty("curvePositions", list); }
        if (edit == 6) x->removeProperty("curveSlide");
        require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error) && error.contains("MPE expression"),
                "a malformed expression is refused");
    }
    std::cout << "PASS: note expression is saved" << std::endl;
}

#include "SongSectionFormatTests.h"
#include "SongChordFormatTests.h"
// P0-04 (format 61): the export settings are saved with the project; the default writes nothing.
static void exportSettingsFormatTests() {
    alien::SessionProjectData source, parsed; juce::String error;
    require(!alien::serializeSessionProject(source).contains("\"export\""), "the default export settings write nothing");
    require(alien::parseSessionProject(alien::serializeSessionProject(source), parsed, error) && parsed.exportSettings.isDefault(),
            "a project without export settings exports a 48 kHz 24-bit WAV");
    source.exportSettings = {alien::ExportFormat::flac, 16, true, 44100};
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, parsed, error) && parsed.exportSettings == source.exportSettings, "export settings round-trip");
    auto old = juce::JSON::parse(json); old.getDynamicObject()->setProperty("version", 60);
    require(!alien::parseSessionProject(juce::JSON::toString(old), parsed, error) && error.contains("format 61"), "a format 60 file cannot hold export settings");
    for (const auto& edit : {0, 1, 2, 3, 4, 5}) {
        auto root = juce::JSON::parse(json); auto* e = root.getDynamicObject()->getProperty("export").getDynamicObject();
        if (edit == 0) e->setProperty("format", "mp3");
        if (edit == 1) e->setProperty("bitDepth", 20);
        if (edit == 2) e->setProperty("sampleRate", 22050);
        if (edit == 3) e->setProperty("dither", 1);
        if (edit == 4) { e->setProperty("format", "aiff"); e->setProperty("bitDepth", 32); }
        if (edit == 5) e->removeProperty("sampleRate");
        require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "malformed export settings are refused");
    }
    {   // P0-04 part 3 (format 64): normalize, written only when on, and refused in an older file.
        require(!json.contains("normalize"), "normalize off writes nothing");
        auto normalized = source; normalized.exportSettings.normalize = true;
        const auto saved = alien::serializeSessionProject(normalized);
        require(saved.contains("\"normalize\"") && alien::parseSessionProject(saved, parsed, error) && parsed.exportSettings.normalize
                && parsed.exportSettings == normalized.exportSettings, "normalize round-trips");
        auto loud = normalized; loud.exportSettings.loudnessTarget = -16;   // T2-03 (format 142)
        const auto loudSaved = alien::serializeSessionProject(loud);
        require(!saved.contains("loudnessTarget") && alien::parseSessionProject(loudSaved, parsed, error)
                && parsed.exportSettings == loud.exportSettings, "a loudness target round-trips");
        auto before = juce::JSON::parse(loudSaved); before.getDynamicObject()->setProperty("version", 141);
        require(!alien::parseSessionProject(juce::JSON::toString(before), parsed, error), "a format 141 file cannot hold a loudness target");
        auto older = juce::JSON::parse(saved); older.getDynamicObject()->setProperty("version", 63);
        require(!alien::parseSessionProject(juce::JSON::toString(older), parsed, error), "a format 63 file cannot ask for normalizing");
        auto bad = juce::JSON::parse(saved); bad.getDynamicObject()->getProperty("export").getDynamicObject()->setProperty("normalize", 1);
        require(!alien::parseSessionProject(juce::JSON::toString(bad), parsed, error), "normalize is true or false");
        auto plainOld = juce::JSON::parse(json); plainOld.getDynamicObject()->setProperty("version", 61);
        require(alien::parseSessionProject(juce::JSON::toString(plainOld), parsed, error) && !parsed.exportSettings.normalize, "format 61 settings load without it");
    }
    source.exportSettings.sampleRate = 32000;
    require(alien::serializeSessionProject(source).isEmpty(), "invalid export settings cannot be saved");
    std::cout << "PASS: export settings are saved" << std::endl;
}

// T2-03 (format 141): the mastering assistant's settings are saved with the project; the default writes nothing.
static void masteringSettingsFormatTests() {
    alien::SessionProjectData source, parsed; juce::String error;
    require(!alien::serializeSessionProject(source).contains("\"mastering\""), "the default mastering settings write nothing");
    source.mastering.target = alien::mastering::Settings::referenceTrackTarget;
    source.mastering.strength = 0; source.mastering.character = 2;
    source.mastering.level = alien::reference::Match::target; source.mastering.referencePath = "C:/music/reference.wav";
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, parsed, error) && parsed.mastering == source.mastering, "mastering settings round-trip");
    auto old = juce::JSON::parse(json); old.getDynamicObject()->setProperty("version", 140);
    require(!alien::parseSessionProject(juce::JSON::toString(old), parsed, error) && error.contains("format 141"), "a format 140 file cannot hold them");
    old.getDynamicObject()->removeProperty("mastering");
    require(alien::parseSessionProject(juce::JSON::toString(old), parsed, error) && parsed.mastering.isDefault(), "an older project opens with the defaults");
    for (int edit = 0; edit < 5; ++edit) {
        auto root = juce::JSON::parse(json); auto* m = root.getDynamicObject()->getProperty("mastering").getDynamicObject();
        if (edit == 0) m->setProperty("target", "loudest");
        if (edit == 1) m->setProperty("strength", 1.5);
        if (edit == 2) m->setProperty("customLufs", -90.0);
        if (edit == 3) m->setProperty("referenceLevel", "louder");
        if (edit == 4) m->removeProperty("reference");
        require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "malformed mastering settings are refused");
    }
    source.mastering.strength = 5;
    require(alien::serializeSessionProject(source).isEmpty(), "invalid mastering settings cannot be saved");
    std::cout << "PASS: mastering settings are saved" << std::endl;
}

// P0 WS-2 (format 132): the external sync source a project follows.
static void syncSourceFormatTests() {
    alien::SessionProjectData source, parsed; juce::String error;
    require(source.sync.isDefault() && !alien::serializeSessionProject(source).contains("\"sync\""), "the internal clock writes nothing");
    require(alien::parseSessionProject(alien::serializeSessionProject(source), parsed, error) && parsed.sync.isDefault(), "a project without a sync source follows the internal clock");
    for (const auto id : {alien::SyncSource::midiClock, alien::SyncSource::abletonLink, alien::SyncSource::mtc, alien::SyncSource::osc}) {
        source.sync.source = id;
        const auto json = alien::serializeSessionProject(source);
        require(alien::parseSessionProject(json, parsed, error) && parsed.sync == source.sync, "each sync source round-trips");
        auto old = juce::JSON::parse(json); old.getDynamicObject()->setProperty("version", 131);
        require(!alien::parseSessionProject(juce::JSON::toString(old), parsed, error), "a format 131 file cannot name a sync source");
    }
    source.sync.source = alien::SyncSource::mtc;
    auto bad = juce::JSON::parse(alien::serializeSessionProject(source)); bad.getDynamicObject()->setProperty("sync", "wordclock");
    require(!alien::parseSessionProject(juce::JSON::toString(bad), parsed, error), "an unknown sync source is refused");
    bad.getDynamicObject()->setProperty("sync", 3);
    require(!alien::parseSessionProject(juce::JSON::toString(bad), parsed, error), "a sync source is a name");
    source.sync.source = static_cast<alien::SyncSource>(9);
    require(alien::serializeSessionProject(source).isEmpty(), "an out-of-range sync source cannot be saved");
    std::cout << "PASS: sync source is saved" << std::endl;
}

// T1-07 (format 135): pooled automation clips and the stamps made from them are saved and restored exactly.
static void automationLinksFormatTests() {
    namespace al = alien::automation_links;
    alien::SessionProjectData source, parsed; juce::String error;
    require(!alien::serializeSessionProject(source).contains("automationLinks"), "a project without links writes none");
    require(alien::parseSessionProject(alien::serializeSessionProject(source), parsed, error) && parsed.automationLinks.empty(), "a project without links loads with none");
    alien::automation::Point a, b; b.tick = 600; b.value = 1.0f;
    const auto clip = alien::automation_clips::capture({a, b}, 0, 600, 0.0f, 1.0f, "Rise");
    require(clip.has_value(), "a clip");
    al::Stamp onTrack; onTrack.clip = "Rise"; onTrack.track = 1; onTrack.parameter = alien::automation::Parameter::pan; onTrack.start = 100; onTrack.span = 1200; onTrack.repeats = 2; onTrack.low = -0.5f; onTrack.high = 0.5f;
    al::Stamp onPlugin; onPlugin.clip = "Rise"; onPlugin.instance = 42; onPlugin.parameterId = "cutoff"; onPlugin.start = 0; onPlugin.span = 600;
    source.automationLinks.pool.push_back(*clip); source.automationLinks.stamps = {onTrack, onPlugin};
    const auto json = alien::serializeSessionProject(source);
    require(json.contains("automationLinks") && alien::parseSessionProject(json, parsed, error), "links are written and read");
    require(parsed.automationLinks == source.automationLinks, "pooled clips and both kinds of stamp round-trip exactly");
    auto old = juce::JSON::parse(json); old.getDynamicObject()->setProperty("version", 134);
    require(!alien::parseSessionProject(juce::JSON::toString(old), parsed, error), "a format 134 file cannot hold linked clips");
    auto bad = juce::JSON::parse(json);
    auto* stamps = bad.getProperty("automationLinks", {}).getProperty("stamps", {}).getArray();
    require(stamps != nullptr && stamps->size() == 2, "stamps to damage");
    stamps->getReference(0).getDynamicObject()->setProperty("clip", "Missing");
    require(!alien::parseSessionProject(juce::JSON::toString(bad), parsed, error), "a stamp of a clip that is not pooled is refused");
    source.automationLinks.stamps[0].clip = "Missing";
    require(alien::serializeSessionProject(source).isEmpty(), "such links cannot be saved");
    std::cout << "PASS: linked automation is saved" << std::endl;
}

// PARITY-09 (format 78): a track's MIDI FX chain is saved with the track and restored exactly.
static void midiFxFormatTests() {
    using namespace alien::midifx;
    alien::SessionProjectData source;
    ChainSettings chain;
    auto arp = Device::make(Kind::arpeggiator); arp.param[0] = 5; arp.param[1] = 2; arp.param[2] = 3;
    auto scale = Device::make(Kind::scale); scale.param[0] = 7; scale.param[1] = 4; scale.enabled = false;
    auto echo = Device::make(Kind::noteEcho); echo.param[0] = 5; echo.param[1] = 1; echo.param[2] = 65; echo.param[3] = -5;
    require(chain.add(Device::make(Kind::chord)) && chain.add(arp) && chain.add(scale) && chain.add(Device::make(Kind::noteLength))
            && chain.add(echo), "test chain");
    source.trackSettings[1].midiFx = chain;
    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    alien::SessionProjectData restored;
    require(alien::parseSessionProject(json, restored, error) && restored.trackSettings[1].midiFx == chain,
            "format 78 restores a track's MIDI FX chain: its devices, order, on/off and numbers");
    require(restored.trackSettings[0].midiFx.empty() && restored.trackSettings[0].midiFx == ChainSettings{},
            "a track with no chain saves none");
    require(json.contains("\"midiFx\"") && juce::JSON::parse(json).getProperty("version", 0) == juce::var(alien::sessionProjectFormatVersion),
            "the chain is written in the current project format");
    // An older project has no chain, and a chain in a project from before the format is not read.
    auto older = juce::JSON::parse(json);
    older.getDynamicObject()->setProperty("version", 77);
    alien::SessionProjectData olderRestored;
    require(alien::parseSessionProject(juce::JSON::toString(older), olderRestored, error) && olderRestored.trackSettings[1].midiFx.empty(),
            "format 77 projects open with no MIDI FX");
    // Bad chains are refused whole.
    const auto refuses = [&](const std::function<void(juce::DynamicObject&)>& corrupt, const char* why) {
        auto bad = juce::JSON::parse(json);
        auto* tracks = bad.getDynamicObject()->getProperty("trackSettings").getArray();
        auto* devices = (*tracks)[1].getDynamicObject()->getProperty("midiFx").getArray();
        corrupt(*(*devices)[0].getDynamicObject());
        alien::SessionProjectData target;
        require(!alien::parseSessionProject(juce::JSON::toString(bad), target, error), why);
    };
    refuses([](juce::DynamicObject& d) { d.setProperty("kind", "flanger"); }, "an unknown MIDI FX device is refused");
    refuses([](juce::DynamicObject& d) { d.setProperty("params", juce::Array<juce::var>{0.0}); }, "the wrong number of numbers is refused");
    refuses([](juce::DynamicObject& d) { d.setProperty("params", juce::Array<juce::var>{99.0, 0.0}); }, "a number out of range is refused");
    refuses([](juce::DynamicObject& d) { d.setProperty("params", juce::Array<juce::var>{0.5, 0.0}); }, "a fraction for a whole-number parameter is refused");
    refuses([](juce::DynamicObject& d) { d.setProperty("on", 1); }, "an on/off that is not a boolean is refused");
    {
        auto bad = juce::JSON::parse(json);
        auto* tracks = bad.getDynamicObject()->getProperty("trackSettings").getArray();
        juce::Array<juce::var> tooMany;
        for (int i = 0; i < maxDevices + 1; ++i) tooMany.add(alien::midiFxToVar(chain)[0]);
        (*tracks)[1].getDynamicObject()->setProperty("midiFx", tooMany);
        alien::SessionProjectData target;
        require(!alien::parseSessionProject(juce::JSON::toString(bad), target, error), "more devices than a chain holds is refused");
    }
}

static void mixLaneFormatTests() {
    using namespace alien::automation;
    alien::SessionProjectData source;
    source.timeline.mixLanes.push_back({MixStage::master, 0, Parameter::volume, true, {{0, 1.5f, Curve::linear}, {480, 3.0f, Curve::hold}}, WriteMode::read});
    source.timeline.mixLanes.push_back({MixStage::returnTrack, 0, Parameter::pan, true, {{0, -0.5f, Curve::linear}}, WriteMode::read});
    source.timeline.mixLanes.push_back({MixStage::bus, 1, Parameter::volume, false, {{240, 1.25f, Curve::linear}}, WriteMode::read});
    require(source.timeline.valid(), "the mixer lanes are valid");
    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    alien::SessionProjectData restored;
    require(alien::parseSessionProject(json, restored, error) && restored.timeline.mixLanes == source.timeline.mixLanes,
            "mixer lanes round-trip with their strip, parameter, points and enable");
    require(json.contains("mixAutomation") && !alien::serializeSessionProject(alien::SessionProjectData{}).contains("mixAutomation"),
            "mixer lanes are written only when the Song has one");
    auto bad = source.timeline;
    bad.mixLanes.push_back(bad.mixLanes[0]);
    require(!bad.valid(), "a second lane for one strip and parameter is refused");
    bad = source.timeline; bad.mixLanes[0].points[0].value = 4.5f;
    require(!bad.valid(), "a master volume past the fader's limit is refused");
    bad = source.timeline; bad.mixLanes.push_back({MixStage::master, 0, Parameter::pan, true, {}, WriteMode::read});
    require(!bad.valid(), "the master has no pan lane");
    bad = source.timeline; bad.mixLanes.push_back({MixStage::bus, 8, Parameter::volume, true, {}, WriteMode::read});
    require(!bad.valid(), "a bus slot past the last is refused");
}

// PARITY-33, format 158: mute lanes and Channel Rack lanes.
static void channelLaneFormatTests() {
    using namespace alien::automation;
    alien::SessionProjectData source;
    MixLane channel{MixStage::channel, 0, Parameter::volume, true, {{0, 0.5f, Curve::linear}}, WriteMode::read};
    channel.channel = 9;
    MixLane mute = channel; mute.parameter = Parameter::mute; mute.points = {{0, 1.0f, Curve::hold}};
    source.timeline.mixLanes = {channel, mute, {MixStage::bus, 1, Parameter::mute, true, {{0, 1.0f, Curve::hold}}, WriteMode::read}};
    source.timeline.automationLanes.push_back({0, Parameter::mute, true, {{0, 1.0f, Curve::hold}}, WriteMode::read});
    source.timeline.parameterLanes.push_back({{5, bypassParameterId}, true, {{0, 1.0f, Curve::hold}}});
    require(source.timeline.valid(), "the lanes are valid");
    juce::String error;
    alien::SessionProjectData restored;
    require(alien::parseSessionProject(alien::serializeSessionProject(source), restored, error)
            && restored.timeline.mixLanes == source.timeline.mixLanes && restored.timeline.automationLanes == source.timeline.automationLanes
            && restored.timeline.parameterLanes == source.timeline.parameterLanes, "channel, mute and bypass lanes round-trip");
    auto bad = source.timeline; bad.mixLanes[0].channel = 0;
    require(!bad.valid(), "a channel lane names its channel");
    bad = source.timeline; bad.mixLanes.push_back(bad.mixLanes[0]);
    require(!bad.valid(), "one lane per channel and parameter");
    bad = source.timeline; bad.parameterLanes[0].points[0].value = 0.5f;
    require(!bad.valid(), "a bypass lane holds only 0 and 1");
}

// REQ-33 (format 167): a Chord device's mode and custom shape are saved; one with a fixed shape writes two numbers.
static void chordDeviceFormatTests() {
    using namespace alien::midifx;
    alien::SessionProjectData source;
    auto own = Device::make(Kind::chord);
    own.param[2] = static_cast<float>(chordCustom); own.param[3] = 7.0f; own.param[4] = 14.0f;
    ChainSettings chain;
    require(chain.add(own) && chain.add(Device::make(Kind::chord)), "a custom and a plain Chord device");
    source.trackSettings[0].midiFx = chain;
    alien::SessionProjectData restored;
    juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(source), restored, error) && restored.trackSettings[0].midiFx == chain,
            "both come back as they were");
    const auto saved = alien::midiFxToVar(chain);
    require(saved[0]["params"].size() == paramCount && saved[1]["params"].size() == 2, "a fixed shape is written as before");
}

static void midiFxLaneFormatTests() {
    using namespace alien::midifx;
    alien::SessionProjectData source;
    ChainSettings chain;
    require(chain.add(Device::make(Kind::chord)) && chain.add(Device::make(Kind::pitch)), "lane test chain");
    source.trackSettings[1].midiFx = chain;
    alien::automation::MidiFxLane lane;
    lane.track = 1; lane.device = chain.devices[1].id; lane.param = 0;
    lane.points = {{0, 0.25f, alien::automation::Curve::linear}, {480, 0.75f, alien::automation::Curve::hold}};
    source.timeline.midiFxLanes.push_back(lane);
    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    alien::SessionProjectData restored;
    require(alien::parseSessionProject(json, restored, error) && restored.timeline.midiFxLanes == source.timeline.midiFxLanes,
            "a MIDI FX lane round-trips with its device id, parameter and points");
    require(restored.trackSettings[1].midiFx.devices[1].id == chain.devices[1].id, "a device keeps its id through save and load");
    require(json.contains("midiFxAutomation"), "the lane is written");
    require(!alien::serializeSessionProject(alien::SessionProjectData{}).contains("midiFxAutomation"), "a Song with no MIDI FX lane writes none");
    const auto refuses = [&](const std::function<void(juce::DynamicObject&)>& corrupt, const char* why) {
        auto bad = juce::JSON::parse(json);
        auto* lanes = bad.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("midiFxAutomation").getArray();
        corrupt(*(*lanes)[0].getDynamicObject());
        alien::SessionProjectData target;
        require(!alien::parseSessionProject(juce::JSON::toString(bad), target, error), why);
    };
    refuses([](juce::DynamicObject& o) { o.setProperty("device", 9); }, "a lane naming a device the chain lacks is refused");
    refuses([](juce::DynamicObject& o) { o.setProperty("param", 7); }, "a lane naming a parameter no device has is refused");
    refuses([](juce::DynamicObject& o) { o.setProperty("track", 99); }, "a lane on a track that does not exist is refused");
    refuses([](juce::DynamicObject& o) { o.setProperty("device", 0); }, "device 0 is refused");
}

static void slotMixFormatChecks() {
    auto source = std::make_unique<alien::SessionProjectData>();
    source->masterPlugins.effects.emplace_back(R"(<PLUGIN name="Slot mix test" format="VST3"/>)", juce::String{});
    source->masterPlugins.effects[0].wet = 0.35f;
    auto restored = std::make_unique<alien::SessionProjectData>();
    juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(*source), *restored, error)
            && restored->masterPlugins.effects.size() == 1 && restored->masterPlugins.effects[0].wet == 0.35f,
            "host mix round-trips through a project file");
    auto object = alien::pluginToVar(source->masterPlugins.effects[0]);
    object.getDynamicObject()->removeProperty("hostWet");
    alien::PluginState legacy;
    require(alien::pluginFromVar(object, legacy) && legacy.wet == 1.0f, "old effects default to fully wet");
    object.getDynamicObject()->setProperty("hostWet", 1.25);
    require(!alien::pluginFromVar(object, legacy), "the reader rejects an invalid wet amount");
}
static void instrumentAuxFormatChecks() {
    auto source = std::make_unique<alien::SessionProjectData>();
    require(source->trackRegistry.synchronize(source->trackOwners()), "prepare the stable track identities");
    const auto sender = source->trackRegistry.idFor({alien::TrackRole::session, 1});
    source->trackSettings[1].auxInput = {sender, 2};
    auto restored = std::make_unique<alien::SessionProjectData>();
    juce::String error;
    const auto json = alien::serializeSessionProject(*source);
    require(alien::parseSessionProject(json, *restored, error)
            && restored->trackSettings[1].auxInput == source->trackSettings[1].auxInput,
            "the destination saves and reopens with the sender's stable identity");
    source->trackSettings[1].auxInput.source = source->trackRegistry.idFor({alien::TrackRole::session, 2});
    require(alien::serializeSessionProject(*source).isEmpty(), "a project cannot route an auxiliary bus to its source track");
}

static void manyEffectsFormatChecks() {
    auto source = std::make_unique<alien::SessionProjectData>();
    for (int i = 0; i < alien::maxEffectSlots; ++i) {
        source->masterPlugins.effects.emplace_back(R"(<PLUGIN name="Many FX test" format="VST3"/>)", juce::String{});
        source->masterPlugins.effects.back().instanceId = static_cast<std::uint64_t>(i + 1);
        source->masterPlugins.effects.back().wet = i % 2 == 0 ? 1.0f : 0.25f;
    }
    auto restored = std::make_unique<alien::SessionProjectData>();
    juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(*source), *restored, error) && restored->masterPlugins.effects.size() == 32
            && restored->masterPlugins.effects[31].wet == 0.25f && restored->masterPlugins == source->masterPlugins, "a rack of 32 FX round-trips through a project file");
    source->masterPlugins.effects.emplace_back(R"(<PLUGIN name="One too many" format="VST3"/>)", juce::String{});
    source->masterPlugins.effects.back().instanceId = 33;
    require(!source->valid(), "33 FX in a rack is not a valid project");
    // A file that says it is format 102 cannot hold more than eight FX in a rack.
    source->masterPlugins.effects.resize(9);
    auto text = alien::serializeSessionProject(*source);
    auto parsed = juce::JSON::parse(text);
    require(parsed.getDynamicObject() != nullptr, "the project is a JSON object");
    parsed.getDynamicObject()->setProperty("version", 102);
    require(!alien::parseSessionProject(juce::JSON::toString(parsed), *restored, error), "nine FX in a format 102 file are refused");
    parsed.getDynamicObject()->setProperty("version", alien::sessionProjectFormatVersion);
    require(alien::parseSessionProject(juce::JSON::toString(parsed), *restored, error) && restored->masterPlugins.effects.size() == 9, "nine FX load in the current format");
}
static void macroLfoFormatChecks() {
    auto source = std::make_unique<alien::SessionProjectData>();
    auto& lfo = source->masterPlugins.macros[2].lfo;
    lfo.on = true; lfo.shape = static_cast<int>(alien::LfoShape::triangle); lfo.sync = false; lfo.rate = 2.5f;
    lfo.division = 4; lfo.depth = 0.75f; lfo.phase = 0.25f;
    auto restored = std::make_unique<alien::SessionProjectData>();
    juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(*source), *restored, error) && restored->masterPlugins.macros[2].lfo == lfo
            && restored->masterPlugins == source->masterPlugins, "a macro LFO round-trips through a project file");
    auto parsed = juce::JSON::parse(alien::serializeSessionProject(*source));
    require(parsed.getDynamicObject() != nullptr, "the project is a JSON object");
    parsed.getDynamicObject()->setProperty("version", 103);
    require(!alien::parseSessionProject(juce::JSON::toString(parsed), *restored, error), "a macro LFO in a format 103 file is refused");
    source->masterPlugins.macros[2].lfo.depth = 2.0f;
    require(!source->valid(), "an LFO depth above 1 is not a valid project");
    auto plain = std::make_unique<alien::SessionProjectData>();
    plain->masterPlugins.macros[0].value = 0.5f;
    parsed = juce::JSON::parse(alien::serializeSessionProject(*plain));
    parsed.getDynamicObject()->setProperty("version", 103);
    require(alien::parseSessionProject(juce::JSON::toString(parsed), *restored, error), "a macro with no LFO still loads from format 103");
}
static void macroFollowerFormatChecks() {
    auto source = std::make_unique<alien::SessionProjectData>();
    auto& f = source->masterPlugins.macros[4].follower;
    f.on = true; f.source = 0x0123456789abcdefULL; f.attackMs = 4.0f; f.releaseMs = 321.0f; f.depth = -0.75f; f.gain = 3.0f;
    auto restored = std::make_unique<alien::SessionProjectData>();
    juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(*source), *restored, error) && restored->masterPlugins.macros[4].follower == f
            && restored->masterPlugins == source->masterPlugins, "a macro envelope follower round-trips through a project file");
    auto parsed = juce::JSON::parse(alien::serializeSessionProject(*source));
    parsed.getDynamicObject()->setProperty("version", 104);
    require(!alien::parseSessionProject(juce::JSON::toString(parsed), *restored, error), "a macro envelope follower in a format 104 file is refused");
    {   // format 107: the response curve and threshold
        source->masterPlugins.macros[4].follower.curve = -0.6f; source->masterPlugins.macros[4].follower.threshold = 0.3f;
        const auto shapedJson = alien::serializeSessionProject(*source);
        require(alien::parseSessionProject(shapedJson, *restored, error) && restored->masterPlugins.macros[4].follower == source->masterPlugins.macros[4].follower
                && restored->masterPlugins.macros[4].follower.curve == -0.6f, "a follower's curve and threshold round-trip through a project file");
        auto old106 = juce::JSON::parse(shapedJson); old106.getDynamicObject()->setProperty("version", 106);
        require(!alien::parseSessionProject(juce::JSON::toString(old106), *restored, error), "a follower curve in a format 106 file is refused");
        auto plain105 = juce::JSON::parse(alien::serializeSessionProject(*[&] { auto p = std::make_unique<alien::SessionProjectData>(*source); p->masterPlugins.macros[4].follower.curve = 0; p->masterPlugins.macros[4].follower.threshold = 0; return p; }()));
        plain105.getDynamicObject()->setProperty("version", 106);
        require(alien::parseSessionProject(juce::JSON::toString(plain105), *restored, error) && restored->masterPlugins.macros[4].follower.curve == 0.0f, "a straight follower loads from format 106");
        source->masterPlugins.macros[4].follower.curve = 0; source->masterPlugins.macros[4].follower.threshold = 0;
    }
    source->masterPlugins.macros[4].follower.source = 0;
    require(!source->valid(), "a follower that is on needs a track");
    auto plain = std::make_unique<alien::SessionProjectData>();
    plain->masterPlugins.macros[0].lfo.on = true;
    parsed = juce::JSON::parse(alien::serializeSessionProject(*plain));
    parsed.getDynamicObject()->setProperty("version", 104);
    require(alien::parseSessionProject(juce::JSON::toString(parsed), *restored, error), "a macro with only an LFO still loads from format 104");
}
// PARITY-29 part 2 (format 106): a clip's live groove survives save and load, and an older format refuses it.
static void clipGrooveProjectTests() {
    alien::SessionProjectData source, loaded;
    auto pattern = std::make_shared<alien::PianoRollPattern>();
    pattern->loopSteps = 16;
    pattern->add(60, 1.0, 1.0);
    pattern->groove.grid[1] = {30, -0.25};
    pattern->groove.timing = 80; pattern->groove.velocity = 60; pattern->groove.random = 10; pattern->groove.amount = 90; pattern->groove.seed = 5;
    source.clips[0][0].pattern = pattern;
    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, loaded, error), "a project with a clip groove loads");
    require(loaded.clips[0][0].pattern->groove == pattern->groove, "the clip groove survives save and load");
    require(loaded.clips[0][0].pattern->notes[0].startStep == 1.0, "the notes are as written");
    const juce::String current(alien::sessionProjectFormatVersion);
    auto old = json.replace("\"version\": " + current, "\"version\": 105").replace("\"version\":" + current, "\"version\":105");
    alien::SessionProjectData refused;
    require(old != json && !alien::parseSessionProject(old, refused, error), "format 105 refuses a clip groove");
    alien::SessionProjectData plain, plainLoaded;
    require(alien::parseSessionProject(alien::serializeSessionProject(plain), plainLoaded, error) && plainLoaded.clips[0][0].pattern->groove == alien::ClipGroove{}, "a clip without a groove loads as before");
}

// Format 114: channel pressure and program change points survive save and load, and an older format refuses them.
static void clipPressureProgramProjectTests() {
    alien::SessionProjectData source, loaded;
    auto pattern = std::make_shared<alien::PianoRollPattern>();
    pattern->add(60, 1.0, 1.0);
    require(pattern->setControllerPoint({0, alien::MidiControllerPoint::programChange, 12})
            && pattern->setControllerPoint({240, alien::MidiControllerPoint::channelPressure, 90}), "new lane points");
    source.clips[0][0].pattern = pattern;
    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, loaded, error) && loaded.clips[0][0].pattern->controllers == pattern->controllers,
            "pressure and program points survive save and load");
    const juce::String current(alien::sessionProjectFormatVersion);
    auto old = json.replace("\"version\": " + current, "\"version\": 113").replace("\"version\":" + current, "\"version\":113");
    alien::SessionProjectData refused;
    require(old != json && !alien::parseSessionProject(old, refused, error), "format 113 refuses the new lane points");
}

// Format 156: key pressure points survive save and load, and an older format refuses them.
static void clipKeyPressureProjectTests() {
    alien::SessionProjectData source, loaded;
    auto pattern = std::make_shared<alien::PianoRollPattern>();
    pattern->add(60, 1.0, 1.0);
    require(pattern->setControllerPoint({0, alien::MidiControllerPoint::polyPressure(60), 33})
            && pattern->setControllerPoint({240, alien::MidiControllerPoint::polyPressure(127), 127}), "key pressure points");
    source.clips[0][0].pattern = pattern;
    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, loaded, error) && loaded.clips[0][0].pattern->controllers == pattern->controllers,
            "key pressure points survive save and load");
    const juce::String current(alien::sessionProjectFormatVersion);
    auto old = json.replace("\"version\": " + current, "\"version\": 155").replace("\"version\":" + current, "\"version\":155");
    alien::SessionProjectData refused;
    require(old != json && !alien::parseSessionProject(old, refused, error), "format 155 refuses key pressure points");
}

// PARITY-32 part 3 (format 108): track folders survive save and load; damage and older formats are refused.
static void trackFolderProjectTests() {
    alien::SessionProjectData source, loaded;
    juce::String error;
    require(source.trackRegistry.synchronize(source.trackOwners()), "prepare the stable track identities");
    const auto t0 = source.trackRegistry.idFor({alien::TrackRole::session, 1});
    const auto t1 = source.trackRegistry.idFor({alien::TrackRole::session, 2});
    const auto t2 = source.trackRegistry.idFor({alien::TrackRole::session, 3});
    const auto id = source.trackFolders.create("Drums", {t0, t1});
    source.trackFolders.create("Keys", {t2});
    source.trackFolders.setCollapsed(id, true);
    require(source.valid(), "a project with folders is valid");
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, loaded, error) && loaded.trackFolders == source.trackFolders,
            "folders, their names, members and collapsed state round-trip");
    require(loaded.trackFolders.hidden(t1) && !loaded.trackFolders.hidden(t0), "a collapsed folder still hides its later members after loading");

    auto old = juce::JSON::parse(json); old.getDynamicObject()->setProperty("version", 107);
    require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error), "a format 107 file with folders is refused");
    auto damaged = juce::JSON::parse(json);
    damaged.getDynamicObject()->getProperty("trackFolders").getDynamicObject()->setProperty("next", 1);
    require(!alien::parseSessionProject(juce::JSON::toString(damaged), loaded, error), "a folder id at or above the next id is refused");
    auto unknown = std::make_unique<alien::SessionProjectData>(source);
    unknown->trackFolders.create("Ghost", {alien::TrackId{999999}});
    require(!unknown->valid(), "a folder naming a track the project lacks is invalid");
    alien::SessionProjectData plain, plainLoaded;
    require(alien::parseSessionProject(alien::serializeSessionProject(plain), plainLoaded, error) && plainLoaded.trackFolders.empty(),
            "a project without folders loads with none");
}

static void midiEnvelopeFormatChecks() {
    alien::SessionProjectData source, loaded;
    alien::PianoRollPattern pattern;
    pattern.velocityEnvelope.points = {{0, .5f}, {960, 1.2f}};
    pattern.ccEnvelope.points = {{0, 0.0f}, {480, 1.0f}};
    pattern.ccEnvelope.repeat = 960;
    source.clips[0][0].pattern = pattern;
    source.clips[0][0].link = 23;
    source.clips[0][1].pattern = pattern;
    source.clips[0][1].link = 23;
    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    require(alien::parseSessionProject(json, loaded, error)
        && loaded.clips[0][0].pattern->velocityEnvelope == pattern.velocityEnvelope
        && loaded.clips[0][1].pattern->ccEnvelope == pattern.ccEnvelope, "MIDI envelopes round-trip in linked cells");
    auto old = juce::JSON::parse(json);
    old.getDynamicObject()->setProperty("version", 128);
    require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error), "older formats refuse source MIDI modulation envelopes");
    auto other = source;
    pattern.ccController = 74;
    other.clips[0][0].pattern = pattern;
    other.clips[0][1].pattern = pattern;
    const auto otherJson = alien::serializeSessionProject(other);
    require(alien::parseSessionProject(otherJson, loaded, error) && loaded.clips[0][0].pattern->ccController == 74,
            "a clip envelope's controller round-trips");
    auto older = juce::JSON::parse(otherJson);
    older.getDynamicObject()->setProperty("version", 139);
    require(!alien::parseSessionProject(juce::JSON::toString(older), loaded, error), "format 139 refuses another controller");
    pattern.ccController = 1;
    auto invalid = source;
    pattern.ccEnvelope.points[0].value = .5f;
    invalid.clips[0][1].pattern = pattern;
    require(!invalid.valid(), "linked clips with divergent MIDI envelopes are refused");
}

int main() {
    midiEnvelopeFormatChecks();
    macroFollowerFormatChecks();
    macroLfoFormatChecks();
    manyEffectsFormatChecks();
    instrumentAuxFormatChecks();
    slotMixFormatChecks();
    midiFxLaneFormatTests();
    mixLaneFormatTests();
    channelLaneFormatTests();
    midiFxFormatTests();
    chordDeviceFormatTests();
    exportSettingsFormatTests();
    masteringSettingsFormatTests();
    syncSourceFormatTests();
    automationLinksFormatTests();
    chordFormatTests();
    sectionFormatTests();
    projectScaleSerializationTests();
    projectTuningSerializationTests();
    noteExpressionSerializationTests();
    {
        alien::SessionProjectData source;
        alien::PianoRollPattern points;
        require(points.setControllerPoint({17, 64, 127}) && points.setControllerPoint({38, 128, 9001}),
                "controller-only Session clip fixture");
        source.clips[0][0].pattern = points;
        alien::SessionProjectData restored;
        juce::String error;
        require(alien::parseSessionProject(alien::serializeSessionProject(source), restored, error),
                "project containing controller points reopens");
        const alien::PianoRollPattern& clip = restored.clips[0][0].pattern;
        require(clip.notes.empty() && clip.controllers == points.controllers,
                "controller-only clip preserves time, controller, and value");
    }
    drumSliceProjectTests();
    drumPadSoundProjectTests();
    padVst3ProjectTests();
    capacityRefusalTests();
    songRowFormatTests();
    denseSongFormatTests();
    clipPitchFormatChecks();
    warpFormatChecks();
    freezeFormatTests();
    linkedFolderFormatTests();
    midiEffectFormatTests();
    takeFormatTests(); trackVersionFormatTests(); clipEnvelopeFormatTests();
    fractionalTempoFormatTests();
    tempoMapFormatTests();
    meterFormatTests();
    automationFormatTests();
    controllerMappingFormatTests();
    recordingSettingsFormatTests();
    capacityLimitTests();
    parkedAudioTests(); masterVolumeFormatTests();
    pluginStateLimitTests();
    parameterPersistenceTests();
    portableProjectTests();
    clipGrooveProjectTests();
    clipPressureProgramProjectTests();
    clipKeyPressureProjectTests();
    trackFolderProjectTests();
    alien::SessionProjectData source;
    source.launchQuantizationSteps = 4;
    source.selectedTrack = 2;
    source.selectedScene = 3;
    source.bpm = 137;
    source.synthPreset = 2;
    source.drumPaths[2][7] = "C:/Drums/snare.wav";
    source.trackSettings[0] = {1, 0.5f, -0.75f, true, false};
    source.trackSettings[3] = {2, 1.5f, 0.5f, false, true, 1};
    source.trackSettings[0].midiOut = {"midi-device-1", "External Synth", 3, false, true, 12.5};
    source.trackSettings[2].midiInputSource = 5; source.trackSettings[2].midiInputChannel = 2;
    source.trackSettings[1].armed = true; source.trackSettings[1].input = 2; source.trackSettings[1].stereoInput = true;
    source.trackSettings[1].monitor = static_cast<int>(alien::InputMonitor::off);
    source.stepPattern = {true, false, true, false, false, true, false, false,
        true, false, false, true, false, false, true, false};
    source.stepPitches = {36, 48, 60, 72, 84, 96, 108, 120,
        57, 59, 61, 63, 65, 67, 69, 71};
    source.stepVelocities = {1, 8, 16, 24, 32, 40, 48, 56,
        64, 72, 80, 88, 96, 104, 112, 127};
    auto& midi = source.clips[1][2];
    alien::PianoRollPattern midiNotes;
    midiNotes.loopSteps = 128;
    require(midiNotes.add(67, 7.25, 2.5, 0.63f, 0.42f) != 0,
        "test pattern contains a valid note");
    midiNotes.notes.front().performance = {9, 18, true};
    midi.pattern = midiNotes;
    auto& audio = source.clips[3][1];
    alien::PianoRollPattern audioNotes;
    audioNotes.add(48, 0.0, 4.0);
    audio.pattern = audioNotes;
    audio.audioFilePath = "C:\\Music\\Ambient \"take\".mp3";
    alien::timeline::Region edited;
    edited.row = 1; edited.source = 3; edited.start = 0; edited.length = alien::timeline::ticksPerBar;
    edited.audioOffset = 0.25; edited.gain = 1.5; edited.fadeIn = 120; edited.fadeOut = 240;
    edited.loopSource = true; edited.reversed = true; edited.crossfade = 360;
    require(source.timeline.place(edited), "test project contains a non-destructively edited audio region");

    juce::String error;
    const auto json = alien::serializeSessionProject(source);
    {
        alien::SessionProjectData restoredTarget;
        require(alien::parseSessionProject(json, restoredTarget, error)
            && restoredTarget.trackSettings[0].midiOut == source.trackSettings[0].midiOut
            && restoredTarget.trackSettings[2].midiInputSource == 5 && restoredTarget.trackSettings[2].midiInputChannel == 2,
            "format 74 saves and restores per-track MIDI input port and channel routes alongside format 73 note mappings");
        auto previousFormat = juce::JSON::parse(json);
        previousFormat.getDynamicObject()->setProperty("version", 72);
        require(alien::parseSessionProject(juce::JSON::toString(previousFormat), restoredTarget, error)
            && restoredTarget.trackSettings[2].midiInputSource == -1 && restoredTarget.trackSettings[2].midiInputChannel == 0,
            "format 72 projects open with the default unrestricted MIDI input route");
        auto legacyTarget = juce::JSON::parse(json);
        legacyTarget.getDynamicObject()->setProperty("version", 60);
        auto* legacyTracks = legacyTarget.getDynamicObject()->getProperty("trackSettings").getArray();
        (*legacyTracks)[0].getDynamicObject()->removeProperty("midiOut");
        require(alien::parseSessionProject(juce::JSON::toString(legacyTarget), restoredTarget, error)
            && restoredTarget.trackSettings[0].midiOut.deviceIdentifier.isEmpty(),
            "format 60 projects open with MIDI output disabled");
        {
            auto timecoded = source;
            timecoded.trackSettings[0].midiOut.sendTimecode = true;
            const auto timecodedJson = alien::serializeSessionProject(timecoded);
            require(alien::parseSessionProject(timecodedJson, restoredTarget, error)
                && restoredTarget.trackSettings[0].midiOut.sendTimecode, "format 144 saves and restores MIDI timecode output");
            auto older = juce::JSON::parse(timecodedJson);
            older.getDynamicObject()->setProperty("version", 143);
            require(!alien::parseSessionProject(juce::JSON::toString(older), restoredTarget, error),
                "a format 143 project cannot carry MIDI timecode output");
        }
        auto invalidTarget = juce::JSON::parse(json);
        auto* invalidTracks = invalidTarget.getDynamicObject()->getProperty("trackSettings").getArray();
        (*invalidTracks)[0].getDynamicObject()->getProperty("midiOut").getDynamicObject()->setProperty("channel", 17);
        require(!alien::parseSessionProject(juce::JSON::toString(invalidTarget), restoredTarget, error),
            "format 62 refuses an out-of-range MIDI output channel");
        auto invalidInput = juce::JSON::parse(json);
        auto* tracks = invalidInput.getDynamicObject()->getProperty("trackSettings").getArray();
        (*tracks)[2].getDynamicObject()->setProperty("midiInputSource", 16);
        require(!alien::parseSessionProject(juce::JSON::toString(invalidInput), restoredTarget, error),
            "format 74 refuses an out-of-range MIDI input source");
    }
    require(json.isNotEmpty(), "valid project serializes to JSON");
    outOfRangeNumberTests();
    damagedNumberSweep(json);
    alien::SessionProjectData restored;
    require(alien::parseSessionProject(json, restored, error), "serialized project parses");
    require(error.isEmpty() && restored.valid(), "loaded project passes model validation");
    const alien::PianoRollPattern& restoredPerformance = restored.clips[1][2].pattern;
    require(!restoredPerformance.notes.empty()
        && restoredPerformance.notes.front().performance == alien::NotePerformance{9, 18, true},
        "project format saves slide, MIDI colour channel and velocity deviation");

    const auto& restoredEdit = restored.timeline.regions.front();
    require(restoredEdit.audioOffset == 0.25 && restoredEdit.gain == 1.5 && restoredEdit.fadeIn == 120
        && restoredEdit.fadeOut == 240 && restoredEdit.loopSource && restoredEdit.reversed && restoredEdit.crossfade == 360,
        "non-destructive audio edits round-trip in the current project format");
    auto missingEdit = juce::JSON::parse(json);
    auto* missingRegion = missingEdit.getDynamicObject()->getProperty("timeline").getDynamicObject()
        ->getProperty("regions").getArray()->getReference(0).getDynamicObject();
    missingRegion->setProperty("crossfade", "long");
    require(!alien::parseSessionProject(juce::JSON::toString(missingEdit), restored, error),
        "a crossfade that is not a whole number of ticks is rejected");
    missingRegion->setProperty("crossfade", (juce::int64) (2 * alien::timeline::ticksPerBar));
    require(!alien::parseSessionProject(juce::JSON::toString(missingEdit), restored, error),
        "a crossfade longer than its region is rejected");
    missingRegion->removeProperty("crossfade");
    missingEdit.getDynamicObject()->setProperty("version", 10);
    require(alien::parseSessionProject(juce::JSON::toString(missingEdit), restored, error)
        && restored.timeline.regions.front().crossfade == 0 && restored.timeline.regions.front().fadeIn == 120,
        "version 10 regions, saved before crossfades, load without one");
    missingEdit.getDynamicObject()->setProperty("version", alien::sessionProjectFormatVersion);
    missingRegion->removeProperty("fadeOut");
    require(!alien::parseSessionProject(juce::JSON::toString(missingEdit), restored, error),
        "a current project missing audio edit metadata is rejected");
    missingRegion->removeProperty("gain"); missingRegion->removeProperty("fadeIn");
    missingRegion->removeProperty("loopSource"); missingRegion->removeProperty("reversed");
    missingEdit.getDynamicObject()->setProperty("version", 8);
    require(alien::parseSessionProject(juce::JSON::toString(missingEdit), restored, error)
        && restored.timeline.regions.front().gain == 1.0 && restored.timeline.regions.front().fadeOut == 0,
        "version 8 regions without audio edit metadata migrate to safe defaults");
    require(restored.launchQuantizationSteps == 4 && restored.selectedTrack == 2
        && restored.selectedScene == 3 && restored.bpm == 137 && restored.synthPreset == 2
        && restored.stepPattern == source.stepPattern
        && restored.stepPitches == source.stepPitches
        && restored.stepVelocities == source.stepVelocities,
        "tempo, synth preset, sequencer steps, pitch, velocity and launch/editor settings round-trip");
    require(restored.trackSettings[0].preset == 1 && restored.trackSettings[0].gain == 0.5f
        && restored.trackSettings[0].pan == -0.75f && restored.trackSettings[0].mute
        && restored.trackSettings[3].preset == 2 && restored.trackSettings[3].solo,
        "independent track sound and mixer settings round-trip");
    auto invalidTracks = juce::JSON::parse(json);
    auto* tracks = invalidTracks.getDynamicObject()->getProperty("trackSettings").getArray();
    (*tracks)[0].getDynamicObject()->setProperty("gain", -1.0);
    require(!alien::parseSessionProject(juce::JSON::toString(invalidTracks), restored, error)
        && restored.trackSettings[0].gain == 0.5f, "bad mixer data leaves destination unchanged");
    require(restored.trackSettings[3].instrument == 1 && restored.drumPaths[2][7] == source.drumPaths[2][7], "drum instrument and pads round-trip");
    {
        alien::SessionProjectData reloaded;
        require(alien::parseSessionProject(json, reloaded, error) && reloaded.trackSettings[1].armed && reloaded.trackSettings[1].input == 2
            && reloaded.trackSettings[1].stereoInput && reloaded.trackSettings[1].monitor == static_cast<int>(alien::InputMonitor::off)
            && !reloaded.trackSettings[0].armed && reloaded.trackSettings[0].monitor == static_cast<int>(alien::InputMonitor::automatic),
            "track arm, input and monitoring round-trip");
        auto older = juce::JSON::parse(json);
        auto* olderTrack = older.getDynamicObject()->getProperty("trackSettings").getArray()->getReference(1).getDynamicObject();
        for (const auto* key : {"armed", "input", "stereoInput", "monitor"}) olderTrack->removeProperty(key);
        require(alien::parseSessionProject(juce::JSON::toString(older), reloaded, error) && !reloaded.trackSettings[1].armed
            && reloaded.trackSettings[1].input == 0 && !reloaded.trackSettings[1].stereoInput
            && reloaded.trackSettings[1].monitor == static_cast<int>(alien::InputMonitor::automatic),
            "a project saved before track recording settings opens with the track disarmed on input 1, monitoring automatic");
        olderTrack->setProperty("monitor", 7);
        require(!alien::parseSessionProject(juce::JSON::toString(older), reloaded, error), "an unknown monitoring mode is rejected");
        olderTrack->setProperty("monitor", 0); olderTrack->setProperty("armed", "yes");
        require(!alien::parseSessionProject(juce::JSON::toString(older), reloaded, error), "a malformed arm state is rejected");
        olderTrack->setProperty("armed", true); olderTrack->setProperty("input", alien::maxTrackInputs);
        require(!alien::parseSessionProject(juce::JSON::toString(older), reloaded, error), "an input past the last one is rejected");
    }
    const alien::PianoRollPattern& restoredMidi = restored.clips[1][2].pattern;
    require(restoredMidi.loopSteps == 128 && restoredMidi.notes.size() == 1
        && restoredMidi.notes[0].pitch == 67 && restoredMidi.notes[0].startStep == 7.25
        && restoredMidi.notes[0].lengthSteps == 2.5
        && std::abs(restoredMidi.notes[0].velocity - 0.63f) < 1.0e-6f
        && std::abs(restoredMidi.notes[0].probability - 0.42f) < 1.0e-6f,
        "MIDI timing, pitch, velocity, probability and loop length round-trip");
    require(restored.clips[3][1].audioFilePath == audio.audioFilePath
        && restored.clips[3][1].pattern->notes.size() == 1,
        "audio source reference and the clip's underlying MIDI pattern round-trip");

    const auto projectFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienStudioProjectTest", ".alienstudio", false);
    require(projectFile.replaceWithText(json), "project JSON writes to a session file");
    alien::SessionProjectData fromDisk;
    require(alien::parseSessionProject(projectFile.loadFileAsString(), fromDisk, error)
        && fromDisk.clips[3][1].audioFilePath == audio.audioFilePath,
        "saved project file can be reopened with audio references intact");
    projectFile.deleteFile();

    const auto unchanged = restored.clips[1][2].pattern->notes[0].pitch;
    require(!alien::parseSessionProject("{ broken", restored, error)
        && error.isNotEmpty() && restored.clips[1][2].pattern->notes[0].pitch == unchanged,
        "malformed JSON fails without partially mutating the current project");
    auto future = juce::JSON::parse(json);
    future.getDynamicObject()->setProperty("version", alien::sessionProjectFormatVersion + 1);
    require(!alien::parseSessionProject(juce::JSON::toString(future), restored, error)
        && error.contains("version"), "unknown project versions are rejected");
    auto legacy = juce::JSON::parse(json);
    auto* legacyObject = legacy.getDynamicObject();
    legacyObject->setProperty("version", 1);
    legacyObject->removeProperty("stepPitches");
    legacyObject->removeProperty("stepVelocities");
    require(alien::parseSessionProject(juce::JSON::toString(legacy), restored, error)
        && restored.stepPitches[0] == 57 && restored.stepVelocities[0] == 102,
        "version 1 projects load with the original pitch and velocity defaults");
    for (const int version : {1, 2}) {
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", version);
        old.getDynamicObject()->removeProperty("trackSettings");
        require(alien::parseSessionProject(juce::JSON::toString(old), restored, error), "legacy project loads");
        for (const auto& track : restored.trackSettings)
            require(track.preset == source.synthPreset && track.gain == 1 && track.pan == 0
                && !track.mute && !track.solo, "legacy global preset migrates to every track");
    }
    source.stepPitches[0] = 128;
    require(alien::serializeSessionProject(source).isEmpty(),
        "out-of-range step pitch cannot be saved");
    source.stepPitches[0] = 57;
    source.stepVelocities[0] = 0;
    require(alien::serializeSessionProject(source).isEmpty(),
        "out-of-range step velocity cannot be saved");
    source.launchQuantizationSteps = 8;
    require(alien::serializeSessionProject(source).isEmpty(),
        "unsupported launch settings cannot be serialized");
    std::cout << "Session project serialization and validation passed\n";
}
