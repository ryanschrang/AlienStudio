// Group buses (MIX-03): track output routing to a bus or the master, bus level/pan/mute/solo and
// FX, solo across tracks and buses, delay compensation through a latent bus, no allocation while
// mixing, the project format (round trip, older files, damage), undo, stems and freeze with
// buses, and the mixer and plugin panels.
#include "ToneEngine.h"
#include "WavExport.h"
#include "PluginHost.h"
#include "PluginPanel.h"
#include "ProjectController.h"
#include "TrackMixerPanel.h"
#include <algorithm>
#include <cstdlib>
#include <string>
#include <tuple>
#include <iostream>
#include <memory>

static thread_local std::size_t allocations{};
void* operator new(std::size_t n){++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);} void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}void operator delete[](void* p,std::size_t) noexcept{std::free(p);}

static void require(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); } }
static bool approx(float a, float b) { return std::abs(a - b) < 1.0e-4f; }

// Plays a steady 0.2 x gain while a note is held (an instrument), or scales and optionally delays what it is given (an effect).
class TestProcessor final : public juce::AudioProcessor {
public:
    explicit TestProcessor(bool instrument = false, float gain = 1, int latency = 0)
        : juce::AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo(), !instrument).withOutput("Out", juce::AudioChannelSet::stereo(), true)),
          synth(instrument), factor(gain), delay(latency) { setLatencySamples(latency); }
    void prepareToPlay(double, int) override { position = 0; ring.fill(0); active = false; }
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override {
        ++processCalls;
        auto it = midi.begin(); const auto end = midi.end();
        for (int i = 0; i < b.getNumSamples(); ++i) {
            while (it != end && (*it).samplePosition <= i) { const auto m = (*it).getMessage(); if (m.isNoteOn()) active = true; else if (m.isNoteOff() || m.isAllNotesOff() || m.isAllSoundOff()) active = false; ++it; }
            for (int c = 0; c < b.getNumChannels(); ++c) b.setSample(c, i, std::min(ceiling, (synth ? (active ? 0.2f : 0.0f) : b.getSample(c, i)) * factor));
            if (delay) { for (int c = 0; c < 2; ++c) { const auto value = b.getSample(c, i); b.setSample(c, i, ring[static_cast<std::size_t>(c * 16 + position)]); ring[static_cast<std::size_t>(c * 16 + position)] = value; } position = (position + 1) % delay; }
        }
    }
    const juce::String getName() const override { return "Original bus test processor"; }
    bool acceptsMidi() const override { return synth; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; } void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    void getStateInformation(juce::MemoryBlock&) override {} void setStateInformation(const void*, int) override {}
    int processCalls{};
    bool synth{}, active{}; float ceiling{100.0f}; float factor; int delay{}, position{}; std::array<float, 32> ring{};
};

// An engine where track 0 holds a note on a test instrument (0.2) and track 1 on another (0.1).
struct Rig {
    std::unique_ptr<ToneEngine> engine = std::make_unique<ToneEngine>();
    std::array<float, 1024> left{}, right{};
    Rig() {
        engine->prepare(48000); engine->patternMode.store(1); engine->launchQuantizationSteps.store(4);
        instrument(0, 1.0f); instrument(1, 0.5f);
        engine->playing.store(true);
    }
    void instrument(int t, float gain) {
        auto& rack = engine->plugins->racks[static_cast<std::size_t>(t)]; rack.instrumentAssigned = true;
        rack.instrument.processor = std::make_unique<TestProcessor>(true, gain); engine->plugins->prepareSlot(rack.instrument);
        alien::SessionClipLaunch clip; clip.pattern.clear(); clip.pattern.add(60, 0.0, 64.0); clip.clipIndex = 0;
        engine->pianoRollLaunches[static_cast<std::size_t>(t)].publish(clip);
    }
    void effect(int rackIndex, float gain, int latency = 0) {
        auto& rack = engine->plugins->racks[static_cast<std::size_t>(rackIndex)];
        rack.effects[static_cast<std::size_t>(rack.effectCount)].processor = std::make_unique<TestProcessor>(false, gain, latency);
        engine->plugins->prepareSlot(rack.effects[static_cast<std::size_t>(rack.effectCount++)]);
    }
    void render(int blocks = 1) {
        float* outputs[]{left.data(), right.data()};
        for (int b = 0; b < blocks; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 1024, {});
    }
    std::pair<float, float> settled() { render(12); return {left[1023], right[1023]}; }
    alien::TrackControls& track(int t) { return engine->tracks[static_cast<std::size_t>(t)]; }
    alien::BusControls& bus(int b) { return engine->buses[static_cast<std::size_t>(b)]; }
    void route(int t, int b) { bus(b).active.store(true); track(t).output.store(b); }
};

static void busLevels() {
    Rig rig;
    require(approx(rig.settled().first, 0.3f), "both tracks reach the master");
    rig.route(0, 0);
    require(approx(rig.settled().first, 0.3f), "a bus at unity passes its track on unchanged");
    require(rig.bus(0).peak.load() > 0.19f && rig.bus(0).peak.load() < 0.21f && rig.bus(1).peak.load() == 0.0f, "the bus meter shows its track; an empty bus stays dark");
    rig.bus(0).gain.store(0.5f);
    require(approx(rig.settled().first, 0.2f), "the bus fader scales only the tracks routed to it");
    rig.bus(0).gain.store(1.0f); rig.bus(0).pan.store(-1.0f);
    auto [l, r] = rig.settled();
    require(approx(l, 0.3f) && approx(r, 0.1f), "the bus pan uses the track balance law");
    rig.bus(0).pan.store(0.0f); rig.bus(0).mute.store(true);
    require(approx(rig.settled().first, 0.1f), "a muted bus silences its tracks");
    rig.bus(0).mute.store(false);
    rig.effect(alien::PluginRuntime::busIndex(0), 2.0f);
    require(approx(rig.settled().first, 0.5f), "the bus FX process what reaches the bus");
    rig.route(1, 0);
    require(approx(rig.settled().first, 0.6f), "two tracks sum into one bus before its FX");
    rig.track(1).gain.store(0.0f);
    require(approx(rig.settled().first, 0.4f), "a track's fader still applies before the bus");
    rig.track(1).gain.store(1.0f);
    rig.track(1).output.store(3);   // bus 3 does not exist
    require(approx(rig.settled().first, 0.5f), "a track routed to a missing bus plays through the master");
    rig.bus(0).active.store(false);
    require(approx(rig.settled().first, 0.3f), "and so does a track whose bus is deleted");
}

// T1-04 D27: a bus with nothing in it whose fader has stopped gliding is skipped. Its meter still goes dark,
// and a fader moved while it is silent still glides to its new level before the bus is heard again.
static void silentBusSkip() {
    Rig rig;
    rig.route(0, 0);
    require(approx(rig.settled().first, 0.3f) && rig.bus(0).peak.load() > 0.19f, "the bus carries its track");
    rig.track(0).output.store(-1);
    require(approx(rig.settled().first, 0.3f) && rig.bus(0).peak.load() == 0.0f, "an emptied bus meters silence");
    rig.bus(0).gain.store(0.5f);
    rig.render(12);
    rig.track(0).output.store(0);
    rig.render(1);
    require(approx(rig.left[0], 0.2f) && approx(rig.left[1023], 0.2f), "a fader moved while the bus was silent has finished gliding");
    rig.bus(0).gain.store(1.0f);
    rig.render(1);
    require(rig.left[0] < 0.21f && rig.left[1023] > rig.left[0], "a fader moved while the bus plays glides from where it was");
}

// T1-04 D29: a track whose block is silent, with its fader settled and nothing sent, is left out of the
// per-sample mix. Its meter still goes dark, and a fader moved while it is silent still glides.
static void silentTrackSkip() {
    Rig rig;
    auto& voice = *static_cast<TestProcessor*>(rig.engine->plugins->racks[0].instrument.processor.get());
    require(approx(rig.settled().first, 0.3f) && rig.track(0).peak.load() > 0.19f, "the track plays");
    voice.factor = 0.0f;
    require(approx(rig.settled().first, 0.1f) && rig.track(0).peak.load() == 0.0f && rig.track(1).peak.load() > 0.09f,
            "a silent track meters silence and the other still plays");
    rig.track(0).gain.store(0.5f);
    rig.render(12);
    voice.factor = 1.0f;
    rig.render(1);
    require(approx(rig.left[0], 0.2f) && approx(rig.left[1023], 0.2f), "a fader moved while the track was silent has finished gliding");
    rig.track(0).gain.store(1.0f);
    rig.render(1);
    require(rig.left[0] < 0.21f && rig.left[1023] > rig.left[0], "a fader moved while the track plays glides from where it was");
    rig.route(0, 0);
    voice.factor = 0.0f;
    require(approx(rig.settled().first, 0.1f) && rig.bus(0).peak.load() == 0.0f, "a silent track adds nothing to its bus");
    voice.factor = 1.0f;
    require(approx(rig.settled().first, 0.3f) && rig.bus(0).peak.load() > 0.19f, "and is heard through it again once it plays");
}

static void dimSolo() {
    Rig rig;
    rig.route(0, 0);
    rig.engine->cueOutput.soloDim.store(0.5f);
    require(approx(rig.settled().first, 0.3f), "dim solo changes nothing while nothing is soloed");
    rig.track(1).solo.store(true);
    require(approx(rig.settled().first, 0.2f), "the other track, and its bus, play at the dim level");
    rig.track(1).solo.store(false); rig.track(0).solo.store(true);
    require(approx(rig.settled().first, 0.25f), "and so does a track on the master");
    rig.track(1).mute.store(true);
    require(approx(rig.settled().first, 0.2f), "mute still silences a dimmed track");
    rig.track(1).mute.store(false); rig.engine->cueOutput.soloDim.store(0.0f);
    require(approx(rig.settled().first, 0.2f), "with dim off the other track is silent again");
}

// REQ-27: inserts after the fader. A limiter shows the order: before the fader it clips the full signal,
// after it the faded one.
static void postFaderInserts() {
    Rig rig;
    rig.track(1).mute.store(true);
    rig.effect(0, 1.0f);
    static_cast<TestProcessor*>(rig.engine->plugins->racks[0].effects[0].processor.get())->ceiling = 0.15f;
    rig.track(0).gain.store(0.5f);
    require(approx(rig.settled().first, 0.075f), "an ordinary insert is before the fader");
    rig.engine->plugins->setPostFader(0, 1);
    require(approx(rig.settled().first, 0.1f), "a post-fader insert hears the faded signal");
    require(approx(rig.track(0).peak.load(), 0.1f), "and the meter shows what leaves it");
    rig.effect(0, 2.0f);
    require(approx(rig.settled().first, 0.15f), "the last insert is the post-fader one; the one before it stays ahead of the fader");
    rig.engine->plugins->setPostFader(0, 2);
    require(approx(rig.settled().first, 0.2f), "both after the fader, in their order");
    rig.track(0).gain.store(1.0f);
    require(approx(rig.settled().first, 0.3f), "limited, then doubled");
    rig.track(0).mute.store(true);
    require(approx(rig.settled().first, 0.0f), "a muted track sends its post-fader inserts silence");
}
// REQ-27: Control Room keys on the main monitor. Monitoring only, so the meters and exports do not hear them.
static void monitorControls() {
    Rig rig;
    rig.track(0).pan.store(-1.0f);
    auto [l, r] = rig.settled();
    require(approx(l, 0.3f) && approx(r, 0.1f), "a stereo difference to fold down");
    rig.engine->cueOutput.monitorMono.store(true);
    std::tie(l, r) = rig.settled();
    require(approx(l, 0.2f) && approx(r, 0.2f), "Mono sends the same mix to both speakers");
    rig.engine->cueOutput.monitorDim.store(true);
    std::tie(l, r) = rig.settled();
    require(approx(l, 0.02f) && approx(r, 0.02f), "Dim turns the monitor down 20 dB");
    rig.engine->cueOutput.monitorMute.store(true);
    std::tie(l, r) = rig.settled();
    require(l == 0.0f && r == 0.0f, "Mute silences the monitor");
    require(approx(rig.engine->masterControls.peak.load(), 0.3f), "and the master meter still shows the mix");
    rig.engine->cueOutput.monitorMute.store(false); rig.engine->cueOutput.monitorDim.store(false);
    rig.engine->cueOutput.monitorMono.store(false);
    std::tie(l, r) = rig.settled();
    require(approx(l, 0.3f) && approx(r, 0.1f), "with all three off the mix is back as it was");
}

// REQ-27: the Alt key moves the monitor to a second pair of outputs, while the device has that pair open.
static void speakerSets() {
    Rig rig;
    auto& cue = rig.engine->cueOutput;
    std::array<std::array<float, 1024>, 4> out{};
    int channels = 4;
    float jump = 0.0f, last = 0.0f;   // the biggest step between two samples of the second pair
    const auto play = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) {
            float* outputs[]{out[0].data(), out[1].data(), out[2].data(), out[3].data()};
            rig.engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, channels, 1024, {});
            if (channels == 4) for (const float s : out[2]) { jump = std::max(jump, std::abs(s - last)); last = s; }
        }
    };
    const auto at = [&](int c) { return out[static_cast<std::size_t>(c)][1023]; };
    rig.track(0).pan.store(-1.0f);   // 0.3 left, 0.1 right
    cue.activeChannels.store(0b1111);
    cue.altPair.store(2);
    play(12);
    require(approx(at(0), 0.3f) && approx(at(1), 0.1f) && at(2) == 0.0f && at(3) == 0.0f, "the main speakers play and the second pair is silent");
    jump = 0.0f; last = 0.0f;
    const auto before = allocations;
    cue.altSpeakers.store(true);
    play(12);
    require(allocations == before, "switching speakers allocates nothing");
    require(at(0) == 0.0f && at(1) == 0.0f && approx(at(2), 0.3f) && approx(at(3), 0.1f), "Alt moves the mix to the second pair");
    require(jump < 0.01f, "and glides there without a step");
    require(approx(rig.engine->masterControls.peak.load(), 0.3f), "the master meter does not change");
    cue.monitorMono.store(true); cue.monitorDim.store(true);
    play(12);
    require(approx(at(2), 0.02f) && approx(at(3), 0.02f) && at(0) == 0.0f, "Mono and Dim act on the second pair too");
    cue.monitorDim.store(false); cue.monitorMono.store(false); cue.monitorMute.store(true);
    play(12);
    require(at(2) == 0.0f && at(3) == 0.0f, "and so does Mute");
    cue.monitorMute.store(false);
    // A track sent straight to the same outputs is heard with the mix, not replaced by it.
    rig.track(1).output.store(-2);
    play(12);
    require(approx(at(2), 0.3f) && approx(at(3), 0.1f), "a direct track and the mix add up on the shared pair");
    rig.track(1).output.store(-1);
    // Cue on the same pair keeps working, and a pair the device does not have open leaves the main speakers playing.
    cue.target.store(2);
    play(12);
    require(approx(at(2), 0.3f), "Cue can share the pair");
    cue.target.store(alien::cueOnMain);
    cue.altPair.store(4);
    play(12);
    require(approx(at(0), 0.3f) && at(2) == 0.0f, "a pair that is not open falls back to the main speakers");
    cue.altPair.store(2);
    play(12);
    require(at(0) == 0.0f, "back on the second pair");
    cue.activeChannels.store(0b11); channels = 2;
    play(12);
    require(approx(at(0), 0.3f) && approx(at(1), 0.1f), "a device with one pair plays on the main speakers");
}

static void soloAcrossBuses() {
    Rig rig;
    rig.route(0, 0);
    rig.track(0).solo.store(true);
    require(approx(rig.settled().first, 0.2f), "soloing a track keeps its bus audible and silences the others");
    rig.track(0).solo.store(false); rig.track(1).solo.store(true);
    require(approx(rig.settled().first, 0.1f), "soloing a track on the master silences the bus and its tracks");
    rig.track(1).solo.store(false); rig.bus(0).solo.store(true);
    require(approx(rig.settled().first, 0.2f), "soloing a bus keeps its tracks audible and silences the rest");
    rig.route(1, 1); rig.bus(1).solo.store(false);
    require(approx(rig.settled().first, 0.2f), "a soloed bus silences another bus");
    rig.bus(1).solo.store(true);
    require(approx(rig.settled().first, 0.3f), "two soloed buses are both heard");
    rig.bus(1).solo.store(false); rig.bus(0).mute.store(true);
    require(approx(rig.settled().first, 0.0f), "mute beats solo on a bus");
    rig.bus(0).mute.store(false); rig.bus(0).solo.store(false);
    rig.track(0).mute.store(true);
    require(approx(rig.settled().first, 0.1f), "a muted track on a bus is silent");
    rig.track(0).mute.store(false);
    // A soloed track is still heard through its sends; the tracks solo silences send nothing.
    rig.track(0).send[0].store(1.0f); rig.track(1).send[0].store(1.0f);
    rig.track(0).solo.store(true);
    require(approx(rig.settled().first, 0.4f), "a soloed track on a bus is heard through the bus and its return");
    rig.track(0).solo.store(false); rig.bus(1).solo.store(true);
    require(approx(rig.settled().first, 0.2f), "soloing a bus keeps its tracks' sends; the others are silenced with their sends");
    // A bus that does not exist cannot be soloed.
    rig.bus(1).solo.store(false); rig.bus(5).solo.store(true);
    require(approx(rig.settled().first, 0.6f), "the solo switch of a missing bus does nothing");
}

static void busDelayCompensation() {
    Rig rig;
    rig.route(0, 0);
    rig.effect(alien::PluginRuntime::busIndex(0), 1.0f, 4);   // the bus's FX delay it by 4 samples
    rig.track(1).send[0].store(1.0f);                         // track 1: dry to the master and through return A
    auto& plugins = *rig.engine->plugins;
    require(plugins.busLatency() == 4 && plugins.latencySamples() == 4, "the slowest bus chain adds to the reported latency");
    rig.settled();
    rig.engine->playing.store(false); rig.render(); rig.engine->playing.store(true);
    std::vector<float> out;
    for (int b = 0; b < 4; ++b) { rig.render(); out.insert(out.end(), rig.left.begin(), rig.left.end()); }
    std::size_t first = 0; while (first < out.size() && std::abs(out[first]) < 1.0e-6f) ++first;
    require(first == 4, "the first hit is late by exactly the bus latency");
    require(approx(out[first], 0.4f) && approx(out[first + 300], 0.4f), "the bus, the dry track and its return arrive together and stay together");

    // A latent return on top: the bus stage and the return stage add up.
    rig.effect(alien::PluginRuntime::returnIndex(0), 1.0f, 3);
    require(plugins.returnLatency() == 3 && plugins.latencySamples() == 7, "bus and return latencies add up");
    rig.settled();
    rig.engine->playing.store(false); rig.render(); rig.engine->playing.store(true);
    out.clear();
    for (int b = 0; b < 4; ++b) { rig.render(); out.insert(out.end(), rig.left.begin(), rig.left.end()); }
    first = 0; while (first < out.size() && std::abs(out[first]) < 1.0e-6f) ++first;
    require(first == 7 && approx(out[first], 0.4f), "everything still lines up behind both stages");
}

// ROADMAP 7.2 slice 1: a bus can go to another bus (Drum Sub -> All Music -> Master), with loops refused,
// solo and delay compensation following the chain, the format, the command and undo.
static void busRoutingLogic() {
    namespace br = alien::bus_routing;
    auto outs = br::allToMaster();
    auto used = br::Flags{}; used[0] = used[1] = used[2] = used[3] = true;
    require(!br::wouldCycle(outs, 0, -1) && br::wouldCycle(outs, 0, 0) && !br::wouldCycle(outs, 0, 1), "a bus loops only into itself or a chain that returns to it");
    outs[0] = 1; outs[1] = 2;
    require(br::wouldCycle(outs, 2, 0) && br::wouldCycle(outs, 2, 1) && !br::wouldCycle(outs, 2, 3) && !br::wouldCycle(outs, 3, 0), "a longer chain is followed back to the bus");
    require(std::string(br::refusal(outs, used, 2, 0)).size() > 0 && std::string(br::refusal(outs, used, 2, 2)).size() > 0
            && std::string(br::refusal(outs, used, 2, 5)).size() > 0 && std::string(br::refusal(outs, used, 9, 0)).size() > 0
            && std::string(br::refusal(outs, used, 2, 8)).size() > 0 && std::string(br::refusal(outs, used, 2, -2)).size() > 0
            && std::string(br::refusal(outs, used, 2, 3)).empty() && std::string(br::refusal(outs, used, 2, -1)).empty(), "refusals name loops, itself, missing buses and bad slots");
    br::Counts latency{}; latency[0] = 4; latency[1] = 3; latency[2] = 1;
    const auto p = br::plan(outs, used, latency);
    const auto at = [&](int bus) { return std::find(p.order.begin(), p.order.end(), bus) - p.order.begin(); };
    require(at(0) < at(1) && at(1) < at(2), "sources run before the bus they feed");
    require(p.outputLatency[0] == 4 && p.inputLatency[1] == 4 && p.outputLatency[1] == 7 && p.inputLatency[2] == 7 && p.outputLatency[2] == 8 && p.masterLatency == 8,
            "latencies add along the chain, and the master waits for the slowest route");
    require(p.trackDelay[1] == 4 && p.trackDelay[2] == 7 && p.trackDelay[0] == 0 && p.outputDelay[0] == 0 && p.outputDelay[1] == 0 && p.outputDelay[2] == 0
            && p.outputDelay[3] == 8, "tracks wait for the buses ahead of their bus, and a bus off the chain waits for the master");
    br::Outputs looped = br::allToMaster(); looped[0] = 1; looped[1] = 0; looped[2] = 0;
    const auto repaired = br::plan(looped, used, {});
    require(repaired.output[0] == -1 && repaired.output[1] == -1 && repaired.output[2] == 0, "a loop that got in anyway is sent to the master; a bus that merely feeds it keeps its route");
    br::Outputs missing = br::allToMaster(); missing[0] = 6; missing[1] = 1; missing[2] = 99;
    const auto fixed = br::plan(missing, used, {});
    require(fixed.output[0] == -1 && fixed.output[1] == -1 && fixed.output[2] == -1, "a destination that does not exist, or is the bus itself, plays through the master");
}

static void busToBusAudio() {
    Rig rig;   // track 0 plays 0.2, track 1 plays 0.1
    auto& plugins = *rig.engine->plugins;
    rig.route(0, 0); rig.bus(1).active.store(true); plugins.setBusOutput(0, 1);
    require(approx(rig.settled().first, 0.3f), "a bus into a bus at unity passes the track on");
    require(rig.bus(0).peak.load() > 0.19f && rig.bus(1).peak.load() > 0.19f, "both buses meter the signal");
    rig.bus(1).gain.store(0.5f);
    require(approx(rig.settled().first, 0.2f), "the second bus's fader scales what the first sends");
    rig.bus(1).gain.store(1.0f); rig.bus(0).gain.store(0.5f);
    require(approx(rig.settled().first, 0.2f), "and so does the first bus's");
    rig.bus(0).gain.store(1.0f); rig.bus(1).mute.store(true);
    require(approx(rig.settled().first, 0.1f), "muting the destination silences the buses that feed it");
    rig.bus(1).mute.store(false);
    rig.route(1, 1);
    require(approx(rig.settled().first, 0.3f), "tracks routed straight to the destination sum with the bus that feeds it");
    rig.effect(alien::PluginRuntime::busIndex(1), 2.0f);
    require(approx(rig.settled().first, 0.6f), "the destination's FX process both");
    rig.route(1, 7); rig.bus(7).active.store(true);
    rig.engine->plugins->setBusOutput(0, 7); plugins.setBusOutput(7, 1);
    require(approx(rig.settled().first, 0.6f), "a three-bus chain still reaches the master");
    // Solo follows the chain.
    plugins.setBusOutput(7, -1); plugins.setBusOutput(0, 1);
    rig.track(1).output.store(-1);
    rig.track(0).solo.store(true);
    require(approx(rig.settled().first, 0.4f), "soloing a track keeps every bus downstream of it audible");
    rig.track(0).solo.store(false); rig.bus(1).solo.store(true);
    require(approx(rig.settled().first, 0.4f), "soloing the destination keeps the buses that feed it, and their tracks, audible");
    rig.bus(1).solo.store(false); rig.bus(0).solo.store(true);
    require(approx(rig.settled().first, 0.4f), "soloing a source keeps the bus it feeds audible");
    rig.bus(0).solo.store(false);
    // A loop forced into the engine plays through the master and never hangs.
    plugins.setBusOutput(0, 1); plugins.setBusOutput(1, 0);
    const auto looped = rig.settled();
    require(std::isfinite(looped.first) && approx(looped.first, 0.3f), "a loop that got into the engine is broken at the master and stays finite");
}

static void busToBusDelayCompensation() {
    Rig rig;
    auto& plugins = *rig.engine->plugins;
    rig.route(0, 0); rig.route(1, 1);
    rig.bus(1).active.store(true);
    plugins.setBusOutput(0, 1);
    rig.effect(alien::PluginRuntime::busIndex(0), 1.0f, 4);
    rig.effect(alien::PluginRuntime::busIndex(1), 1.0f, 3);
    require(plugins.busLatency() == 7 && plugins.latencySamples() == 7, "chained bus latencies add up");
    rig.settled();
    rig.engine->playing.store(false); rig.render(); rig.engine->playing.store(true);
    std::vector<float> out;
    for (int b = 0; b < 4; ++b) { rig.render(); out.insert(out.end(), rig.left.begin(), rig.left.end()); }
    std::size_t first = 0; while (first < out.size() && std::abs(out[first]) < 1.0e-6f) ++first;
    require(first == 7, "the first hit is late by the whole chain, whichever way a track goes");
    require(approx(out[first], 0.3f) && approx(out[first + 300], 0.3f), "the track through both buses and the one that skips the first arrive together");
    require(plugins.alignmentShortfalls() == 0, "no alignment line was too short for the chain");
}

static void busToBusRealTimeSafety() {
    Rig rig;
    auto& plugins = *rig.engine->plugins;
    rig.route(0, 0); rig.route(1, 2); rig.bus(1).active.store(true);
    plugins.setBusOutput(0, 1); plugins.setBusOutput(1, 2);
    rig.effect(alien::PluginRuntime::busIndex(0), 1.0f, 2);
    rig.render(4);
    const auto before = allocations;
    rig.render(6);
    rig.bus(1).solo.store(true); rig.bus(2).pan.store(0.4f); rig.bus(1).mute.store(true);
    rig.render(6);
    require(allocations == before, "a chain of buses mixes, solos and mutes without allocating");
}

static void busToBusProject() {
    alien::SessionProjectData project;
    project.buses[0] = {true, "Kick", {}};
    project.buses[1] = {true, "Drum Sub", {}};
    project.buses[2] = {true, "All Music", {}};
    project.buses[0].settings.output = 1; project.buses[1].settings.output = 2;
    require(project.valid(), "a chain of buses is a valid project");
    const auto json = alien::serializeSessionProject(project);
    require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 86, "the chain is written in format 86 or later");
    alien::SessionProjectData back; juce::String error;
    require(alien::parseSessionProject(json, back, error), error.toRawUTF8());
    require(back.buses[0].settings.output == 1 && back.buses[1].settings.output == 2 && back.buses[2].settings.output == -1, "bus outputs round-trip");
    require(alien::toProjectData(alien::fromProjectData(back)).buses == project.buses, "and the document keeps them");
    {   // Before format 86 every bus went to the master.
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 85);
        for (auto& b : *old.getDynamicObject()->getProperty("buses").getArray()) b.getDynamicObject()->removeProperty("output");
        alien::SessionProjectData older;
        require(alien::parseSessionProject(juce::JSON::toString(old), older, error), error.toRawUTF8());
        require(older.buses[0].settings.output == -1 && older.buses[1].settings.output == -1, "an older project sends every bus to the master");
    }
    auto damage = [&](const char* what, auto&& mutate) {
        auto copy = juce::JSON::parse(json);
        mutate(copy.getDynamicObject()->getProperty("buses").getArray());
        alien::SessionProjectData out; juce::String why;
        if (alien::parseSessionProject(juce::JSON::toString(copy), out, why)) { std::cerr << "accepted: " << what << '\n'; require(false, "damaged bus routing must be refused"); }
        require(why.isNotEmpty(), "and a reason is given");
    };
    damage("to itself", [](auto* a) { a->getReference(0).getDynamicObject()->setProperty("output", 0); });
    damage("a loop", [](auto* a) { a->getReference(2).getDynamicObject()->setProperty("output", 0); });
    damage("a missing bus", [](auto* a) { a->getReference(0).getDynamicObject()->setProperty("output", 5); });
    damage("a bad slot", [](auto* a) { a->getReference(0).getDynamicObject()->setProperty("output", 8); });
    damage("below the master", [](auto* a) { a->getReference(0).getDynamicObject()->setProperty("output", -2); });
    damage("text", [](auto* a) { a->getReference(0).getDynamicObject()->setProperty("output", "Kick"); });
    damage("no output in format 86", [](auto* a) { a->getReference(0).getDynamicObject()->removeProperty("output"); });
    auto bad = project; bad.buses[2].settings.output = 0;
    require(!bad.valid() && alien::serializeSessionProject(bad).isEmpty(), "a loop in memory is never written");
    bad = project; bad.buses[5].settings.output = 1;
    require(!bad.valid(), "a bus slot that is not in use goes nowhere");
}

static void busToBusController() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    alien::command::CommandEngine commands(c);
    namespace cmd = alien::command;
    c.addBus("Kick"); c.commit("Add bus"); c.addBus("Drum Sub"); c.commit("Add bus"); c.addBus("All Music"); c.commit("Add bus");
    require(commands.execute(cmd::SetBusOutput{0, 1}).changed && c.document().buses[0].settings.output == 1 && engine.plugins->busOutput(0) == 1, "a bus's output goes to the document and the engine");
    require(c.undoLabel() == "Route bus" && cmd::describe(c.document(), cmd::SetBusOutput{0, 1}) == "Send bus \"Kick\" to bus \"Drum Sub\"", "the command is labelled and described");
    require(commands.execute(cmd::SetBusOutput{1, 2}).changed && engine.plugins->busOutput(1) == 2, "a second link makes a chain");
    require(!commands.execute(cmd::SetBusOutput{2, 0}).ok && !commands.execute(cmd::SetBusOutput{2, 1}).ok && !commands.execute(cmd::SetBusOutput{2, 2}).ok
            && c.document().buses[2].settings.output == -1 && engine.plugins->busOutput(2) == -1, "a loop, however long, is refused and changes nothing");
    require(!commands.execute(cmd::SetBusOutput{0, 6}).ok && !commands.execute(cmd::SetBusOutput{5, 0}).ok && !commands.execute(cmd::SetBusOutput{0, 8}).ok
            && !commands.execute(cmd::SetBusOutput{0, -2}).ok, "a missing bus, a bad slot and a bad output are refused");
    const auto same = commands.execute(cmd::SetBusOutput{0, 1});
    require(same.ok && !same.changed, "the same output again is a no-op, not a failure");
    require(alien::toProjectData(c.document()).valid(), "the document stays valid");
    require(commands.execute(cmd::SetBusOutput{1, -1}).changed && engine.plugins->busOutput(1) == -1, "a bus can go back to the master");
    require(commands.execute(cmd::SetBusOutput{1, 2}).changed, "and be sent on again");
    require(c.deleteBus(2) && c.document().buses[1].settings.output == -1 && engine.plugins->busOutput(1) == -1, "deleting a bus sends the buses that fed it to the master");
    c.commit("Delete bus");
    require(c.undo() && c.document().buses[1].settings.output == 2 && engine.plugins->busOutput(1) == 2, "undo brings the link back");
    require(c.undo() && c.document().buses[1].settings.output == -1 && engine.plugins->busOutput(1) == -1, "undo the link");
    require(c.undo() && c.document().buses[1].settings.output == 2, "undo the unlink");
    require(c.redo() && c.document().buses[1].settings.output == -1, "redo it again");
    // The script form.
    juce::String error;
    const auto parsed = cmd::parse("SetBusOutput", juce::JSON::parse(R"({"bus":0,"output":1})"), error);
    require(parsed && std::holds_alternative<cmd::SetBusOutput>(*parsed) && std::get<cmd::SetBusOutput>(*parsed).output == 1, "SetBusOutput parses from a script");
    require(!cmd::parse("SetBusOutput", juce::JSON::parse(R"({"bus":0})"), error), "and needs its output");
}

static void vcaAudio() {
    Rig rig;   // track 0 plays 0.2, track 1 plays 0.1
    rig.track(0).vca.store(0);
    require(approx(rig.settled().first, 0.3f), "a VCA at unity changes nothing");
    rig.engine->vcas[0].set({0.5f, false});
    require(approx(rig.settled().first, 0.2f), "a VCA scales the fader of its member only");
    rig.track(1).vca.store(0);
    require(approx(rig.settled().first, 0.15f), "and every member, keeping their balance");
    rig.track(0).gain.store(0.5f);
    require(approx(rig.settled().first, 0.1f), "the member's own fader still applies, times the VCA's");
    rig.track(0).gain.store(1.0f);
    rig.engine->vcas[0].set({0.5f, true});
    require(approx(rig.settled().first, 0.0f), "a muted VCA silences its members");
    rig.engine->vcas[0].set({1.5f, false});
    require(approx(rig.settled().first, 0.45f), "a VCA can raise its members up to 2x");
    rig.track(0).vca.store(-1); rig.track(1).vca.store(-1);
    require(approx(rig.settled().first, 0.3f), "leaving the VCA restores the faders");
    // A bus follows a VCA too, and it scales what the bus carries.
    rig.route(0, 0); rig.bus(0).vca.store(1); rig.engine->vcas[1].set({0.25f, false});
    require(approx(rig.settled().first, 0.15f), "a bus follows its VCA");
    rig.engine->vcas[1].set({0.25f, true});
    require(approx(rig.settled().first, 0.1f), "a muted VCA silences the bus");
    rig.engine->vcas[1].set({1.0f, false});
    // Sends: a pre-fader send ignores the fader but follows a VCA mute through the member's mute.
    rig.bus(0).vca.store(-1);
    rig.track(1).vca.store(2); rig.engine->vcas[2].set({0.0f, false});
    require(approx(rig.settled().first, 0.2f), "a VCA at zero silences its members");
    // Real time: moving VCAs and re-assigning members allocates nothing.
    rig.render(4);
    const auto before = allocations;
    for (int i = 0; i < 8; ++i) {
        rig.engine->vcas[static_cast<std::size_t>(i)].set({0.25f * static_cast<float>(i % 4), i % 2 == 0});
        rig.track(0).vca.store(i % 4 - 1); rig.bus(0).vca.store(i % 3 - 1);
        rig.render(2);
    }
    require(allocations == before, "VCAs allocate nothing while mixing");
}

static void vcaProject() {
    alien::SessionProjectData project;
    project.buses[0] = {true, "Drums", {}};
    project.buses[0].settings.vca = 2;
    project.trackSettings[0].vca = 0; project.trackSettings[3].vca = 7;
    project.vcas[0] = {0.5f, false}; project.vcas[7] = {1.25f, true};
    require(project.valid(), "a project with VCA faders is valid");
    const auto json = alien::serializeSessionProject(project);
    require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 88, "written in format 88 or later");
    alien::SessionProjectData back; juce::String error;
    require(alien::parseSessionProject(json, back, error), error.toRawUTF8());
    require(back.trackSettings[0].vca == 0 && back.trackSettings[3].vca == 7 && back.trackSettings[1].vca == -1 && back.buses[0].settings.vca == 2
            && back.vcas == project.vcas, "members and levels round-trip");
    auto dd = alien::toProjectData(alien::fromProjectData(back));
    require(dd.vcas == project.vcas, "and the document keeps them");
    {   // Before format 88 there were none.
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 87);
        old.getDynamicObject()->removeProperty("vcas");
        alien::SessionProjectData out;
        require(!alien::parseSessionProject(juce::JSON::toString(old), out, error), "format 86 cannot name a VCA for a member");
    }
    auto damage = [&](const char* what, auto&& mutate) {
        auto copy = juce::JSON::parse(json);
        mutate(copy.getDynamicObject());
        alien::SessionProjectData out; juce::String why;
        if (alien::parseSessionProject(juce::JSON::toString(copy), out, why)) { std::cerr << "accepted: " << what << '\n'; require(false, "damaged VCA data must be refused"); }
        require(why.isNotEmpty(), "and a reason is given");
    };
    damage("no vcas", [](auto* o) { o->removeProperty("vcas"); });
    damage("seven vcas", [](auto* o) { auto v = o->getProperty("vcas"); v.getArray()->removeLast(); o->setProperty("vcas", v); });
    damage("a level past 2", [](auto* o) { o->getProperty("vcas").getArray()->getReference(0).getDynamicObject()->setProperty("gain", 3.0); });
    damage("a text mute", [](auto* o) { o->getProperty("vcas").getArray()->getReference(0).getDynamicObject()->setProperty("mute", "yes"); });
    damage("a track on vca 8", [](auto* o) { o->getProperty("trackSettings").getArray()->getReference(0).getDynamicObject()->setProperty("vca", 8); });
    damage("a bus on vca -2", [](auto* o) { o->getProperty("buses").getArray()->getReference(0).getDynamicObject()->setProperty("vca", -2); });
    auto bad = project; bad.vcas[3].gain = 2.5f;
    require(!bad.valid() && alien::serializeSessionProject(bad).isEmpty(), "a level out of range is never written");
    bad = project; bad.trackSettings[0].vca = 8;
    require(!bad.valid(), "a VCA number out of range is not valid");
}

static void vcaController() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    alien::command::CommandEngine commands(c);
    namespace cmd = alien::command;
    c.addBus("Drums"); c.commit("Add bus");
    require(commands.execute(cmd::SetVca{0, 0.5, false}).changed && c.document().vcas[0].gain == 0.5f && engine.vcas[0].gain.load() == 0.5f, "a VCA level goes to the document and the engine");
    require(c.undoLabel() == "Set VCA fader" && cmd::describe(c.document(), cmd::SetVca{0, 0.5, true}).contains("VCA 1"), "the command is labelled and described");
    require(commands.execute(cmd::SetMemberVca{false, 1, 0}).changed && c.document().tracks[1].settings.vca == 0 && engine.tracks[1].vca.load() == 0, "a track joins a VCA");
    require(commands.execute(cmd::SetMemberVca{true, 0, 0}).changed && c.document().buses[0].settings.vca == 0 && engine.buses[0].vca.load() == 0, "so does a bus");
    require(cmd::describe(c.document(), cmd::SetMemberVca{true, 0, 0}).contains("VCA 1"), "and is described");
    const auto same = commands.execute(cmd::SetMemberVca{false, 1, 0});
    require(same.ok && !same.changed, "the same VCA again is a no-op, not a failure");
    require(!commands.execute(cmd::SetVca{8, 1.0, false}).ok && !commands.execute(cmd::SetVca{-1, 1.0, false}).ok && !commands.execute(cmd::SetVca{0, 2.5, false}).ok
            && !commands.execute(cmd::SetVca{0, -0.1, false}).ok && !commands.execute(cmd::SetVca{0, std::nan(""), false}).ok, "a bad VCA or level is refused");
    require(!commands.execute(cmd::SetMemberVca{false, 1, 8}).ok && !commands.execute(cmd::SetMemberVca{false, 99, 0}).ok && !commands.execute(cmd::SetMemberVca{true, 5, 0}).ok
            && !commands.execute(cmd::SetMemberVca{true, 0, -2}).ok, "a bad VCA, track or unused bus is refused");
    require(alien::toProjectData(c.document()).valid(), "the document stays valid");
    require(commands.execute(cmd::SetMemberVca{false, 1, -1}).changed && engine.tracks[1].vca.load() == -1, "a track can leave");
    require(c.undo() && c.document().tracks[1].settings.vca == 0 && engine.tracks[1].vca.load() == 0, "undo puts it back");
    require(c.redo() && c.document().tracks[1].settings.vca == -1, "redo takes it out again");
    require(commands.execute(cmd::SetVca{0, 1.0, true}).changed && engine.vcas[0].mute.load(), "a VCA can be muted");
    require(c.deleteBus(0) && c.document().buses[0].settings.vca == -1, "deleting a bus drops its VCA membership");
    c.commit("Delete bus");
    juce::String error;
    const auto parsed = cmd::parse("SetVca", juce::JSON::parse(R"({"vca":2,"gain":0.5,"muted":true})"), error);
    require(parsed && std::holds_alternative<cmd::SetVca>(*parsed) && std::get<cmd::SetVca>(*parsed).vca == 2 && std::get<cmd::SetVca>(*parsed).muted, "SetVca parses from a script");
    const auto member = cmd::parse("SetMemberVca", juce::JSON::parse(R"({"bus":true,"index":1,"vca":3})"), error);
    require(member && std::holds_alternative<cmd::SetMemberVca>(*member) && std::get<cmd::SetMemberVca>(*member).bus, "SetMemberVca parses from a script");
    require(!cmd::parse("SetMemberVca", juce::JSON::parse(R"({"index":1})"), error), "and needs its VCA");
}

static void busToBusPanel() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    alien::TrackMixerPanel panel(c, engine.tracks, engine.returns, engine.masterControls, engine.buses);
    panel.setSize(1600, 720);
    for (int i = 0; i < 3; ++i) { panel.addBusControl().triggerClick(); juce::MessageManager::getInstance()->runDispatchLoopUntil(20); }
    panel.refreshSettings();
    require(panel.busStripCount() == 3 && panel.busStrip(0) != nullptr, "three buses have three strips");
    auto& box = panel.busStrip(0)->outputBox();
    require(box.getNumItems() == 3 && box.getSelectedId() == 1, "a bus's output menu lists the master and the other buses");
    require(panel.chooseBusOutput(0, 1) && c.document().buses[0].settings.output == 1, "choosing a bus routes to it");
    panel.refreshSettings();
    require(panel.busStrip(0)->outputBox().getSelectedId() == 3, "and the menu shows it");
    require(!panel.busStrip(1)->outputBox().isItemEnabled(2) && panel.busStrip(1)->outputBox().isItemEnabled(4), "a bus that would loop back is greyed out");
    require(!panel.chooseBusOutput(1, 0) && c.document().buses[1].settings.output == -1, "a refused choice changes nothing");
}

static void vcaPanel() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    alien::TrackMixerPanel panel(c, engine.tracks, engine.returns, engine.masterControls, engine.buses);
    panel.setSize(1600, 720);
    panel.addBusControl().triggerClick(); juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    panel.refreshSettings();
    require(panel.vcaStripCount() == 0 && panel.trackStrip(0) != nullptr && panel.busStrip(0) != nullptr, "no VCA strip until something follows one");
    require(panel.trackStrip(0)->vcaChoice().getNumItems() == 1 + alien::maxVcas && panel.trackStrip(0)->vcaChoice().getSelectedId() == 1, "a track's menu lists no VCA and each VCA");
    require(panel.chooseVca(false, 0, 2) && c.document().tracks[0].settings.vca == 2, "choosing a VCA puts the track on it");
    require(panel.vcaStripCount() == 1 && panel.vcaStrip(2) != nullptr && panel.trackStrip(0)->vcaChoice().getSelectedId() == 4, "its strip appears and the menu shows it");
    require(panel.chooseVca(true, 0, 2) && panel.busStrip(0)->vcaChoice().getSelectedId() == 4 && panel.vcaStripCount() == 1, "a bus joins the same strip");
    panel.vcaStrip(2)->level().setValue(50.0, juce::sendNotificationSync);
    require(c.document().vcas[2].gain == 0.5f && engine.vcas[2].gain.load() == 0.5f, "the VCA fader sets its level");
    panel.vcaStrip(2)->muteButton().setToggleState(true, juce::sendNotificationSync);
    require(c.document().vcas[2].mute && engine.vcas[2].mute.load(), "and its mute");
    require(!panel.chooseVca(false, 0, 2), "choosing the same VCA again changes nothing");
    require(panel.chooseVca(false, 0, -1) && panel.chooseVca(true, 0, -1) && panel.vcaStripCount() == 0, "its strip goes when nothing follows it");
    require(c.document().vcas[2].gain == 0.5f, "and the VCA keeps its level");
}

static void realTimeSafety() {
    Rig rig;
    rig.route(0, 0); rig.route(1, 7);
    rig.effect(alien::PluginRuntime::busIndex(0), 1.0f, 2);
    rig.track(0).send[1].store(0.5f);
    rig.render(4);
    const auto before = allocations;
    rig.render(6);
    rig.bus(0).solo.store(true); rig.bus(7).pan.store(0.4f); rig.track(1).output.store(-1);
    rig.render(6);
    rig.bus(0).active.store(false); rig.track(0).solo.store(true); rig.bus(7).mute.store(true);
    rig.render(6);
    require(allocations == before, "routing through buses, soloing and re-routing allocate nothing");
}

static void projectFormat() {
    alien::SessionProjectData project;
    project.buses[2] = {true, "Drums", {0.5f, -0.25f, true, false}};
    project.buses[5] = {true, "Vocals", {1.5f, 0.0f, false, true}};
    project.trackSettings[0].output = 2; project.trackSettings[3].output = 5;
    juce::PluginDescription desc; desc.name = "Missing glue compressor"; desc.pluginFormatName = "VST3"; desc.fileOrIdentifier = "/missing/glue.vst3";
    project.busPlugins[2].effects.push_back({desc.createXml()->toString(), "YWJj", false});
    require(project.valid(), "a project with group buses is valid");
    const auto json = alien::serializeSessionProject(project);
    require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 19, "projects with buses are written as format 19 or later");
    alien::SessionProjectData back; juce::String error;
    require(alien::parseSessionProject(json, back, error), "and parse");
    require(back.buses == project.buses && back.busPlugins == project.busPlugins && back.trackSettings[0].output == 2
            && back.trackSettings[3].output == 5 && back.trackSettings[1].output == -1, "buses, their FX and track outputs round-trip");
    {   // The document keeps them too.
        const auto doc = alien::fromProjectData(back);
        require(doc.buses[2].used && doc.buses[2].name == "Drums" && doc.buses[2].plugins == project.busPlugins[2] && !doc.buses[0].used
                && alien::toProjectData(doc).buses == project.buses, "the document round-trips buses");
    }
    {   // Format 17 (before buses): every track goes to the master.
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 17);
        old.getDynamicObject()->removeProperty("buses");
        for (auto& t : *old.getDynamicObject()->getProperty("trackSettings").getArray()) t.getDynamicObject()->removeProperty("output");
        alien::SessionProjectData older;
        require(alien::parseSessionProject(juce::JSON::toString(old), older, error), error.toRawUTF8());
        bool master = true;
        for (const auto& t : older.trackSettings) master = master && t.output == -1;
        require(master && older.buses == alien::SessionBuses{} && older.busPlugins == alien::BusRacks{}, "an older project opens with every track to the master and no buses");
    }
    auto damage = [&](const char* what, auto&& mutate) {
        auto copy = juce::JSON::parse(json);
        mutate(copy.getDynamicObject());
        alien::SessionProjectData out; juce::String why;
        if (alien::parseSessionProject(juce::JSON::toString(copy), out, why)) { std::cerr << "accepted: " << what << '\n'; require(false, "damaged bus routing must be refused"); }
        require(why.isNotEmpty(), "and a reason is given");
    };
    auto track = [](juce::DynamicObject* root, int t) { return root->getProperty("trackSettings").getArray()->getReference(t).getDynamicObject(); };
    auto bus = [](juce::DynamicObject* root, int i) { return root->getProperty("buses").getArray()->getReference(i).getDynamicObject(); };
    damage("output to slot 99", [&](auto* root) { track(root, 0)->setProperty("output", 99); });
    damage("output -2", [&](auto* root) { track(root, 0)->setProperty("output", -2); });
    damage("output to an unused slot", [&](auto* root) { track(root, 0)->setProperty("output", 4); });
    damage("text output", [&](auto* root) { track(root, 0)->setProperty("output", "Drums"); });
    damage("format 19 without an output", [&](auto* root) { track(root, 1)->removeProperty("output"); });
    damage("format 19 without buses", [&](auto* root) { root->removeProperty("buses"); });
    damage("buses not a list", [&](auto* root) { root->setProperty("buses", 3); });
    damage("slot 8", [&](auto* root) { bus(root, 0)->setProperty("slot", alien::maxBuses); });
    damage("two buses in one slot", [&](auto* root) { bus(root, 1)->setProperty("slot", 2); });
    damage("bus gain 3", [&](auto* root) { bus(root, 0)->setProperty("gain", 3.0); });
    damage("bus pan -2", [&](auto* root) { bus(root, 0)->setProperty("pan", -2.0); });
    damage("numeric bus solo", [&](auto* root) { bus(root, 0)->setProperty("solo", 1); });
    damage("empty bus name", [&](auto* root) { bus(root, 0)->setProperty("name", "  "); });
    damage("bus without plugins", [&](auto* root) { bus(root, 0)->removeProperty("plugins"); });
    damage("an instrument on a bus", [&](auto* root) {
        bus(root, 1)->setProperty("plugins", alien::rackToVar(alien::PluginRackState{{desc.createXml()->toString(), {}, false}, {}})); });
    {   // In memory: FX in an unused slot, or a track pointing at one, is not a valid project.
        auto bad = project; bad.busPlugins[0] = project.busPlugins[2];
        require(!bad.valid(), "FX in an unused bus slot are refused");
        bad = project; bad.trackSettings[2].output = 1;
        require(!bad.valid() && alien::serializeSessionProject(bad).isEmpty(), "a track routed to an unused slot is never written");
    }
}

static void controllerAndUndo() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    const int drums = c.addBus("Drums");
    require(drums == 0 && c.document().buses[0].used && c.document().buses[0].name == "Drums" && engine.buses[0].active.load(), "adding a bus takes the first slot and tells the engine");
    c.commit("Add bus");
    require(c.addBus() == 1 && c.document().buses[1].name == "Bus 1", "an unnamed bus gets the next free default name");
    c.commit("Add bus");
    require(c.setTrackOutput(2, 1) && engine.tracks[2].output.load() == 1 && c.document().tracks[2].settings.output == 1, "a track's output goes to the engine and the document");
    require(!c.setTrackOutput(2, 1) && !c.setTrackOutput(2, 6) && !c.setTrackOutput(9, 0) && !c.setTrackOutput(0, -3), "no change, an unused bus, a missing track or a bad output is refused");
    c.commit("Change track output");
    engine.buses[1].gain.store(0.25f); engine.buses[1].solo.store(true); c.busSettingsEdited(1); c.commit("Bus mix");
    require(c.document().buses[1].settings == (alien::BusSettings{0.25f, 0.0f, false, true}), "bus strip edits reach the document");
    engine.buses[1].gain.store(5.0f); c.busSettingsEdited(1);
    require(c.document().buses[1].settings.gain == 0.25f, "an out-of-range bus level never reaches the document");
    engine.buses[1].gain.store(0.25f);
    require(c.renameBus(1, "  Keys  ") && c.document().buses[1].name == "Keys" && !c.renameBus(1, " ") && !c.renameBus(4, "X"), "renaming trims, and refuses empty names and unused slots");
    c.commit("Rename bus");
    require(c.deleteBus(1) && !c.document().buses[1].used && c.document().tracks[2].settings.output == -1 && engine.tracks[2].output.load() == -1
            && !engine.buses[1].active.load(), "deleting a bus sends its tracks back to the master");
    c.commit("Delete bus");
    require(alien::toProjectData(c.document()).valid(), "the document stays valid");
    require(c.undo() && c.document().buses[1].used && c.document().buses[1].name == "Keys" && c.document().tracks[2].settings.output == 1
            && engine.tracks[2].output.load() == 1 && engine.buses[1].active.load() && engine.buses[1].solo.load(), "undo brings the bus, its strip and its tracks back");
    require(c.undo() && c.document().buses[1].name == "Bus 1", "undo rename");
    require(c.undo() && c.document().buses[1].settings == alien::BusSettings{} && engine.buses[1].gain.load() == 1.0f, "undo the bus strip edit");
    require(c.undo() && c.document().tracks[2].settings.output == -1 && engine.tracks[2].output.load() == -1, "undo the output change");
    require(c.undo() && !c.document().buses[1].used && !engine.buses[1].active.load(), "undo the second bus");
    require(c.redo() && c.redo() && c.redo() && c.redo() && c.redo() && !c.document().buses[1].used && c.document().tracks[2].settings.output == -1, "redo replays all of it");
    for (int b = 2; b <= alien::maxBuses; ++b) c.addBus();
    require(c.addBus() == -1, "there are at most eight buses");
}

static void panels() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    c.pushDocumentToEngine();
    alien::TrackMixerPanel panel(c, engine.tracks, engine.returns, engine.masterControls, engine.buses);
    panel.setSize(1600, 720);
    juce::StringArray routing; int busEdits = 0, busCommands = 0;
    panel.onTrackOutputCommandExecuted = [&] { routing.add(c.undoLabel()); };   // the command owns the undo step
    panel.onBusCommandExecuted = [&] { routing.add(c.undoLabel()); ++busCommands; };   // the command owns the undo step
    panel.onStripCommandExecuted = [&] { ++busEdits; };
    require(panel.busStripCount() == 0 && panel.addBusControl().isEnabled(), "a new project has no buses and can add one");
    panel.addBusControl().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(panel.busStripCount() == 1 && routing.size() == 1 && routing[0] == "Add bus" && c.undoLabel() == "Add bus", "Add bus makes a strip and one undo step");
    auto* strip = panel.trackStrip(1);
    require(strip != nullptr && strip->outputBox().getNumItems() == 2 && strip->outputBox().getText() == "Master", "a track's Output lists the master and the bus");
    strip->outputBox().setSelectedId(2, juce::sendNotificationSync);
    require(c.document().tracks[1].settings.output == 0 && engine.tracks[1].output.load() == 0 && routing[1] == "Set track output" && c.undoLabel() == "Set track output",
            "choosing the bus routes the track");
    require(panel.trackStrip(1)->outputBox().getText() == "Bus 1", "and the menu shows it");
    {   // A refused choice runs nothing and puts the menu back; a repeat records nothing; Undo moves the menu.
        const auto steps = routing.size();
        c.setExternalBusy(true);
        panel.trackStrip(1)->outputBox().setSelectedId(1, juce::sendNotificationSync);
        c.setExternalBusy(false);
        require(c.document().tracks[1].settings.output == 0 && engine.tracks[1].output.load() == 0 && routing.size() == steps && panel.trackStrip(1)->outputBox().getText() == "Bus 1", "a busy project refuses and the menu goes back");
        require(!panel.chooseOutput(1, 0) && routing.size() == steps, "choosing the same output records nothing");
        require(c.undo() && engine.tracks[1].output.load() == -1, "one Undo sends the track back");
        panel.refreshSettings();
        require(panel.trackStrip(1)->outputBox().getText() == "Master", "and the menu follows Undo");
        require(c.redo() && engine.tracks[1].output.load() == 0, "Redo routes it again");
        panel.refreshSettings();
    }
    {   // T1-11: the strips read in Spanish after a language change, and back again. Names that tests find stay.
        namespace locale = alien::locale;
        const auto spanish = [](locale::Id id) { locale::setLanguage(locale::Language::spanish); auto t = locale::tr(id); locale::setLanguage(locale::Language::english); return t; };
        locale::setLanguage(locale::Language::spanish);
        panel.applyLanguage();
        locale::setLanguage(locale::Language::english);
        require(panel.addBusControl().getButtonText() == spanish(locale::Id::mixAddBus)
                    && panel.addBusControl().getButtonText() != "Add bus", "the panel's buttons read in Spanish");
        require(panel.busStrip(0)->balance().getTooltip().startsWith("Balance est") && panel.busStrip(0)->balance().getName() == "Bus 1 balance",
                "a bus strip's tooltip is in Spanish and its name is unchanged");
        require(panel.trackStrip(1)->outputBox().getTooltip() == spanish(locale::Id::mixOutputTip), "and so is a track strip's");
        panel.applyLanguage();
        require(panel.addBusControl().getButtonText() == "Add bus" && panel.busStrip(0)->balance().getTooltip() == "Bus 1 stereo balance. Double-click to centre.",
                "English comes back");
    }
    auto* busStrip = panel.busStrip(0);
    require(busStrip != nullptr && busStrip->isVisible() && busStrip->getWidth() > 60, "the bus strip is laid out");
    require(busStrip->getX() > panel.trackStrip(3)->getRight(), "after the track strips");
    busStrip->volume().setValue(50.0, juce::sendNotificationSync);
    require(approx(engine.buses[0].gain.load(), 0.5f) && busEdits == 1 && c.document().buses[0].settings.gain == 0.5f && c.undoLabel() == "Set bus volume", "its fader runs the named command");
    {   // One drag is one undo step, and the fader follows Undo.
        const auto before = c.document().buses[0].settings;
        busStrip->balance().onDragStart();
        busStrip->balance().setValue(-40.0, juce::sendNotificationSync);
        juce::Thread::sleep(alien::DocumentHistory::coalesceMilliseconds + 20);
        busStrip->balance().setValue(40.0, juce::sendNotificationSync);
        busStrip->balance().onDragEnd();
        require(c.undoLabel() == "Set bus pan" && approx(engine.buses[0].pan.load(), 0.4f) && c.undo() && c.document().buses[0].settings == before && c.undoLabel() == "Set bus volume", "one bus pan drag is one undo step");
        panel.refreshSettings();
        require(panel.busStrip(0)->balance().getValue() == 0.0, "and the knob follows Undo");
    }
    busStrip->muteButton().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(engine.buses[0].mute.load() && c.document().buses[0].settings.mute && c.undoLabel() == "Set bus mute", "its mute button runs the named command");
    busStrip->soloButton().triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(engine.buses[0].solo.load() && c.document().buses[0].settings.solo && c.undoLabel() == "Set bus solo", "its solo button solos the bus");
    {   // A drag that outlives its bus is refused, even when a new bus takes the slot.
        c.markAsNewBaseline();
        busStrip->volume().onDragStart();
        auto replaced = c.document();
        require(c.deleteBus(0) && c.addBus() == 0, "the slot changes hands");
        c.commit("Fixture");
        const auto settled = c.document();
        busStrip->volume().setValue(10.0, juce::sendNotificationSync);
        busStrip->volume().onDragEnd();
        require(alien::sameContent(settled, c.document()), "a stale drag changes nothing");
        require(c.undo() && alien::sameContent(replaced, c.document()), "undo the fixture");
        panel.refreshSettings();
        busStrip = panel.busStrip(0);
    }
    require(panel.renameBus(0, "Drums") && panel.trackStrip(1)->outputBox().getText() == "Drums" && c.undoLabel() == "Rename bus", "renaming the bus renames it in every Output menu");
    require(!panel.renameBus(0, "Drums") && !panel.renameBus(0, "  ") && !panel.renameBus(7, "X"), "a same name, a blank name and an unused slot do nothing");
    for (int b = 1; b < alien::maxBuses; ++b) panel.addBus();
    require(panel.busStripCount() == alien::maxBuses && !panel.addBusControl().isEnabled(), "Add bus is disabled with eight buses");
    bool captured = false;
    panel.beforeBusDeleted = [&] { captured = true; };
    engine.recording.phase.store(alien::RecordControls::recording);
    require(!panel.deleteBus(0) && !captured && panel.busStrip(0) != nullptr, "recording refuses a deletion before plugin state is captured");
    panel.busStrip(0)->volume().setValue(25.0, juce::sendNotificationSync);
    require(c.document().buses[0].settings.gain == 0.25f, "and leaves the bus fader working");
    engine.recording.phase.store(alien::RecordControls::idle);
    require(panel.deleteBus(0) && captured && panel.busStrip(0) == nullptr && panel.trackStrip(1)->outputBox().getText() == "Master"
            && c.document().tracks[1].settings.output == -1, "deleting a bus removes its strip and sends its track to the master");
    require(c.undoLabel() == "Delete bus" && routing[routing.size() - 1] == "Delete bus", "the command owns the undo step");
    require(c.undo() && c.document().buses[0].used && c.document().tracks[1].settings.output == 0, "deleting a bus is undoable");
    panel.refreshSettings();
    require(panel.busStrip(0) != nullptr && panel.busStrip(0)->nameButton().getButtonText() == "Drums", "an undone deletion brings the strip back");

    // The plugin panel offers each bus's FX rack, without an instrument slot.
    alien::PluginPanel plugins;
    juce::KnownPluginList none;
    std::array<juce::String, alien::maxBuses> names; names[3] = "Strings";
    plugins.refresh({"Track 1"}, {}, none, names);
    juce::ComboBox* target = nullptr;
    for (auto* child : plugins.getChildren()) if (child->getName().startsWith("Plugin destination")) target = dynamic_cast<juce::ComboBox*>(child);
    require(target != nullptr, "the plugin panel has a destination chooser");
    juce::StringArray items; for (int i = 0; i < target->getNumItems(); ++i) items.add(target->getItemText(i));
    require(items.contains("Strings FX (bus)") && items.size() == 1 + 1 + alien::defaultReturns + 1, "it lists only the buses in use");
    target->setSelectedId(alien::PluginRuntime::busIndex(3) + 1, juce::sendNotificationSync);
    plugins.refresh({"Track 1"}, {}, none, names);
    require(plugins.destination() == alien::PluginRuntime::busIndex(3), "choosing a bus targets its rack");
    plugins.refresh({"Track 1"}, {}, none, {});
    require(plugins.destination() == alien::maxSessionTracks, "a deleted bus falls back to Master FX");

    // The plugin host keeps a bus's saved FX even when the plugin is missing.
    auto runtime = std::make_unique<alien::PluginRuntime>();
    alien::PluginHost host(*runtime);
    juce::PluginDescription desc; desc.name = "Missing bus EQ"; desc.pluginFormatName = "VST3"; desc.fileOrIdentifier = "/missing/eq.vst3";
    std::vector<alien::PluginRackState> tracks(4); alien::PluginRackState master; alien::ReturnRacks returns; alien::BusRacks buses;
    buses[6].effects.push_back({desc.createXml()->toString(), "YWJj", true});
    const auto saved = buses;
    const auto errors = host.restore(tracks, master, returns, buses, 48000);
    require(errors.isNotEmpty() && runtime->racks[static_cast<std::size_t>(alien::PluginRuntime::busIndex(6))].effectCount == 1, "a missing bus FX is reported and its slot kept");
    host.snapshot(tracks, master, returns, buses);
    require(buses == saved, "and its saved state survives a snapshot");

    // REQ-09: loading one changed rack leaves the others' plugins running.
    {
        auto live = std::make_unique<alien::PluginRuntime>();
        alien::PluginHost keeper(*live);
        const auto eq = alien::stock::describe(alien::stock::catalog[0]).createXml()->toString();
        std::vector<alien::PluginRackState> racks(4); alien::PluginRackState out; alien::ReturnRacks r; alien::BusRacks b;
        racks[0].effects.push_back({eq, {}});
        require(keeper.restore(racks, out, r, b, 48000).isEmpty(), "fixture: a stock effect loads");
        keeper.snapshot(racks, out, r, b);
        auto* first = live->racks[0].effects[0].processor.get();
        racks[1].effects.push_back({eq, {}});
        require(keeper.restore(racks, out, r, b, 48000, true).isEmpty() && live->racks[0].effects[0].processor.get() == first
                && live->racks[1].effects[0].processor != nullptr, "adding a plugin leaves the other rack loaded");
        keeper.snapshot(racks, out, r, b);
        auto* parameter = first->getParameters()[0];
        const float saved = parameter->getValue();
        parameter->setValueNotifyingHost(saved < 0.5f ? 1.0f : 0.0f);
        // The new processor may sit at the old one's address, so look at what it holds instead.
        require(keeper.restore(racks, out, r, b, 48000, true).isEmpty()
                && std::abs(live->racks[0].effects[0].processor->getParameters()[0]->getValue() - saved) < 0.001f,
                "a live change the project does not have is loaded over");
        keeper.restore(racks, out, r, b, 48000);
        require(live->racks[0].effects[0].processor != nullptr, "a full restore still loads everything");
    }
}

static void stemCaptureWithBuses() {
    Rig rig;
    rig.route(0, 0);
    rig.effect(alien::PluginRuntime::busIndex(0), 1.0f, 4);
    rig.effect(alien::PluginRuntime::returnIndex(0), 1.0f, 2);
    rig.track(1).send[0].store(0.5f);
    rig.settled();
    rig.engine->stemCapture = std::make_unique<alien::StemCapture>();
    rig.engine->stemCapture->prepare(*rig.engine->plugins);
    rig.engine->playing.store(false); rig.render(); rig.engine->playing.store(true);
    std::array<float, 512> l{}, r{};
    float* outputs[]{l.data(), r.data()};
    const auto before = allocations;
    rig.engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
    require(allocations == before, "capturing bus stems allocates nothing on the audio callback");
    const auto& buses = rig.engine->stemCapture->buses;
    for (int i = 0; i < 512; ++i) {
        // Track 0 goes into bus 0, so its own file is left out of the sum.
        float sum = 0; for (std::size_t b = 1; b < buses.size(); ++b) sum += buses[b].getSample(0, i);
        require(approx(sum, l[static_cast<std::size_t>(i)]), "bus, track, return and rack stems reconstruct the pre-master mix");
    }
    const auto first = [&](int bus) { int i = 0; while (i < 512 && std::abs(buses[static_cast<std::size_t>(bus)].getSample(0, i)) < 1e-7f) ++i; return i; };
    require(first(alien::StemCapture::busBase) == 6 && first(1) == 6 && first(0) == 6 && first(alien::StemCapture::returnBase) == 6,
            "bus, dry track, the track inside the bus and return stems all line up behind the bus and return latency");
    require(approx(buses[alien::StemCapture::busBase].getSample(0, 100), 0.2f) && approx(buses[0].getSample(0, 100), 0.2f), "the bus file holds its track");
}

// A one-bar song where tracks 0 and 1 play the built-in synth.
static std::unique_ptr<alien::ArrangementPlayback> songWithNotes(alien::SessionProjectData& project) {
    auto song = std::make_unique<alien::ArrangementPlayback>(); song->timeline.setLengthBars(1);
    alien::PianoRollPattern notes; notes.loopSteps = 16; notes.add(60, 0, 16, 1);
    for (int t = 0; t < 2; ++t) {
        alien::timeline::Region region; region.row = t; region.source = 0;
        require(song->timeline.place(region), "song region");
        song->clips[0][static_cast<std::size_t>(t)].pattern = notes;
    }
    project.timeline = song->timeline;
    return song;
}

static void stemExportFiles() {
    auto project = std::make_unique<alien::SessionProjectData>();
    project->buses[1] = {true, "Drums", {}};
    project->trackSettings[0].output = 1;
    project->trackNames[0] = "Kick"; project->trackNames[1] = "Bass";
    auto song = songWithNotes(*project);
    require(project->valid(), "stem fixture");
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienBusStems", "", false);
    alien::WavExportOptions options; options.stems = true;
    alien::DrumSamplePointers drums{}; std::atomic<bool> stop{false}; juce::String error;
    require(alien::exportArrangementWav(folder, *project, *song, drums, stop, error, nullptr, options), error.toRawUTF8());
    require(folder.getChildFile("01 - Kick (into Drums).wav").existsAsFile() && folder.getChildFile("02 - Bass.wav").existsAsFile()
            && folder.getChildFile("Bus 2 - Drums.wav").existsAsFile(), "stems include each bus, and name the tracks that go into one");
    require(folder.getChildFile("README.txt").loadFileAsString().contains("Group buses"), "the notes explain bus files");
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    auto peak = [&](const juce::String& name) {
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(folder.getChildFile(name)));
        require(reader != nullptr, "read a stem");
        juce::AudioBuffer<float> data(2, static_cast<int>(reader->lengthInSamples));
        reader->read(&data, 0, data.getNumSamples(), 0, true, true);
        return data.getMagnitude(0, data.getNumSamples());
    };
    const float busPeak = peak("Bus 2 - Drums.wav"), trackPeak = peak("01 - Kick (into Drums).wav");
    require(busPeak > 0.01f && std::abs(busPeak - trackPeak) < 1.0e-3f, "the bus file holds the track routed to it");
    folder.deleteRecursively();
}

static void freezeIgnoresBus() {
    auto project = std::make_unique<alien::SessionProjectData>();
    project->buses[0] = {true, "Glue", {0.25f, 0.0f, true, false}};
    project->trackSettings[0].output = 0;
    auto song = songWithNotes(*project);
    auto renderer = std::make_unique<ToneEngine>(); auto& rack = renderer->plugins->racks[0];
    rack.instrumentAssigned = true; rack.instrument.processor = std::make_unique<TestProcessor>(true);
    rack.effectCount = 1; rack.effects[0].processor = std::make_unique<TestProcessor>(false, 12.0f);
    auto& busRack = renderer->plugins->racks[static_cast<std::size_t>(alien::PluginRuntime::busIndex(0))];
    busRack.effectCount = 1; busRack.effects[0].processor = std::make_unique<TestProcessor>(false, 0.5f, 3);
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienBusFreeze", ".wav");
    alien::WavExportOptions options; options.freezeTrack = 0; options.toTick = alien::timeline::ticksPerBar;
    alien::DrumSamplePointers drums{}; std::atomic<bool> stop{false}; juce::String error;
    require(alien::exportArrangementWav(file, *project, *song, drums, stop, error, renderer.get(), options), error.toRawUTF8());
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    juce::AudioBuffer<float> probe(2, 512); require(reader && reader->read(&probe, 0, 512, 512, true, true), "read frozen audio");
    require(approx(probe.getSample(0, 200), 2.4f), "freezing a track on a bus renders the track alone: no bus fader, mute or FX");
    require(!busRack.frozen, "export restores the bus rack afterwards");
    reader.reset(); file.deleteFile();
}

static void outputRoutingViewChecks(const juce::File& preview) {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    c.pushDocumentToEngine();
    alien::TrackMixerPanel panel(c, engine->tracks, engine->returns, engine->masterControls, engine->buses);
    panel.setSize(960, 650);
    require(panel.addBus() == 0, "routing view bus fixture");
    int notified = 0;
    panel.onTrackOutputCommandExecuted = [&] { ++notified; };
    panel.routingControl().onClick();
    auto& graph = panel.outputRoutingView();
    require(graph.isVisible() && !panel.trackStrip(0)->isShowing() && panel.routingControl().getButtonText() == "Strips",
        "Mixer routing button opens the output graph instead of strips");
    require(graph.getWidth() >= 720 && graph.getHeight() >= graph.busBounds(alien::maxBuses - 1).getBottom(),
        "routing canvas fits all bus slots and scrolls within the small workspace");
    auto request = graph.requestFor(0);
    require(graph.choose(request, 0) && c.document().tracks[0].settings.output == 0 && engine->tracks[0].output.load() == 0
        && notified == 1 && c.undoLabel() == "Set track output", "node choice uses the existing output command and host notification");
    if (preview != juce::File{}) {
        juce::FileOutputStream stream(preview);
        require(stream.openedOk() && stream.setPosition(0) && stream.truncate().wasOk()
            && juce::PNGImageFormat().writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds()), stream),
            "render the routing view for visual inspection");
    }
    require(!graph.choose(request, 0) && notified == 1, "repeated route is a no-op");
    require(c.undo(), "Undo node routing"); panel.refreshSettings();
    require(graph.outputFor(0) == -1 && panel.trackStrip(0)->outputBox().getText() == "Master", "graph and strip both follow Undo");
    require(c.redo(), "Redo node routing"); panel.refreshSettings();
    require(graph.outputFor(0) == 0 && panel.trackStrip(0)->outputBox().getText() == "Bus 1", "graph and strip both follow Redo");
    c.setExternalBusy(true);
    require(!graph.choose(request, -1) && graph.outputFor(0) == 0 && notified == 1, "busy graph edit refuses without a host notification");
    c.setExternalBusy(false);
    require(!graph.choose(request, 7) && !graph.choose(request, 8), "missing and out-of-range destinations refuse");
    require(alien::command::CommandEngine(c).execute(alien::command::MoveTrack{0, 1}).changed, "reorder while a route menu is open");
    panel.rebuild();
    require(graph.choose(request, -1) && c.document().tracks[1].settings.output == -1 && notified == 2,
        "a deferred route follows its track identity across a reorder");
    request = graph.requestFor(1);
    require(panel.deleteBus(0) && panel.addBus() == 0, "replace the bus in the same slot");
    require(!graph.choose(request, 0) && graph.outputFor(1) == -1 && notified == 2, "a menu cannot route to a replacement bus");
    const auto fresh = graph.requestFor(1);
    panel.setEnabled(false);
    require(!graph.choose(fresh, 0), "a disabled routing view refuses stale menu results");
    panel.setEnabled(true);
    c.newProject(); panel.rebuild();
    require(!graph.choose(fresh, -1), "a menu cannot edit a replacement project");
    panel.showRouting(false);
    require(!graph.isVisible() && panel.trackStrip(0)->isVisible(), "returning to strips restores the existing mixer controls");
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI juce;
    busLevels();
    silentBusSkip();
    silentTrackSkip();
    soloAcrossBuses();
    dimSolo();
    postFaderInserts();
    monitorControls();
    speakerSets();
    busDelayCompensation();
    busRoutingLogic();
    busToBusAudio();
    busToBusDelayCompensation();
    busToBusRealTimeSafety();
    busToBusProject();
    busToBusController();
    busToBusPanel();
    vcaAudio();
    vcaProject();
    vcaController();
    vcaPanel();
    realTimeSafety();
    projectFormat();
    controllerAndUndo();
    panels();
    outputRoutingViewChecks(argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File{});
    stemCaptureWithBuses();
    stemExportFiles();
    freezeIgnoresBus();
    std::cout << "PASS: group buses (levels, solo, delay compensation, no allocation, format, undo, panels, stems, freeze)\n";
    return 0;
}
