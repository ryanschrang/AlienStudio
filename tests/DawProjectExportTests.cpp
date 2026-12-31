// REQ-30: writing DAWproject. What this app exports it must read back the same.
#include "DawProjectExport.h"
#include "DawProjectFile.h"
#include <cstdlib>
#include <iostream>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien;
namespace fp = alien::foreign;
namespace dp = alien::dawproject;

// The published schema (Project.xsd, DAWproject 1.0), for the elements this app writes: which attributes each must
// have, and the order its children come in. Written out by hand; the schema file itself is not in this repository.
struct Rule { const char* tag; const char* required; const char* ordered; };   // ordered: "" = any order
static const Rule rules[] = {
    {"Project", "version", "Application Transport Structure Arrangement Scenes"},
    {"Application", "name version", ""}, {"Transport", "", "Tempo TimeSignature"},
    {"Tempo", "unit", ""}, {"Volume", "unit", ""}, {"Pan", "unit", ""}, {"TimeSignature", "numerator denominator", ""},
    {"Track", "", "Channel Track"}, {"Channel", "", "Devices Mute Pan Sends Volume"},
    {"Vst3Plugin", "deviceName deviceRole", "Parameters Enabled State"}, {"ClapPlugin", "deviceName deviceRole", "Parameters Enabled State"},
    {"State", "path", ""}, {"File", "path", ""}, {"Send", "", "Enable Pan Volume"},
    {"Arrangement", "", "Lanes Markers TempoAutomation TimeSignatureAutomation"},
    {"Marker", "time", ""}, {"Clip", "time", ""}, {"Note", "time duration channel key", ""},
    {"Audio", "channels sampleRate duration", ""}, {"Warps", "contentTimeUnit", ""}, {"Warp", "time contentTime", ""},
    {"RealPoint", "time value", ""}, {"IntegerPoint", "time value", ""}, {"TimeSignaturePoint", "time numerator denominator", ""},
};

static void conforms(const juce::XmlElement& e) {
    const auto say = [&](const juce::String& problem) { std::cerr << "<" << e.getTagName() << "> " << problem << '\n'; std::exit(1); };
    for (const auto& rule : rules) {
        if (!e.hasTagName(rule.tag)) continue;
        for (const auto& name : juce::StringArray::fromTokens(rule.required, false))
            if (!e.hasAttribute(name)) say("lacks " + name);
        const auto order = juce::StringArray::fromTokens(rule.ordered, false);
        int last = 0;
        for (const auto* child : e.getChildIterator()) {
            if (order.isEmpty()) break;
            const int at = order.indexOf(child->getTagName());
            if (at < last) say("has <" + child->getTagName() + "> out of place");
            last = at;
        }
    }
    const int children = e.getNumChildElements();
    if (e.hasTagName("Clip") && children > 1) say("holds more than one content element");
    if (e.hasTagName("Scene") && children != 1) say("must hold exactly one timeline");
    if (e.hasTagName("Markers") && children == 0) say("must hold a marker");
    if (e.hasTagName("Warps") && (children < 2 || e.getChildElement(0)->hasTagName("Warp"))) say("needs content and then warps");
    if (e.hasTagName("Points") && (children == 0 || !e.getChildElement(0)->hasTagName("Target"))) say("must start with its target");
    for (const auto* child : e.getChildIterator()) conforms(*child);
}

int main(int argc, char** argv) {   // argv[1]: also keep a copy of the exported file there
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienDawExport", "", false);
    require(root.createDirectory().wasOk(), "temp folder");
    const auto wav = root.getChildFile("take.wav");
    require(wav.replaceWithText("RIFFpretend"), "audio");

    fp::Project source;
    source.bpm = 96;
    source.numerator = 3;
    source.tempoChanges.push_back({12.0, 140.0});
    source.meterChanges.push_back({12.0, 4, 4});
    source.markers.push_back({3.0, "Verse <1> & \"two\""});
    source.scenes = {"Intro"};
    fp::Track group; group.name = "Band"; group.kind = fp::TrackKind::group; group.strip.gain = 0.5;
    fp::Track bass; bass.name = "Bass"; bass.group = 0;
    bass.strip = {0.8, -0.5, true, false, {{0, 0.25, true}}};
    fp::Clip riff; riff.start = 3; riff.length = 12; riff.loop = true; riff.loopLength = 3;
    riff.notes = {{0.0, 1.0, 40, 0.5f}, {1.5, 0.5, 43, 1.0f}};
    riff.controllers = {{0.0, 1, 64}, {1.0, MidiControllerPoint::pitchBend, 12000},
                        {1.5, MidiControllerPoint::polyPressure(40), 90}, {2.0, MidiControllerPoint::programChange, 5}};
    bass.clips.push_back(riff);
    bass.devices.instrument = PluginState("<PLUGIN name=\"Synth\"/>", juce::MemoryBlock("abc", 3).toBase64Encoding());
    fp::Clip slot; slot.length = 4; slot.notes = {{0.0, 3.0, 36, 0.8f}};
    bass.slots.push_back({0, slot});
    bass.automation.push_back({fp::Target::volume, 0, {{0.0, 1.0}, {6.0, 0.25, true}, {9.0, 0.5}}});
    bass.automation.push_back({fp::Target::send, 0, {{0.0, 0.5}}});
    fp::Track vox; vox.name = "Vox";
    fp::Clip audio; audio.start = 6; audio.length = 6; audio.audioFile = wav.getFullPathName();
    audio.fadeIn = 1; audio.warps = {{0.0, 0.0}, {6.0, 4.0}};
    vox.clips.push_back(audio);
    fp::Clip plain; plain.start = 15; plain.length = 3; plain.audioFile = wav.getFullPathName(); plain.audioOffsetSeconds = 0.5;
    vox.clips.push_back(plain);
    source.tracks = {group, bass, vox};
    source.returns.push_back({"Hall", {}});
    source.master.gain = 0.9;
    const auto built = fp::build(source);
    require(built.error.isEmpty(), "source builds");

    dp::ExportContext context;
    context.audio = [](const juce::String&, dp::AudioInfo& info) { info = {2, 48000, 4.0}; return true; };
    context.plugin = [](const PluginState& state, bool instrument, dp::PluginRef& ref) {
        require(instrument && state.descriptionXml.contains("Synth"), "the instrument is asked for");
        ref.format = "VST3";
        ref.id = "0123456789ABCDEF0123456789ABCDEF";
        ref.name = "Synth";
        ref.vendor = "Maker";
        ref.state = juce::MemoryBlock("preset", 6);
        return true;
    };
    juce::StringArray notes;
    juce::String error;
    const auto file = root.getChildFile("Out.dawproject");
    require(dp::write(built.project, file, context, notes, error), "export");
    if (argc > 1) file.copyFileTo(juce::File(juce::String::fromUTF8(argv[1])));

    {
        juce::ZipFile zip(file);
        const std::unique_ptr<juce::InputStream> entry(zip.createStreamForEntry(zip.getIndexOfFileName("project.xml")));
        require(entry != nullptr, "the archive holds project.xml");
        const auto written = juce::parseXML(entry->readEntireStreamAsString());
        require(written != nullptr, "and it is XML");
        conforms(*written);
    }
    fp::Project again;
    bool pluginRead = false;
    const auto load = [&](const dp::PluginRef& ref, PluginState& state) {
        pluginRead = ref.instrument && ref.format == "VST3" && ref.id.startsWith("0123") && ref.name == "Synth"
            && ref.state == juce::MemoryBlock("preset", 6);
        state = PluginState("<PLUGIN name=\"Synth\"/>", {});
        return true;
    };
    require(dp::open(file, root.getChildFile("media"), load, again, error), "export reads back");
    require(pluginRead, "plugin identity and settings");
    const auto rebuilt = fp::build(again);
    require(rebuilt.error.isEmpty(), "read-back builds");
    const auto &a = built.project, &b = rebuilt.project;
    require(a.bpm == b.bpm && a.trackCount() == b.trackCount(), "tempo and tracks");
    require(a.timeline.tempoChanges == b.timeline.tempoChanges && a.timeline.meterChanges == b.timeline.meterChanges, "tempo and meter maps");
    require(b.timeline.markers.size() == 1 && b.timeline.markers[0].name == a.timeline.markers[0].name, "markers, with XML characters");
    require(b.sceneNames[0] == "Intro" && b.buses[0].name == "Band" && b.returns[0].name == "Hall", "names");
    require(b.buses[0].settings.gain == 0.5f && b.masterGain == a.masterGain, "bus and master volume");
    for (int t = 0; t < a.trackCount(); ++t) {
        require(a.trackNames[t] == b.trackNames[t] && a.trackSettings[t].gain == b.trackSettings[t].gain
                && a.trackSettings[t].pan == b.trackSettings[t].pan && a.trackSettings[t].mute == b.trackSettings[t].mute
                && a.trackSettings[t].output == b.trackSettings[t].output && a.trackSettings[t].send == b.trackSettings[t].send
                && a.trackSettings[t].sendPre == b.trackSettings[t].sendPre, "mixer strips");
    }
    require(a.timeline.automationLanes == b.timeline.automationLanes, "automation");
    require(a.timeline.regions.size() == b.timeline.regions.size(), "region count");
    for (std::size_t i = 0; i < a.timeline.regions.size(); ++i) {
        const auto& x = a.timeline.regions[i];
        const auto& y = b.timeline.regions[i];
        require(x.row == y.row && x.start == y.start && x.length == y.length && x.offset == y.offset && x.fadeIn == y.fadeIn
                && x.warp == y.warp && std::abs(x.audioOffset - y.audioOffset) < 1.0e-6, "regions");
        if (x.ownsClip()) {
            const auto& p = *a.placementClips.at(x.clip).pattern;
            const auto& q = *b.placementClips.at(y.clip).pattern;
            require(p.loopSteps == q.loopSteps && p.notes.size() == q.notes.size(), "clip contents");
            require(p.controllers == q.controllers, "controllers");
            for (std::size_t n = 0; n < p.notes.size(); ++n)
                require(p.notes[n].pitch == q.notes[n].pitch && p.notes[n].startStep == q.notes[n].startStep
                        && p.notes[n].lengthSteps == q.notes[n].lengthSteps && p.notes[n].velocity == q.notes[n].velocity, "notes");
        }
    }
    require(b.clips[0][0].pattern->notes.size() == 1, "launcher clip");
    root.deleteRecursively();
    std::cout << "DawProjectExportTests passed\n";
}
