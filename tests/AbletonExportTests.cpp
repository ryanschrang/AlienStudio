// EXPORT-ALS: writing Ableton Live sets. What this app exports it must read back the same, and the set must agree
// with itself in the ways Live checks before it opens one.
#include "AbletonExport.h"
#include "AbletonImport.h"
#include <cstdlib>
#include <iostream>
#include <set>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien;
namespace fp = alien::foreign;
namespace dp = alien::dawproject;
namespace als = alien::ableton;

static const char* classId = "0123456789ABCDEF0123456789ABCDEF";

static int count(const juce::XmlElement* parent, const char* tag) {
    int n = 0;
    if (parent != nullptr)
        for (const auto* e : parent->getChildWithTagNameIterator(tag)) { juce::ignoreUnused(e); ++n; }
    return n;
}
static const juce::XmlElement* at(const juce::XmlElement* e, const char* path) {
    for (const auto& step : juce::StringArray::fromTokens(path, "/", "")) {
        if (e == nullptr) break;
        e = e->getChildByName(step);
    }
    return e;
}
static void targets(const juce::XmlElement& e, std::set<int>& ids, int& highest) {
    if (e.hasTagName("AutomationTarget")) {
        const int id = e.getIntAttribute("Id", -1);
        require(id > 0 && ids.insert(id).second, "automation target ids are unique");
        highest = std::max(highest, id);
    }
    for (const auto* c : e.getChildIterator()) targets(*c, ids, highest);
}

// The rules Live 12 refused trial sets for, or that its own sets always keep.
static void agreesWithItself(const juce::XmlElement& root) {
    require(root.hasTagName("Ableton") && root.getStringAttribute("MinorVersion").startsWith("11."), "written as a Live 11 set");
    const auto* live = root.getChildByName("LiveSet");
    require(live != nullptr, "has a set");
    const int scenes = count(live->getChildByName("Scenes"), "Scene");
    require(scenes >= 1, "at least one scene");
    const auto* tracks = live->getChildByName("Tracks");
    require(tracks != nullptr, "has tracks");
    const int returns = count(tracks, "ReturnTrack");
    require(count(live->getChildByName("SendsPre"), "SendPreBool") == returns, "one pre/post switch per return");
    std::set<int> trackIds, groups;
    std::vector<int> open;   // the groups the current position is inside
    bool returnsBegan = false;
    for (const auto* t : tracks->getChildIterator()) {
        const int id = t->getIntAttribute("Id", -1);
        require(id >= 0 && trackIds.insert(id).second, "track ids are unique");
        require(count(at(t, "DeviceChain/Mixer/Sends"), "TrackSendHolder") == returns, "one send per return on every track");
        if (t->hasTagName("ReturnTrack")) { returnsBegan = true; continue; }
        require(!returnsBegan, "returns come last");
        const int parent = at(t, "TrackGroupId")->getIntAttribute("Value", -2);
        while (!open.empty() && open.back() != parent) open.pop_back();
        require(parent == -1 ? open.empty() : !open.empty(), "a group's tracks follow it directly");
        if (t->hasTagName("GroupTrack")) {
            require(count(t->getChildByName("Slots"), "GroupTrackSlot") == scenes, "group slots match the scenes");
            open.push_back(id);
        } else {
            require(count(at(t, "DeviceChain/MainSequencer/ClipSlotList"), "ClipSlot") == scenes, "clip slots match the scenes");
            require(count(at(t, "DeviceChain/FreezeSequencer/ClipSlotList"), "ClipSlot") == scenes, "freeze slots match the scenes");
        }
    }
    std::set<int> ids;
    int highest = 0;
    targets(root, ids, highest);
    require(at(live, "NextPointeeId")->getIntAttribute("Value") > highest, "the next pointee id is above every id used");
    for (const auto* envelope : {at(live, "MasterTrack/AutomationEnvelopes/Envelopes")})
        if (envelope != nullptr)
            for (const auto* e : envelope->getChildIterator())
                require(ids.count(at(e, "EnvelopeTarget/PointeeId")->getIntAttribute("Value")) == 1, "an envelope names a real target");
}

static als::Context reader(bool* pluginRead = nullptr) {
    als::Context context;
    context.media = [](const juce::String&, const juce::String& absolute) {
        return juce::File::isAbsolutePath(absolute) && juce::File(absolute).existsAsFile() ? absolute : juce::String{};
    };
    context.plugin = [pluginRead](const dp::PluginRef& ref, PluginState& state) {
        plugin_state::Vst3Chunks chunks;
        if (pluginRead != nullptr)
            *pluginRead = ref.format == "VST3" && ref.id == classId && ref.name == "Synth" && plugin_state::readVstPreset(ref.state, chunks)
                && chunks.component == juce::MemoryBlock("preset", 6) && chunks.controller == juce::MemoryBlock("c", 1);
        state = PluginState("<PLUGIN name=\"Synth\" isInstrument=\"1\"/>", {});
        return true;
    };
    return context;
}

static dp::ExportContext writer() {
    dp::ExportContext context;
    context.audio = [](const juce::String& path, dp::AudioInfo& info) {
        if (!juce::File(path).existsAsFile()) return false;
        info = {2, 48000, 4.0};
        return true;
    };
    context.plugin = [](const PluginState& state, bool, dp::PluginRef& ref) {
        if (!state.descriptionXml.contains("Synth")) return false;
        ref.format = "VST3";
        ref.id = classId;
        ref.name = "Synth";
        ref.vendor = "Maker";
        plugin_state::Vst3Chunks chunks;
        chunks.classId = classId;
        chunks.component = juce::MemoryBlock("preset", 6);
        chunks.controller = juce::MemoryBlock("c", 1);
        ref.state = plugin_state::writeVstPreset(chunks);
        return true;
    };
    return context;
}

static void readsBackWhatItWrote(const juce::File& root, const juce::File& keep) {
    const auto wav = root.getChildFile("take.wav");
    require(wav.replaceWithText("RIFFpretend"), "audio");

    fp::Project source;
    source.bpm = 96;
    source.numerator = 3;
    source.tempoChanges.push_back({12.0, 140.0});
    source.meterChanges.push_back({12.0, 4, 4});
    source.markers.push_back({3.0, juce::String::fromUTF8("Verse <1> & \"two\" \xc3\xa9")});
    source.scenes = {"Intro"};
    fp::Track group; group.name = "Band"; group.kind = fp::TrackKind::group; group.strip.gain = 0.5;
    fp::Track bass; bass.name = "Bass"; bass.group = 0;
    bass.strip = {0.8, -0.5, true, false, {{0, 0.25, true}}};
    fp::Clip riff; riff.name = "Riff"; riff.start = 3; riff.length = 12; riff.loop = true; riff.loopLength = 3;
    riff.notes = {{0.0, 1.0, 40, 0.5f}, {1.5, 0.5, 43, 1.0f}, {2.0, 0.5, 40, 0.8f}};
    riff.controllers = {{0.0, 1, 64}};
    bass.clips.push_back(riff);
    fp::Clip once; once.start = 18; once.length = 2; once.offset = 1; once.notes = {{1.0, 1.0, 45, 0.7f}};
    bass.clips.push_back(once);
    bass.devices.instrument = PluginState("<PLUGIN name=\"Synth\"/>", juce::MemoryBlock("abc", 3).toBase64Encoding());
    fp::Clip slot; slot.length = 4; slot.notes = {{0.0, 3.0, 36, 0.8f}};
    bass.slots.push_back({0, slot});
    bass.automation.push_back({fp::Target::volume, 0, {{0.0, 1.0}, {6.0, 0.25, true}, {9.0, 0.5}}});
    bass.automation.push_back({fp::Target::send, 0, {{0.0, 0.5}}});
    fp::Track vox; vox.name = "Vox";
    fp::Clip audio; audio.start = 6; audio.length = 6; audio.audioFile = wav.getFullPathName();
    audio.fadeIn = 1; audio.warps = {{0.0, 0.0}, {6.0, 4.0}}; audio.gain = 0.5; audio.transpose = -2; audio.detune = 10;
    vox.clips.push_back(audio);
    fp::Clip plain; plain.start = 15; plain.length = 3; plain.audioFile = wav.getFullPathName(); plain.audioOffsetSeconds = 0.5;
    vox.clips.push_back(plain);
    source.tracks = {group, bass, vox};
    source.returns.push_back({"Hall", {}});
    source.master.gain = 0.9;
    const auto built = fp::build(source);
    require(built.error.isEmpty(), "source builds");

    juce::StringArray notes;
    juce::String error;
    const auto file = root.getChildFile("Out.als");
    require(als::write(built.project, file, writer(), notes, error), "export");
    require(notes.joinIntoString(" ").containsIgnoreCase("controller"), "left-out controller data is named");
    if (keep != juce::File{}) file.copyFileTo(keep);

    const auto xml = als::document(built.project, writer(), notes);
    agreesWithItself(*xml);
    // A hold point: Live has none, so the value stays until a second event at the next point's time.
    int atNine = 0;
    for (const auto* track : at(xml.get(), "LiveSet/Tracks")->getChildWithTagNameIterator("MidiTrack"))
        for (const auto* envelope : at(track, "AutomationEnvelopes/Envelopes")->getChildIterator())
            for (const auto* event : at(envelope, "Automation/Events")->getChildIterator())
                if (event->getDoubleAttribute("Time") == 9.0) ++atNine;
    require(atNine == 2, "a hold point is two events at one time");
    // Live refuses a whole-number setting written with a decimal point ("Unexpected value for int node: 200.0").
    require(at(xml.get(), "LiveSet/MasterTrack/DeviceChain/Mixer/TimeSignature/Manual")->getStringAttribute("Value") == "200", "the time signature is a whole number");
    for (const auto* envelope : at(xml.get(), "LiveSet/MasterTrack/AutomationEnvelopes/Envelopes")->getChildIterator())
        for (const auto* event : at(envelope, "Automation/Events")->getChildWithTagNameIterator("EnumEvent"))
            require(!event->getStringAttribute("Value").contains("."), "time signature changes are whole numbers");

    fp::Project again;
    bool pluginRead = false;
    require(als::open(file, reader(&pluginRead), again, error), "export reads back");
    require(pluginRead, "plugin identity and settings");
    require(again.notes.isEmpty(), "nothing in the set is unreadable");
    const auto rebuilt = fp::build(again);
    require(rebuilt.error.isEmpty(), "read-back builds");
    const auto &a = built.project, &b = rebuilt.project;
    require(a.bpm == b.bpm && a.trackCount() == b.trackCount(), "tempo and tracks");
    require(a.timeline.tempoChanges == b.timeline.tempoChanges && a.timeline.meterChanges == b.timeline.meterChanges, "tempo and meter maps");
    require(b.timeline.markers.size() == 1 && b.timeline.markers[0].name == a.timeline.markers[0].name, "markers, with XML and accented characters");
    require(b.sceneNames[0] == "Intro" && b.buses[0].name == "Band" && b.returns[0].name == "Hall", "names");
    require(b.buses[0].settings.gain == 0.5f && b.masterGain == a.masterGain, "bus and master volume");
    for (int t = 0; t < a.trackCount(); ++t) {
        require(a.trackNames[t] == b.trackNames[t] && a.trackSettings[t].gain == b.trackSettings[t].gain
                && a.trackSettings[t].pan == b.trackSettings[t].pan && a.trackSettings[t].mute == b.trackSettings[t].mute
                && a.trackSettings[t].output == b.trackSettings[t].output && a.trackSettings[t].send == b.trackSettings[t].send
                && a.trackSettings[t].sendPre == b.trackSettings[t].sendPre, "mixer strips");
    }
    require(a.timeline.automationLanes.size() == b.timeline.automationLanes.size(), "automation lanes");
    for (std::size_t i = 0; i < a.timeline.automationLanes.size(); ++i) {
        const auto &x = a.timeline.automationLanes[i], &y = b.timeline.automationLanes[i];
        require(x.track == y.track && x.parameter == y.parameter && !y.points.empty()
                && x.points.front().value == y.points.front().value && x.points.back().value == y.points.back().value
                && x.points.back().tick == y.points.back().tick, "automation targets and values");
    }
    require(a.timeline.regions.size() == 4 && a.timeline.regions.size() == b.timeline.regions.size(), "region count");
    for (std::size_t i = 0; i < a.timeline.regions.size(); ++i) {
        const auto& x = a.timeline.regions[i];
        const auto& y = b.timeline.regions[i];
        require(x.row == y.row && x.start == y.start && x.length == y.length && x.fadeIn == y.fadeIn && x.warp == y.warp
                && x.gain == y.gain && x.transpose == y.transpose && x.detune == y.detune
                && std::abs(x.audioOffset - y.audioOffset) < 1.0e-6, "regions");
        if (x.ownsClip()) {
            const auto& p = *a.placementClips.at(x.clip).pattern;
            const auto& q = *b.placementClips.at(y.clip).pattern;
            require(p.notes.size() == q.notes.size(), "clip contents");
            if (i == 0) require(p.loopSteps == q.loopSteps && x.offset == y.offset && b.placementClips.at(y.clip).name == "Riff", "a looped clip stays a loop");
            for (std::size_t n = 0; n < p.notes.size(); ++n) {
                bool found = false;
                for (const auto& other : q.notes)
                    found = found || (p.notes[n].pitch == other.pitch && p.notes[n].lengthSteps == other.lengthSteps
                                      && p.notes[n].velocity == other.velocity
                                      && (i != 0 || p.notes[n].startStep == other.startStep));
                require(found, "notes");
            }
        }
    }
    require(b.clips[0][0].pattern->notes.size() == 1, "launcher clip");
}

static void keepsLiveHappyAtTheEdges(const juce::File& root) {
    juce::StringArray notes;
    {   // Nothing filled in at all: still one scene, and every count agrees.
        const SessionProjectData empty;
        agreesWithItself(*als::document(empty, writer(), notes));
    }
    {   // Notes and audio on one track; Live has no such track.
        const auto wav = root.getChildFile("both.wav");
        require(wav.replaceWithText("RIFFpretend"), "audio");
        fp::Project p;
        fp::Track t; t.name = "Both";
        fp::Clip midi; midi.length = 4; midi.notes = {{0.0, 1.0, 60, 0.8f}};
        fp::Clip audio; audio.start = 4; audio.length = 4; audio.audioFile = wav.getFullPathName();
        t.clips = {midi, audio};
        p.tracks = {t};
        const auto built = fp::build(p);
        notes.clear();
        const auto xml = als::document(built.project, writer(), notes);
        agreesWithItself(*xml);
        require(count(at(xml.get(), "LiveSet/Tracks"), "MidiTrack") == built.project.trackCount(), "a mixed track is a MIDI track");
        require(notes.joinIntoString(" ").contains("both notes and audio"), "the left-out audio is named");
        require(notes.joinIntoString(" ").contains("built-in instruments"), "a track without a plugin instrument is named");
    }
    {   // An audio file that is gone: the clip is left out and named, the set still agrees.
        fp::Project p;
        fp::Track t; t.name = "Gone";
        fp::Clip audio; audio.length = 4; audio.audioFile = root.getChildFile("gone.wav").getFullPathName();
        t.clips = {audio};
        p.tracks = {t};
        const auto built = fp::build(p);
        notes.clear();
        const auto xml = als::document(built.project, writer(), notes);
        agreesWithItself(*xml);
        require(notes.joinIntoString(" ").contains("gone.wav"), "a missing file is named");
        require(xml->toString().contains("AudioClip") == false, "its clip is left out");
    }
}

int main(int argc, char** argv) {   // argv[1]: also keep a copy of the exported set there
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienAlsExport", "", false);
    require(root.createDirectory().wasOk(), "temp folder");
    readsBackWhatItWrote(root, argc > 1 ? juce::File(juce::String::fromUTF8(argv[1])) : juce::File{});
    keepsLiveHappyAtTheEdges(root);
    root.deleteRecursively();
    std::cout << "AbletonExportTests passed\n";
}
