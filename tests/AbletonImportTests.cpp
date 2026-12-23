// IMPORT-ALS: reading Ableton Live sets. The XML here is written by hand from the format's published descriptions.
#include "AbletonImport.h"
#include <cstdlib>
#include <iostream>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien;
namespace fp = alien::foreign;
namespace als = alien::ableton;

static const char* set = R"(<?xml version="1.0" encoding="UTF-8"?>
<Ableton MajorVersion="5" MinorVersion="12.0_12049" Creator="Ableton Live 12.0">
 <LiveSet>
  <Tracks>
   <GroupTrack Id="10">
    <Name><EffectiveName Value="Band"/><UserName Value=""/></Name>
    <TrackGroupId Value="-1"/>
    <DeviceChain><Mixer><Volume><Manual Value="0.5"/></Volume></Mixer></DeviceChain>
   </GroupTrack>
   <MidiTrack Id="11">
    <Name><EffectiveName Value="1-MIDI"/><UserName Value="Bass"/></Name>
    <TrackGroupId Value="10"/>
    <AutomationEnvelopes><Envelopes>
     <AutomationEnvelope Id="0"><EnvelopeTarget><PointeeId Value="500"/></EnvelopeTarget>
      <Automation><Events>
       <FloatEvent Id="1" Time="-63072000" Value="1"/>
       <FloatEvent Id="2" Time="4" Value="1"/>
       <FloatEvent Id="3" Time="8" Value="0.25"/>
      </Events></Automation>
     </AutomationEnvelope>
    </Envelopes></AutomationEnvelopes>
    <DeviceChain>
     <Mixer>
      <Volume><Manual Value="0.8"/><AutomationTarget Id="500"/></Volume>
      <Pan><Manual Value="-0.5"/></Pan>
      <Speaker><Manual Value="false"/></Speaker>
      <Sends><TrackSendHolder Id="0"><Send><Manual Value="0.25"/></Send></TrackSendHolder></Sends>
     </Mixer>
     <MainSequencer>
      <ClipSlotList><ClipSlot Id="0"><ClipSlot><Value/></ClipSlot></ClipSlot>
       <ClipSlot Id="1"><ClipSlot><Value>
        <MidiClip Id="0" Time="0">
         <CurrentStart Value="0"/><CurrentEnd Value="4"/>
         <Loop><LoopStart Value="0"/><LoopEnd Value="4"/><StartRelative Value="0"/><LoopOn Value="true"/></Loop>
         <Name Value="Slot riff"/>
         <Notes><KeyTracks><KeyTrack Id="0"><Notes>
           <MidiNoteEvent Time="1" Duration="0.5" Velocity="127" IsEnabled="true"/>
          </Notes><MidiKey Value="36"/></KeyTrack></KeyTracks></Notes>
        </MidiClip>
       </Value></ClipSlot></ClipSlot>
      </ClipSlotList>
      <ClipTimeable><ArrangerAutomation><Events>
       <MidiClip Id="1" Time="8">
        <CurrentStart Value="8"/><CurrentEnd Value="20"/>
        <Loop><LoopStart Value="0"/><LoopEnd Value="4"/><StartRelative Value="1"/><LoopOn Value="true"/></Loop>
        <Name Value="Riff"/>
        <Notes><KeyTracks><KeyTrack Id="0"><Notes>
          <MidiNoteEvent Time="0" Duration="1" Velocity="63.5" IsEnabled="true"/>
          <MidiNoteEvent Time="2" Duration="1" Velocity="100" IsEnabled="false"/>
         </Notes><MidiKey Value="40"/></KeyTrack></KeyTracks></Notes>
       </MidiClip>
      </Events></ArrangerAutomation></ClipTimeable>
     </MainSequencer>
     <DeviceChain><Devices>
      <PluginDevice Id="0"><On><Manual Value="false"/></On><PluginDesc><Vst3PluginInfo Id="0">
         <Preset><Vst3Preset Id="0"><ProcessorState>
             68656C
             6C6F
         </ProcessorState><ControllerState>77</ControllerState></Vst3Preset></Preset>
         <Name Value="Synth"/><Uid><Fields.0 Value="1"/><Fields.1 Value="2"/><Fields.2 Value="3"/><Fields.3 Value="-1"/></Uid>
      </Vst3PluginInfo></PluginDesc></PluginDevice>
      <Reverb Id="1"/>
     </Devices></DeviceChain>
    </DeviceChain>
   </MidiTrack>
   <AudioTrack Id="12">
    <Name><EffectiveName Value="Vox"/><UserName Value=""/></Name>
    <TrackGroupId Value="-1"/>
    <DeviceChain>
     <Mixer><Volume><Manual Value="1"/></Volume></Mixer>
     <MainSequencer><Sample><ArrangerAutomation><Events>
      <AudioClip Id="2" Time="4">
       <CurrentStart Value="4"/><CurrentEnd Value="12"/>
       <Loop><LoopStart Value="2"/><LoopEnd Value="10"/><StartRelative Value="0"/><LoopOn Value="false"/></Loop>
       <SampleRef><FileRef><RelativePath Value="Samples/take.wav"/><Path Value="C:/gone/take.wav"/></FileRef></SampleRef>
       <IsWarped Value="true"/><SampleVolume Value="0.5"/><PitchCoarse Value="-2"/><PitchFine Value="10"/>
       <WarpMarkers><WarpMarker Id="0" SecTime="0" BeatTime="0"/><WarpMarker Id="1" SecTime="8" BeatTime="12"/></WarpMarkers>
       <Fades><FadeInLength Value="1"/><FadeOutLength Value="0.5"/></Fades>
      </AudioClip>
      <AudioClip Id="3" Time="16">
       <CurrentStart Value="16"/><CurrentEnd Value="20"/>
       <Loop><LoopStart Value="0.75"/><LoopEnd Value="5"/><StartRelative Value="0"/><LoopOn Value="false"/></Loop>
       <SampleRef><FileRef><RelativePath Value="Samples/missing.wav"/></FileRef></SampleRef>
       <IsWarped Value="false"/>
      </AudioClip>
     </Events></ArrangerAutomation></Sample></MainSequencer>
    </DeviceChain>
   </AudioTrack>
   <ReturnTrack Id="13">
    <Name><EffectiveName Value="A-Hall"/><UserName Value=""/></Name>
    <DeviceChain><Mixer><Volume><Manual Value="0.7"/></Volume></Mixer></DeviceChain>
   </ReturnTrack>
  </Tracks>
  <MainTrack>
   <AutomationEnvelopes><Envelopes>
    <AutomationEnvelope Id="0"><EnvelopeTarget><PointeeId Value="8"/></EnvelopeTarget>
     <Automation><Events>
      <FloatEvent Id="1" Time="-63072000" Value="96"/>
      <FloatEvent Id="2" Time="16" Value="96"/>
      <FloatEvent Id="3" Time="16" Value="140"/>
     </Events></Automation>
    </AutomationEnvelope>
   </Envelopes></AutomationEnvelopes>
   <DeviceChain><Mixer>
    <Volume><Manual Value="0.9"/></Volume>
    <Tempo><Manual Value="96"/><AutomationTarget Id="8"/></Tempo>
    <TimeSignature><Manual Value="200"/></TimeSignature>
   </Mixer></DeviceChain>
  </MainTrack>
  <Scenes><Scene Id="0"><Name Value="Intro"/></Scene><Scene Id="1"><Name Value="Drop"/></Scene></Scenes>
  <SendsPre><SendPreBool Id="0" Value="true"/></SendsPre>
  <Locators><Locators><Locator Id="0"><Time Value="16"/><Name Value="Chorus"/></Locator></Locators></Locators>
 </LiveSet>
</Ableton>)";

static void readsASet() {
    bool pluginAsked = false;
    als::Context context;
    context.media = [](const juce::String& relative, const juce::String&) {
        return relative.endsWith("take.wav") ? juce::String("/audio/take.wav") : juce::String{};
    };
    context.plugin = [&](const dawproject::PluginRef& ref, PluginState& state) {
        plugin_state::Vst3Chunks chunks;
        pluginAsked = ref.format == "VST3" && ref.name == "Synth" && ref.id == "000000010000000200000003FFFFFFFF"
            && plugin_state::readVstPreset(ref.state, chunks) && chunks.component == juce::MemoryBlock("hello", 5)
            && chunks.controller == juce::MemoryBlock("w", 1);
        state = PluginState("<PLUGIN name=\"Synth\" isInstrument=\"1\"/>", {});
        return true;
    };
    const auto xml = juce::parseXML(set);
    require(xml != nullptr, "fixture parses");
    fp::Project p;
    juce::String error;
    require(als::read(*xml, context, p, error), "reads");
    require(p.bpm == 96 && p.numerator == 3 && p.denominator == 4, "tempo and time signature");
    require(p.tempoChanges.size() == 1 && p.tempoChanges[0].beat == 16 && p.tempoChanges[0].bpm == 140, "tempo automation");
    require(p.markers.size() == 1 && p.markers[0].beat == 16 && p.markers[0].name == "Chorus", "locators");
    require(p.scenes.size() == 2 && p.scenes[1] == "Drop", "scenes");
    require(p.master.gain == 0.9, "master volume");
    require(p.returns.size() == 1 && p.returns[0].name == "A-Hall" && p.returns[0].strip.gain == 0.7, "return");
    require(p.tracks.size() == 3, "tracks");
    require(p.tracks[0].kind == fp::TrackKind::group && p.tracks[0].strip.gain == 0.5, "group");
    const auto& bass = p.tracks[1];
    require(bass.name == "Bass" && bass.group == 0 && bass.strip.gain == 0.8 && bass.strip.pan == -0.5 && bass.strip.mute, "strip");
    require(bass.strip.sends.size() == 1 && bass.strip.sends[0].level == 0.25 && bass.strip.sends[0].pre, "send");
    require(bass.automation.size() == 1 && bass.automation[0].points.size() == 3 && bass.automation[0].points[0].beat == 0
            && bass.automation[0].points[2].value == 0.25, "volume automation");
    require(bass.slots.size() == 1 && bass.slots[0].scene == 1 && bass.slots[0].clip.notes[0].pitch == 36
            && bass.slots[0].clip.notes[0].velocity == 1.0f && bass.slots[0].clip.length == 4, "launcher clip");
    require(bass.clips.size() == 1, "arrangement clip");
    const auto& riff = bass.clips[0];
    require(riff.start == 8 && riff.length == 12 && riff.loop && riff.loopStart == 0 && riff.loopLength == 4 && riff.offset == 1,
            "looped clip with a start offset");
    require(riff.notes.size() == 1 && riff.notes[0].pitch == 40 && std::abs(riff.notes[0].velocity - 0.5f) < 0.001f, "disabled notes are left out");
    require(pluginAsked && bass.devices.instrument.bypass, "plugin identity, state and power switch");
    require(p.notes.joinIntoString(" ").contains("Reverb"), "a Live device is reported");
    const auto& vox = p.tracks[2];
    require(vox.group == -1 && vox.clips.size() == 1, "the missing file's clip is left out");
    const auto& take = vox.clips[0];
    require(take.audioFile == "/audio/take.wav" && take.start == 4 && take.length == 8 && take.offset == 2
            && take.warps.size() == 2 && take.warps[1].beat == 12 && take.warps[1].seconds == 8, "warped audio");
    require(take.gain == 0.5 && take.transpose == -2 && take.detune == 10 && take.fadeIn == 1 && take.fadeOut == 0.5, "clip settings");
    require(p.notes.joinIntoString(" ").contains("missing.wav"), "missing audio is reported");
    require(fp::build(p).error.isEmpty(), "builds a session");
}

static void refusesOtherXmlAndDamagedFiles() {
    fp::Project p;
    juce::String error;
    require(!als::read(*juce::parseXML("<Project version=\"1.0\"/>"), {}, p, error) && error.isNotEmpty(), "not a Live set");
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienAls", "", false);
    require(folder.createDirectory().wasOk(), "temp folder");
    const auto file = folder.getChildFile("Song.als");
    require(file.replaceWithText("this is not gzip"), "write");
    require(!als::open(file, {}, p, error) && error.isNotEmpty(), "not gzipped");
    const auto gzip = [&](const juce::String& text) {
        file.deleteFile();
        juce::FileOutputStream out(file);
        juce::GZIPCompressorOutputStream zip(out, 6, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        zip << text;
    };
    gzip("<!DOCTYPE a [<!ENTITY b \"bbbbbbbbbb\">]><Ableton><LiveSet/></Ableton>");
    require(!als::open(file, {}, p, error), "entity declarations are refused");
    gzip(set);
    require(als::open(file, {}, p, error) && p.tracks.size() == 3, "a gzipped set opens");
    folder.deleteRecursively();
}

int main() {
    readsASet();
    refusesOtherXmlAndDamagedFiles();
    std::cout << "AbletonImportTests passed\n";
}
