// REQ-30: reading DAWproject (github.com/bitwig/dawproject, version 1.0).
#include "DawProjectFile.h"
#include <cstdlib>
#include <iostream>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien;
namespace fp = alien::foreign;
namespace dp = alien::dawproject;

static bool mentions(const juce::StringArray& notes, const juce::String& text) {
    for (const auto& n : notes) if (n.containsIgnoreCase(text)) return true;
    return false;
}

// Shaped like what Bitwig Studio writes: a master, a group, an instrument track with a send, an audio track, a return,
// an arrangement with clips, automation and markers, and a scene.
static const char* const sample = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<Project version="1.0">
  <Application name="Test" version="5"/>
  <Transport>
    <Tempo max="666" min="20" unit="bpm" value="120" id="tempo"/>
    <TimeSignature denominator="4" numerator="3" id="sig"/>
  </Transport>
  <Structure>
    <Track contentType="tracks" id="group" name="Band">
      <Channel audioChannels="2" destination="masterCh" role="master" id="groupCh">
        <Volume unit="linear" value="0.5" id="groupVol"/>
      </Channel>
      <Track contentType="notes" id="bass" name="Bass" color="#ff0000">
        <Channel audioChannels="2" destination="groupCh" role="regular" solo="false" id="bassCh">
          <Devices>
            <Vst3Plugin deviceID="ABCDEF" deviceName="Surge" deviceRole="instrument" deviceVendor="Surge" id="surge">
              <State path="plugins/surge.vstpreset"/>
            </Vst3Plugin>
            <Vst2Plugin deviceID="1234" deviceName="OldThing" deviceRole="audioFX"/>
          </Devices>
          <Mute value="true" id="bassMute"/>
          <Pan max="1" min="0" unit="normalized" value="0.25" id="bassPan"/>
          <Sends>
            <Send destination="fxCh" type="pre" id="send">
              <Volume unit="linear" value="0.5" id="sendVol"/>
            </Send>
          </Sends>
          <Volume max="2" min="0" unit="linear" value="0.8" id="bassVol"/>
        </Channel>
      </Track>
    </Track>
    <Track contentType="audio" id="vox" name="Vox">
      <Channel destination="masterCh" role="regular" id="voxCh">
        <Volume unit="decibel" value="-6.0205999" id="voxVol"/>
      </Channel>
    </Track>
    <Track contentType="audio" id="fx" name="Hall">
      <Channel destination="masterCh" role="effect" id="fxCh"/>
    </Track>
    <Track contentType="audio notes" id="master" name="Master">
      <Channel role="master" id="masterCh">
        <Volume unit="linear" value="0.9" id="masterVol"/>
      </Channel>
    </Track>
  </Structure>
  <Arrangement id="arr">
    <Lanes timeUnit="beats">
      <Lanes track="bass">
        <Clips>
          <Clip time="3" duration="12" playStart="0" loopStart="0" loopEnd="3" name="Riff">
            <Notes>
              <Note time="0" duration="1" channel="0" key="40" vel="0.5"/>
              <Note time="1.5" duration="0.5" channel="1" key="43" vel="1"/>
            </Notes>
          </Clip>
        </Clips>
        <Points unit="linear">
          <Target parameter="bassVol"/>
          <RealPoint time="0" value="1.0" interpolation="linear"/>
          <RealPoint time="6" value="0.25" interpolation="hold"/>
        </Points>
      </Lanes>
      <Lanes track="vox">
        <Clips>
          <Clip time="6" duration="6" playStart="0" fadeInTime="1" fadeTimeUnit="beats">
            <Clips>
              <Clip time="0" duration="6" contentTimeUnit="beats">
                <Warps contentTimeUnit="seconds">
                  <Audio channels="2" sampleRate="48000" duration="4.0">
                    <File path="audio/vox.wav"/>
                  </Audio>
                  <Warp time="0" contentTime="0"/>
                  <Warp time="6" contentTime="4"/>
                </Warps>
              </Clip>
            </Clips>
          </Clip>
        </Clips>
      </Lanes>
    </Lanes>
    <Markers>
      <Marker time="3" name="Verse"/>
    </Markers>
    <TempoAutomation unit="bpm">
      <Target parameter="tempo"/>
      <RealPoint time="9" value="90"/>
    </TempoAutomation>
  </Arrangement>
  <Scenes>
    <Scene id="scene0" name="Intro">
      <Lanes>
        <ClipSlot track="bass">
          <Clip time="0" duration="3" loopStart="0" loopEnd="3">
            <Notes><Note time="0" duration="3" channel="0" key="36" vel="0.8"/></Notes>
          </Clip>
        </ClipSlot>
      </Lanes>
    </Scene>
  </Scenes>
</Project>)xml";

struct Seen { juce::String format, id, name; std::size_t stateBytes{}; };

static dp::Context context(std::vector<Seen>& plugins) {
    dp::Context c;
    c.media = [](const juce::String& path) { return "/extracted/" + path; };
    c.read = [](const juce::String& path, juce::MemoryBlock& out) {
        if (path != "plugins/surge.vstpreset") return false;
        out.append("state", 5);
        return true;
    };
    c.plugin = [&plugins](const dp::PluginRef& ref, PluginState& state) {
        plugins.push_back({ref.format, ref.id, ref.name, ref.state.getSize()});
        if (ref.format != "VST3") return false;
        state = PluginState("<PLUGIN name=\"Surge\"/>", "1.A");
        return true;
    };
    return c;
}

static fp::Project parsed(std::vector<Seen>& plugins) {
    const auto xml = juce::parseXML(juce::String(sample));
    require(xml != nullptr, "sample parses");
    juce::String error;
    fp::Project p;
    require(dp::read(*xml, context(plugins), p, error), "sample is read");
    return p;
}

static void structure() {
    std::vector<Seen> plugins;
    const auto p = parsed(plugins);
    require(p.bpm == 120 && p.numerator == 3 && p.denominator == 4, "transport");
    require(p.tracks.size() == 3, "group, bass and vox: the return and master are not tracks");
    require(p.tracks[0].kind == fp::TrackKind::group && p.tracks[1].group == 0 && p.tracks[2].group == -1, "grouping");
    require(p.tracks[0].strip.gain == 0.5, "group volume");
    const auto& bass = p.tracks[1];
    require(bass.name == "Bass" && bass.strip.mute && !bass.strip.solo && std::abs(bass.strip.pan + 0.5) < 1.0e-9, "normalized pan 0.25 is half left");
    require(std::abs(bass.strip.gain - 0.8) < 1.0e-9, "linear volume");
    require(std::abs(p.tracks[2].strip.gain - 0.5) < 1.0e-4, "decibel volume");
    require(p.returns.size() == 1 && p.returns[0].name == "Hall", "effect channel is a return");
    require(bass.strip.sends.size() == 1 && bass.strip.sends[0].target == 0 && bass.strip.sends[0].pre && bass.strip.sends[0].level == 0.5, "send");
    require(std::abs(p.master.gain - 0.9) < 1.0e-9, "master volume");
    require(p.scenes.size() == 1 && p.scenes[0] == "Intro", "scene");
}

static void arrangement() {
    std::vector<Seen> plugins;
    const auto p = parsed(plugins);
    const auto& bass = p.tracks[1];
    require(bass.clips.size() == 1, "one note clip");
    const auto& riff = bass.clips[0];
    require(riff.start == 3 && riff.length == 12 && riff.loop && riff.loopLength == 3, "looped clip");
    require(riff.notes.size() == 2 && riff.notes[0].pitch == 40 && riff.notes[1].channel == 2, "notes and channel");
    require(bass.automation.size() == 1 && bass.automation[0].target == fp::Target::volume && bass.automation[0].points[1].hold, "volume automation");
    require(bass.slots.size() == 1 && bass.slots[0].scene == 0 && bass.slots[0].clip.notes.size() == 1, "launcher clip");
    const auto& vox = p.tracks[2].clips;
    require(vox.size() == 1 && vox[0].audioFile == "/extracted/audio/vox.wav", "nested audio clip");
    require(vox[0].start == 6 && vox[0].length == 6 && vox[0].fadeIn == 1, "position and fade");
    require(vox[0].warps.size() == 2 && vox[0].warps[1].beat == 6 && vox[0].warps[1].seconds == 4, "warps");
    require(p.markers.size() == 1 && p.markers[0].name == "Verse", "marker");
    require(p.tempoChanges.size() == 1 && p.tempoChanges[0].beat == 9 && p.tempoChanges[0].bpm == 90, "tempo automation");
}

static void plugins() {
    std::vector<Seen> seen;
    const auto p = parsed(seen);
    require(seen.size() == 2 && seen[0].format == "VST3" && seen[0].id == "ABCDEF" && seen[0].stateBytes == 5, "plugin and its state");
    require(p.tracks[1].devices.instrument.descriptionXml.contains("Surge"), "instrument placed");
    require(mentions(p.notes, "OldThing"), "a plugin that cannot be loaded is named");
}

static void secondsTimeline() {
    const auto xml = juce::parseXML(juce::String(R"xml(<Project version="1.0"><Transport><Tempo unit="bpm" value="60"/></Transport>
      <Structure><Track id="a" name="A"><Channel role="regular" id="c"/></Track></Structure>
      <Arrangement><Lanes timeUnit="seconds"><Lanes track="a"><Clips><Clip time="2" duration="4">
        <Audio channels="1" sampleRate="44100" duration="9"><File path="a.wav"/></Audio>
      </Clip></Clips></Lanes></Lanes></Arrangement></Project>)xml"));
    std::vector<Seen> seen;
    fp::Project p;
    juce::String error;
    require(dp::read(*xml, context(seen), p, error), "read");
    require(p.tracks[0].clips[0].start == 2 && p.tracks[0].clips[0].length == 4, "seconds at 60 BPM are beats");
}

static void refusals() {
    std::vector<Seen> seen;
    fp::Project p;
    juce::String error;
    require(!dp::read(*juce::parseXML("<Other/>"), context(seen), p, error) && error.isNotEmpty(), "not a DAWproject");
    // Aliases that point at each other must not loop for ever.
    const auto xml = juce::parseXML(juce::String(R"xml(<Project version="1.0"><Structure><Track id="a"><Channel/></Track></Structure>
      <Arrangement><Lanes><Lanes track="a"><Clips><Clip id="x" time="0" duration="4" reference="y"/><Clip id="y" time="4" duration="4" reference="x"/>
      </Clips></Lanes></Lanes></Arrangement></Project>)xml"));
    require(dp::read(*xml, context(seen), p, error), "circular references are survived");
}

static void pluginStates() {
    namespace ps = alien::plugin_state;
    ps::Vst3Chunks chunks, again, third;
    chunks.classId = "0123456789ABCDEF0123456789ABCDEF";
    chunks.component.append("processor", 9);
    chunks.controller.append("editor", 6);
    require(ps::readVstPreset(ps::writeVstPreset(chunks), again), "preset is read back");
    require(again.classId == chunks.classId && again.component == chunks.component && again.controller == chunks.controller, "preset chunks");
    require(ps::fromJuceVst3State(ps::juceVst3State(again), third), "host state is read back");
    require(third.component == chunks.component && third.controller == chunks.controller, "host state chunks");
    auto cut = ps::writeVstPreset(chunks);
    cut.setSize(cut.getSize() - 7);
    require(!ps::readVstPreset(cut, again), "a truncated preset is refused");
    require(!ps::readVstPreset(juce::MemoryBlock("nonsense", 8), again), "other bytes are refused");
}

static void archive() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienDawProject", "", false);
    require(root.createDirectory().wasOk(), "temp folder");
    const juce::String xml = R"xml(<Project version="1.0"><Structure><Track id="a" name="A"><Channel role="regular" id="c"/></Track></Structure>
      <Arrangement><Lanes timeUnit="beats"><Lanes track="a"><Clips><Clip time="0" duration="4">
        <Audio channels="1" sampleRate="44100" duration="2"><File path="audio/../../escape.wav"/></Audio>
      </Clip></Clips></Lanes></Lanes></Arrangement></Project>)xml";
    const auto file = root.getChildFile("Song.dawproject");
    {
        juce::ZipFile::Builder builder;
        builder.addEntry(new juce::MemoryInputStream(xml.toRawUTF8(), xml.getNumBytesAsUTF8(), true), 6, "project.xml", juce::Time::getCurrentTime());
        builder.addEntry(new juce::MemoryInputStream("RIFFdata", 8, true), 6, "audio/../../escape.wav", juce::Time::getCurrentTime());
        juce::FileOutputStream out(file);
        require(out.openedOk() && builder.writeToStream(out, nullptr), "write archive");
    }
    const auto media = root.getChildFile("Song media");
    fp::Project p;
    juce::String error;
    require(dp::open(file, media, {}, p, error), "archive opens");
    const juce::File audio(p.tracks[0].clips[0].audioFile);
    require(audio.getParentDirectory() == media && audio.loadFileAsString() == "RIFFdata", "audio is extracted inside the media folder only");
    require(!root.getSiblingFile("escape.wav").existsAsFile() && !root.getChildFile("escape.wav").existsAsFile(), "no path escape");
    require(!dp::usableOutsidePath("\\\\server\\share\\a.wav") && !dp::usableOutsidePath("//server/share/a.wav"),
            "a network path is never touched");
    require(dp::usableOutsidePath("Samples/a.wav") && !dp::usableOutsidePath("Samples/a.exe"), "only audio files");
    {
        const juce::String bomb = R"(<!DOCTYPE p [<!ENTITY a "aaaaaaaaaa">]><Project version="1.0"/>)";
        juce::ZipFile::Builder builder;
        builder.addEntry(new juce::MemoryInputStream(bomb.toRawUTF8(), bomb.getNumBytesAsUTF8(), true), 6, "project.xml", juce::Time::getCurrentTime());
        file.deleteFile();
        juce::FileOutputStream out(file);
        require(out.openedOk() && builder.writeToStream(out, nullptr), "write archive");
    }
    require(!dp::open(file, media, {}, p, error), "entity declarations are refused");
    require(file.replaceWithText("not a zip") && !dp::open(file, media, {}, p, error) && error.isNotEmpty(), "damaged file refused");
    root.deleteRecursively();
}

// Written by hand from the published schema (Project.xsd), for the things it allows that this app never writes
// itself: a clip that repeats another's content by reference, clips nested in clips, and notes with their own
// expression.
static void schemaShapes() {
    const auto xml = juce::parseXML(juce::String(R"xml(<Project version="1.0">
  <Application name="Hand" version="1"/>
  <Transport><Tempo unit="bpm" value="120" id="tempo"/></Transport>
  <Structure>
    <Track contentType="notes" id="keys" name="Keys"><Channel role="regular" id="keysCh"/></Track>
    <Track contentType="audio" id="vox" name="Vox"><Channel role="regular" id="voxCh"/></Track>
  </Structure>
  <Arrangement id="arr">
    <Lanes timeUnit="beats" id="top">
      <Lanes track="keys" id="l1"><Clips id="c1">
        <Clip time="0" duration="4" contentTimeUnit="beats">
          <Notes id="riff"><Note time="0" duration="1" channel="0" key="60" vel="0.5">
            <Points><Target expression="pitchBend"/><RealPoint time="0" value="0.5"/></Points>
          </Note></Notes>
        </Clip>
        <Clip time="8" duration="4" contentTimeUnit="beats" reference="riff"/>
      </Clips></Lanes>
      <Lanes track="vox" id="l2"><Clips id="c2">
        <Clip time="0" duration="4">
          <Clips><Clip time="0" duration="4" contentTimeUnit="seconds" playStart="1.5">
            <Audio channels="1" sampleRate="48000" duration="10" id="a"><File path="audio/a.wav"/></Audio>
          </Clip></Clips>
        </Clip>
      </Clips></Lanes>
    </Lanes>
    <TempoAutomation timeUnit="beats" unit="bpm" id="ta">
      <Target parameter="tempo"/>
      <RealPoint time="0" value="120" interpolation="linear"/>
      <RealPoint time="16" value="90" interpolation="linear"/>
    </TempoAutomation>
  </Arrangement>
  <Scenes/>
</Project>)xml"));
    require(xml != nullptr, "the hand-written project parses");
    dp::Context context;
    context.media = [](const juce::String&) { return juce::String("a.wav"); };
    fp::Project p;
    juce::String error;
    require(dp::read(*xml, context, p, error), "the hand-written project reads");
    require(p.tracks.size() == 2 && p.tracks[0].clips.size() == 2, "a clip that repeats another by reference is kept");
    require(p.tracks[0].clips[1].start == 8 && p.tracks[0].clips[1].notes.size() == 1 && p.tracks[0].clips[1].notes[0].pitch == 60,
            "and plays the same notes");
    require(p.tracks[1].clips.size() == 1 && std::abs(p.tracks[1].clips[0].audioOffsetSeconds - 1.5) < 1.0e-9,
            "audio trimmed in seconds inside a nested clip starts where it was trimmed to");
    require(mentions(p.notes, "per-note expression"), "per-note expression that is left out is named");
    require(mentions(p.notes, "tempo ramps"), "a tempo ramp imported as steps is named");
}

int main() {
    pluginStates();
    archive();
    structure();
    arrangement();
    plugins();
    secondsTimeline();
    refusals();
    schemaShapes();
    std::cout << "DawProjectTests passed\n";
}
