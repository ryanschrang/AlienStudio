// REQ-30: the neutral model the DAW importers fill, and the one builder that fits it to a session.
#include "ForeignProject.h"
#include <cstdlib>
#include <iostream>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien;
namespace fp = alien::foreign;

static bool mentions(const juce::StringArray& notes, const juce::String& text) {
    for (const auto& n : notes) if (n.containsIgnoreCase(text)) return true;
    return false;
}

// What the builder makes must open: valid, and the same after the project file is written and read again.
static SessionProjectData reopened(const fp::Built& built) {
    require(built.error.isEmpty(), "build reports no error");
    require(built.project.valid(), "built project is valid");
    SessionProjectData again;
    juce::String error;
    require(parseSessionProject(serializeSessionProject(built.project), again, error), "built project reopens");
    return again;
}

static fp::Clip midiClip(double start, double length, std::initializer_list<fp::Note> notes) {
    fp::Clip c;
    c.start = start;
    c.length = length;
    c.notes = notes;
    return c;
}

static void tracksTempoAndMarkers() {
    fp::Project p;
    p.bpm = 93.5;
    p.numerator = 3;
    p.tempoChanges.push_back({12.0, 140.0});
    p.meterChanges.push_back({6.0, 4, 4});
    p.markers.push_back({3.0, "Verse"});
    fp::Track lead;
    lead.name = "Lead";
    lead.strip.gain = 0.5;
    lead.strip.pan = -0.25;
    lead.strip.mute = true;
    lead.clips.push_back(midiClip(3.0, 3.0, {{0.0, 1.0, 64, 0.5f}, {1.5, 0.5, 67, 1.0f}}));
    p.tracks.push_back(lead);

    const auto data = reopened(fp::build(p));
    require(data.bpm == 93.5, "tempo");
    require(data.trackCount() == 1 && data.trackNames[0] == "Lead", "one named track");
    require(data.trackSettings[0].gain == 0.5f && data.trackSettings[0].pan == -0.25f && data.trackSettings[0].mute, "mixer strip");
    const auto& t = data.timeline;
    require(t.meterMap().tickOfBar(1) == 3 * timeline::ticksPerBeat, "3/4 first bar");
    require(t.tempoChanges.size() == 1 && t.tempoChanges[0].tick == 12 * timeline::ticksPerBeat && t.tempoChanges[0].bpm == 140.0, "tempo change");
    require(t.markers.size() == 1 && t.markers[0].name == "Verse" && t.markers[0].tick == 3 * timeline::ticksPerBeat, "marker");
    require(t.regions.size() == 1 && t.regions[0].ownsClip(), "arrangement MIDI is a placement clip");
    require(t.regions[0].start == 3 * timeline::ticksPerBeat && t.regions[0].length == 3 * timeline::ticksPerBeat, "clip position");
    const auto& notes = data.placementClips.at(t.regions[0].clip).pattern->notes;
    require(notes.size() == 2 && notes[0].pitch == 64 && notes[0].lengthSteps == 4.0 && notes[1].startStep == 6.0, "notes in sixteenths");
}

static void longClipsAreSplit() {
    fp::Project p;
    fp::Track t;
    // 40 bars of 4/4 with a note every bar: more than one clip can hold (16 bars).
    fp::Clip c = midiClip(0.0, 160.0, {});
    for (int bar = 0; bar < 40; ++bar) c.notes.push_back({bar * 4.0, 1.0, 60, 0.8f});
    t.clips.push_back(c);
    p.tracks.push_back(t);
    const auto built = fp::build(p);
    const auto data = reopened(built);
    require(data.timeline.regions.size() == 3, "40 bars become three clips");
    std::size_t total = 0;
    for (const auto& [id, clip] : data.placementClips) total += clip.pattern->notes.size();
    require(total == 40, "no note is lost by splitting");
    require(mentions(built.notes, "split"), "splitting is reported");
}

static void loopedClips() {
    fp::Project p;
    fp::Track t;
    fp::Clip c = midiClip(0.0, 16.0, {{0.0, 1.0, 36, 1.0f}});
    c.loop = true;
    c.loopLength = 4.0;
    t.clips.push_back(c);
    p.tracks.push_back(t);
    const auto data = reopened(fp::build(p));
    require(data.timeline.regions.size() == 1 && data.timeline.regions[0].length == 16 * timeline::ticksPerBeat, "one looped region");
    require(data.placementClips.begin()->second.pattern->loopSteps == 16, "one bar loop");
}

static void sessionSlotsReturnsAndGroups() {
    fp::Project p;
    p.scenes = {"Intro", "Drop"};
    fp::Track group;
    group.name = "Band";
    group.kind = fp::TrackKind::group;
    fp::Track bass;
    bass.name = "Bass";
    bass.group = 0;
    bass.strip.sends.push_back({0, 0.25, true});
    bass.slots.push_back({1, midiClip(0.0, 4.0, {{0.0, 2.0, 40, 0.7f}})});
    p.tracks.push_back(group);
    p.tracks.push_back(bass);
    p.returns.push_back({"Reverb", {}});

    const auto data = reopened(fp::build(p));
    require(data.trackCount() == 1, "a group is a bus, not a track");
    require(data.buses[0].used && data.buses[0].name == "Band" && data.trackSettings[0].output == 0, "bus routing");
    require(data.returns[0].used && data.returns[0].name == "Reverb", "return");
    require(data.trackSettings[0].send[0] == 0.25f && data.trackSettings[0].sendPre[0], "pre-fader send");
    require(data.sceneNames[1] == "Drop", "scene name");
    require(data.clips[1][0].pattern->notes.size() == 1 && data.clips[0][0].pattern->notes.empty(), "slot lands in its scene");
}

static void automationBecomesLanes() {
    fp::Project p;
    fp::Track t;
    t.automation.push_back({fp::Target::volume, 0, {{0.0, 1.0}, {8.0, 0.25, true}}});
    t.clips.push_back(midiClip(0.0, 4.0, {{0.0, 1.0, 60, 0.8f}}));
    p.tracks.push_back(t);
    p.master.gain = 0.8;
    p.masterAutomation.push_back({fp::Target::volume, 0, {{0.0, 0.5}}});
    const auto data = reopened(fp::build(p));
    require(data.masterGain == 0.8f, "master volume");
    require(data.timeline.automationLanes.size() == 1 && data.timeline.automationLanes[0].points.size() == 2, "volume lane");
    require(data.timeline.automationLanes[0].points[1].curve == automation::Curve::hold, "hold point");
    require(data.timeline.length() >= 8 * timeline::ticksPerBeat, "song covers the automation");
    require(data.timeline.mixLanes.size() == 1, "master lane");
}

static void audioGoesThroughSessionCells() {
    fp::Project p;
    p.bpm = 120.0;
    fp::Track t;
    t.name = "Vox";
    fp::Clip a;
    a.start = 4.0;
    a.length = 8.0;
    a.audioFile = "/media/take.wav";
    a.audioOffsetSeconds = 1.5;
    a.gain = 0.5;
    a.fadeIn = 1.0;
    a.warps = {{0.0, 1.5}, {8.0, 5.5}};   // a warped clip starts where its map says
    t.clips.push_back(a);
    fp::Clip again = a;
    again.start = 20.0;
    t.clips.push_back(again);
    p.tracks.push_back(t);
    const auto data = reopened(fp::build(p));
    require(data.clips[0][0].audioFilePath == "/media/take.wav", "audio sits in a Session cell");
    require(data.clips[1][0].audioFilePath.isEmpty(), "one cell per file, not per use");
    require(data.timeline.regions.size() == 2, "two audio regions");
    const auto& r = data.timeline.regions[0];
    require(r.playsCell() && r.source == 0 && r.start == 4 * timeline::ticksPerBeat, "region plays the cell");
    require(r.audioOffset == 1.5 && r.gain == 0.5 && r.fadeIn == timeline::ticksPerBeat && r.warp.size() == 2, "audio edits");
}

static void limitsAreReportedNotFatal() {
    fp::Project p;
    p.bpm = 5000.0;
    for (int i = 0; i < maxSessionTracks + 3; ++i) { fp::Track t; t.name = "T" + juce::String(i); p.tracks.push_back(t); }
    for (int i = 0; i < maxReturns + 1; ++i) p.returns.push_back({"R", {}});
    fp::Track& first = p.tracks[0];
    first.strip.gain = 9.0;
    first.strip.sends.push_back({maxReturns, 1.0, false});   // a return that does not fit
    first.clips.push_back(midiClip(-2.0, 4.0, {{0.0, 1.0, 200, 3.0f}, {3.0, 1.0, 60, 0.5f}}));
    const auto built = fp::build(p);
    const auto data = reopened(built);
    require(data.bpm == timeline::maxTempo && data.trackCount() == maxSessionTracks, "clamped");
    require(data.trackSettings[0].gain == 2.0f, "gain clamped");
    require(mentions(built.notes, "tracks") && mentions(built.notes, "return") && mentions(built.notes, "tempo"), "each limit is reported");
}

static void emptyProjectIsRefused() {
    require(fp::build({}).error.isNotEmpty(), "nothing to import is an error");
}

int main() {
    tracksTempoAndMarkers();
    longClipsAreSplit();
    loopedClips();
    sessionSlotsReturnsAndGroups();
    automationBecomesLanes();
    audioGoesThroughSessionCells();
    limitsAreReportedNotFatal();
    emptyProjectIsRefused();
    std::cout << "ForeignProjectTests passed\n";
}
