#include "SpeakerSets.h"
#include "PlaceSongClipFixture.h"
// Return tracks and sends: pre/post-fader sends, mute and solo, return level/pan/mute and FX,
// delay compensation through the returns, no allocation while mixing, the project format,
// undo, and the mixer and plugin panels.
#include "ToneEngine.h"
#include "WavExport.h"
#include <limits>
#include "PluginHost.h"
#include "PluginPanel.h"
#include "CommandEngine.h"
#include "ProjectController.h"
#include "TrackMixerPanel.h"
#include "SessionTrackStrip.h"
#include <cstdlib>
#include <iostream>
#include <memory>

static thread_local std::size_t allocations{};
void* operator new(std::size_t n){++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);} void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}void operator delete[](void* p,std::size_t) noexcept{std::free(p);}

static void require(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); } }
static bool approx(float a, float b) { return std::abs(a - b) < 1.0e-4f; }

// Plays a steady 0.2 while a note is held (an instrument), or scales and optionally delays what it is given (an effect).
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
            for (int c = 0; c < b.getNumChannels(); ++c) b.setSample(c, i, (synth ? (active ? 0.2f : 0.0f) : b.getSample(c, i)) * factor);
            if (delay) { for (int c = 0; c < 2; ++c) { const auto value = b.getSample(c, i); b.setSample(c, i, ring[static_cast<std::size_t>(c * 16 + position)]); ring[static_cast<std::size_t>(c * 16 + position)] = value; } position = (position + 1) % delay; }
        }
    }
    const juce::String getName() const override { return "Original routing test processor"; }
    bool acceptsMidi() const override { return synth; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; } void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    void getStateInformation(juce::MemoryBlock&) override {} void setStateInformation(const void*, int) override {}
    int processCalls{};
    bool synth{}, active{}; float factor; int delay{}, position{}; std::array<float, 32> ring{};
};

// An engine whose track 0 holds a note on a test instrument for the whole run.
struct Rig {
    std::unique_ptr<ToneEngine> engine = std::make_unique<ToneEngine>();
    std::array<float, 1024> left{}, right{};
    Rig() {
        engine->prepare(48000); engine->patternMode.store(1); engine->launchQuantizationSteps.store(4);
        auto& rack = engine->plugins->racks[0]; rack.instrumentAssigned = true;
        rack.instrument.processor = std::make_unique<TestProcessor>(true); engine->plugins->prepareSlot(rack.instrument);
        alien::SessionClipLaunch clip; clip.pattern.clear(); clip.pattern.add(60, 0.0, 64.0); clip.clipIndex = 0;
        engine->pianoRollLaunches[0].publish(clip); engine->playing.store(true);
    }
    void returnEffect(int r, float gain, int latency = 0) {
        auto& rack = engine->plugins->racks[static_cast<std::size_t>(alien::PluginRuntime::returnIndex(r))];
        rack.effects[static_cast<std::size_t>(rack.effectCount)].processor = std::make_unique<TestProcessor>(false, gain, latency);
        engine->plugins->prepareSlot(rack.effects[static_cast<std::size_t>(rack.effectCount++)]);
    }
    void render(int blocks = 1) {
        float* outputs[]{left.data(), right.data()};
        for (int b = 0; b < blocks; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 1024, {});
    }
    // Lets every 5 ms glide settle and returns the last sample.
    std::pair<float, float> settled() { render(12); return {left[1023], right[1023]}; }
    alien::TrackControls& track(int t = 0) { return engine->tracks[static_cast<std::size_t>(t)]; }
    alien::ReturnControls& ret(int r = 0) { return engine->returns[static_cast<std::size_t>(r)]; }
};

static void sessionCrossfade() {
    Rig rig;
    const auto heard = [&] { return rig.settled().first; };
    const auto position = [&](float x) { rig.engine->crossfadePosition.store(x); };
    const float unity = heard();
    require(unity > 0.1f, "crossfader fixture plays a steady Session note");
    position(1);
    require(approx(heard(), unity), "unassigned track ignores the crossfader");
    rig.track().crossfadeSide.store(alien::CrossfadeSide::a);
    require(approx(heard(), 0), "side A goes silent at the B end");
    position(.5f);
    require(approx(heard(), unity * .5f), "side A attenuates halfway to B");
    position(0);
    require(approx(heard(), unity), "centre restores unity");
    rig.track().crossfadeSide.store(alien::CrossfadeSide::b);
    position(-1);
    require(approx(heard(), 0), "side B goes silent at the A end");
    position(1);
    require(approx(heard(), unity), "side B goes to unity at its end");
}

static void sendLevels() {
    {
        Rig rig;
        require(approx(rig.settled().first, 0.2f), "with every send off the track plays alone");
        rig.track().send[0].store(1.0f);
        auto [l, r] = rig.settled();
        require(approx(l, 0.4f) && approx(r, 0.4f), "a post-fader send at 0 dB doubles the track through return A");
        require(rig.ret(0).peak.load() > 0.19f && rig.ret(1).peak.load() == 0.0f, "return A's meter shows the send; return B's stays dark");
        rig.track().send[0].store(0.5f);
        require(approx(rig.settled().first, 0.3f), "a send's level scales what reaches the return");
        rig.track().send[2].store(0.5f);
        require(approx(rig.settled().first, 0.4f), "two sends feed two returns");
    }
    {   // Pre- and post-fader.
        Rig rig;
        rig.track().send[0].store(1.0f); rig.track().gain.store(0.0f);
        require(approx(rig.settled().first, 0.0f), "a post-fader send follows the fader down to silence");
        rig.track().sendPre[0].store(true);
        require(approx(rig.settled().first, 0.2f), "a pre-fader send ignores the fader");
        rig.track().pan.store(-1.0f);
        auto [l, r] = rig.settled();
        require(approx(l, 0.2f) && approx(r, 0.2f), "and ignores the track's pan");
        rig.track().mute.store(true);
        require(approx(rig.settled().first, 0.0f), "but a muted track sends nothing, even pre-fader");
    }
    {   // Solo: another track's solo silences this one and its sends; a return is never soloed away.
        Rig rig;
        rig.track().send[0].store(1.0f); rig.track().sendPre[1].store(true); rig.track().send[1].store(1.0f);
        rig.track(1).solo.store(true);
        require(approx(rig.settled().first, 0.0f), "soloing another track silences this track and both its sends");
        rig.track(1).solo.store(false); rig.track().solo.store(true);
        require(approx(rig.settled().first, 0.6f), "a soloed track is still heard through its returns");
    }
}

static void returnStrips() {
    Rig rig;
    rig.track().send[0].store(1.0f);
    rig.ret(0).gain.store(0.5f);
    require(approx(rig.settled().first, 0.3f), "the return's fader sets its level");
    rig.ret(0).gain.store(1.0f); rig.ret(0).pan.store(-1.0f);
    auto [l, r] = rig.settled();
    require(approx(l, 0.4f) && approx(r, 0.2f), "the return's pan uses the track balance law");
    rig.ret(0).mute.store(true);
    require(approx(rig.settled().first, 0.2f), "a muted return passes nothing on");
    rig.ret(0).mute.store(false); rig.ret(0).pan.store(0.0f);
    rig.returnEffect(0, 2.0f);
    require(approx(rig.settled().first, 0.6f), "the return's FX process what is sent to it");
    // Glide: a send that jumps up lands over a few milliseconds, not in one sample.
    rig.track().send[1].store(0.0f); rig.settled();
    rig.track().send[1].store(1.0f);
    rig.render();
    require(rig.left[0] > 0.6f && rig.left[0] < 0.61f && rig.left[100] < rig.left[1023] && rig.left[1023] > 0.79f,
            "turning a send up glides instead of clicking");
    require(approx(rig.settled().first, 0.8f), "and then settles at the new level");
}

static void delayCompensation() {
    Rig rig;
    rig.returnEffect(0, 1.0f, 4);   // return A's FX delay everything by 4 samples
    require(rig.engine->plugins->returnLatency() == 4 && rig.engine->plugins->latencySamples() == 4, "the slowest return chain adds to the reported latency");
    rig.track().send[0].store(1.0f); rig.track().send[1].store(1.0f);
    rig.settled();   // let the sends glide up to their level
    // Restart so the first hit can be found: dry, return A (4 samples late) and return B must all arrive together.
    rig.engine->playing.store(false); rig.render(); rig.engine->playing.store(true);
    std::vector<float> out;
    for (int b = 0; b < 4; ++b) { rig.render(); out.insert(out.end(), rig.left.begin(), rig.left.end()); }
    std::size_t first = 0; while (first < out.size() && std::abs(out[first]) < 1.0e-6f) ++first;
    require(first < out.size() && approx(out[first], 0.6f), "dry, delayed return A and undelayed return B arrive on the same sample");
    require(first == 4, "the first hit is late by exactly the reported latency");
    require(approx(out[first + 100], 0.6f), "and stay together");
}

static void realTimeSafety() {
    Rig rig;
    rig.returnEffect(0, 1.0f, 2);
    for (int r = 0; r < alien::maxReturns; ++r) { rig.track().send[static_cast<std::size_t>(r)].store(0.3f); rig.track().sendPre[static_cast<std::size_t>(r)].store(r % 2 == 0); }
    rig.render(4);
    const auto before = allocations;
    rig.render(8);
    rig.track().send[0].store(0.9f); rig.ret(1).pan.store(0.5f); rig.ret(2).mute.store(true);
    rig.render(8);
    require(allocations == before, "mixing sends and returns allocates nothing");
}

static void projectFormat() {
    alien::SessionProjectData project;
    project.trackSettings[1].send = {0.25f, 0.0f, 1.0f, 0.5f};
    project.trackSettings[1].sendPre = {true, false, false, true};
    project.returns[2].settings = {0.5f, -0.25f, true};
    juce::PluginDescription desc; desc.name = "Missing reverb"; desc.pluginFormatName = "VST3"; desc.fileOrIdentifier = "/missing/reverb.vst3";
    project.returnPlugins[2].effects.push_back({desc.createXml()->toString(), "YWJj", false});
    require(project.valid(), "a project with sends and returns is valid");
    const auto json = alien::serializeSessionProject(project);
    alien::SessionProjectData back; juce::String error;
    require(alien::parseSessionProject(json, back, error), "and parses");
    require(back.trackSettings[1].send == project.trackSettings[1].send && back.trackSettings[1].sendPre == project.trackSettings[1].sendPre
            && back.returns == project.returns && back.returnPlugins == project.returnPlugins, "sends, return strips and return FX round-trip");
    require(juce::JSON::parse(json).getProperty("version", 0) == juce::var(alien::sessionProjectFormatVersion), "projects are written using the current format version");
    {   // Version 12 and older: no returns and no sends.
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 12);
        old.getDynamicObject()->removeProperty("returns");
        for (auto& t : *old.getDynamicObject()->getProperty("trackSettings").getArray()) t.getDynamicObject()->removeProperty("sends");
        alien::SessionProjectData older;
        require(alien::parseSessionProject(juce::JSON::toString(old), older, error), "a version 12 project opens");
        bool off = true;
        for (const auto& t : older.trackSettings) for (std::size_t r = 0; r < t.send.size(); ++r) off = off && t.send[r] == 0.0f && !t.sendPre[r];
        require(off && older.returns == alien::defaultSessionReturns() && older.returnPlugins == alien::ReturnRacks{},
                "with every send off and the returns at unity with no FX");
    }
    auto damage = [&](const char* what, auto&& mutate) {
        auto copy = juce::JSON::parse(json);
        mutate(copy.getDynamicObject());
        alien::SessionProjectData out; juce::String why;
        if (alien::parseSessionProject(juce::JSON::toString(copy), out, why)) { std::cerr << "accepted: " << what << '\n'; require(false, "damaged routing must be refused"); }
        require(why.isNotEmpty(), "and a reason is given");
    };
    auto sendsOf = [](juce::DynamicObject* root) { return root->getProperty("trackSettings").getArray()->getReference(1).getDynamicObject()->getProperty("sends").getArray(); };
    auto returnOf = [](juce::DynamicObject* root, int r) { return root->getProperty("returns").getArray()->getReference(r).getDynamicObject(); };
    damage("send above 0 dB", [&](auto* root) { sendsOf(root)->getReference(0).getArray()->set(0, 1.5); });
    damage("negative send", [&](auto* root) { sendsOf(root)->getReference(0).getArray()->set(0, -0.1); });
    damage("text pre flag", [&](auto* root) { sendsOf(root)->getReference(0).getArray()->set(1, "pre"); });
    damage("three sends", [&](auto* root) { sendsOf(root)->remove(3); });
    damage("three returns", [&](auto* root) { root->getProperty("returns").getArray()->remove(3); });
    damage("return gain 3", [&](auto* root) { returnOf(root, 0)->setProperty("gain", 3.0); });
    damage("return pan 2", [&](auto* root) { returnOf(root, 0)->setProperty("pan", 2.0); });
    damage("numeric return mute", [&](auto* root) { returnOf(root, 0)->setProperty("mute", 1); });
    damage("an instrument on a return", [&](auto* root) {
        returnOf(root, 1)->setProperty("plugins", alien::rackToVar(alien::PluginRackState{{desc.createXml()->toString(), {}, false}, {}})); });
}

static void undoAndPanels() {
    ToneEngine engine;
    alien::ProjectController c(engine);
    // Sends and return strips are part of the document, of undo and of the engine.
    engine.tracks[0].send[1].store(0.7f); engine.tracks[0].sendPre[1].store(true);
    c.trackSettingsEdited(0); c.commit("Send");
    engine.returns[3].gain.store(0.25f); engine.returns[3].mute.store(true);
    c.returnSettingsEdited(3); c.commit("Return");
    require(c.document().tracks[0].settings.send[1] == 0.7f && c.document().tracks[0].settings.sendPre[1]
            && c.document().returns[3].settings == (alien::ReturnSettings{0.25f, 0.0f, true}), "mixer edits reach the document");
    require(c.undo() && c.document().returns[3].settings == alien::ReturnSettings{} && engine.returns[3].gain.load() == 1.0f && !engine.returns[3].mute.load(),
            "undo restores the return strip, in the document and the engine");
    require(c.undo() && c.document().tracks[0].settings.send[1] == 0.0f && engine.tracks[0].send[1].load() == 0.0f, "and then the send");
    require(c.redo() && c.redo() && engine.returns[3].gain.load() == 0.25f && engine.tracks[0].sendPre[1].load(), "redo brings both back");
    engine.returns[3].gain.store(3.0f); c.returnSettingsEdited(3);
    require(c.document().returns[3].settings.gain == 0.25f, "an out-of-range return level never reaches the document");
    engine.returns[3].gain.store(0.25f);

    // The mixer: send knobs and pre switches on each track strip, and four return strips.
    alien::TrackMixerPanel panel(c, engine.tracks, engine.returns, engine.masterControls, engine.buses);
    panel.setSize(1400, 640);
    int sendCommands = 0, returnEdits = 0;
    // triggerClick() delivers the click through the message queue, so keep dispatching until it has landed
    // (up to 2 s) rather than for a fixed 20 ms, which a loaded CI runner can miss.
    const auto dispatchUntil = [](auto&& landed) {
        for (int waited = 0; !landed() && waited < 2000; waited += 10)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        return landed();
    };
    panel.onTrackMixCommandExecuted = [&](int) { ++sendCommands; };
    panel.onStripCommandExecuted = [&] { ++returnEdits; };
    auto* strip = panel.trackStrip(0);
    require(strip != nullptr && strip->sendKnob(1).getValue() == 70.0 && strip->sendMode(1).getToggleState(), "a strip shows its sends and pre switches");
    strip->sendKnob(2).setValue(50.0, juce::sendNotificationSync);
    require(approx(engine.tracks[0].send[2].load(), 0.5f) && approx(c.document().tracks[0].settings.send[2], 0.5f) && sendCommands == 1 && c.undoLabel() == "Set send level",
            "turning a send knob runs the named command, not the legacy edit");
    strip->sendMode(2).triggerClick();
    require(dispatchUntil([&] { return engine.tracks[0].sendPre[2].load() && c.document().tracks[0].settings.sendPre[2] && c.undoLabel() == "Set send mode"; }),
            "its switch makes it pre-fader");
    {   // One drag of a send knob is one undo step, and Undo reaches the knob.
        const auto label = c.undoLabel();
        strip->sendKnob(3).onDragStart();
        strip->sendKnob(3).setValue(20.0, juce::sendNotificationSync);
        juce::Thread::sleep(alien::DocumentHistory::coalesceMilliseconds + 20);
        strip->sendKnob(3).setValue(40.0, juce::sendNotificationSync);
        strip->sendKnob(3).onDragEnd();
        require(c.undoLabel() == "Set send level" && c.undo() && c.undoLabel() == label && engine.tracks[0].send[3].load() == 0.0f, "one send drag is one undo step");
        panel.refreshSettings();
        require(strip->sendKnob(3).getValue() == 0.0, "and the knob follows Undo");
    }
    require(strip->sendKnob(0).getTooltip().contains("off") && strip->sendKnob(2).getTooltip().contains("pre-fader"), "the knob's tooltip says its level and mode");
    auto& returnB = *panel.returnStrip(1);
    require(returnB.volume().getName() == "Return B volume", "a return strip has a volume fader");
    returnB.volume().setValue(50.0, juce::sendNotificationSync);
    require(approx(engine.returns[1].gain.load(), 0.5f) && approx(c.document().returns[1].settings.gain, 0.5f) && returnEdits == 1 && c.undoLabel() == "Set return volume", "moving it runs the named command for that return");
    returnB.balance().setValue(-50.0, juce::sendNotificationSync);
    require(approx(engine.returns[1].pan.load(), -0.5f) && c.undoLabel() == "Set return pan", "its knob sets that return's balance");
    returnB.muteButton().triggerClick();
    require(dispatchUntil([&] { return engine.returns[1].mute.load() && c.undoLabel() == "Set return mute"; }), "its button mutes that return");
    {   // A refused edit leaves the document alone and puts the control back.
        const auto steady = c.document();
        c.setExternalBusy(true);
        returnB.volume().setValue(10.0, juce::sendNotificationSync);
        c.setExternalBusy(false);
        require(alien::sameContent(steady, c.document()) && returnB.volume().getValue() == 50.0, "busy work refuses the fader, which shows the kept value");
    }
    engine.returns[1].mute.store(false); c.returnSettingsEdited(1);
    returnB.refreshSettings();
    for (int r = 0; r < alien::defaultReturns; ++r) {
        const auto b = panel.returnStrip(r)->getBounds();
        require(panel.returnStrip(r)->isVisible() && b.getWidth() > 60 && b.getRight() <= panel.getWidth(), "every return strip is laid out");
        if (r > 0) require(panel.returnStrip(r - 1)->getRight() < b.getX(), "side by side, in order");
    }
    panel.refreshSettings();
    require(strip->sendKnob(1).getValue() == 70.0, "refreshing keeps what the engine holds");

    // The plugin panel offers each return's FX rack, without an instrument slot.
    alien::PluginPanel plugins;
    juce::KnownPluginList none;
    plugins.refresh({"Track 1"}, {}, none);
    juce::ComboBox* target = nullptr;
    for (auto* child : plugins.getChildren()) if (child->getName().startsWith("Plugin destination")) target = dynamic_cast<juce::ComboBox*>(child);
    require(target != nullptr, "the plugin panel has a destination chooser");
    juce::StringArray items; for (int i = 0; i < target->getNumItems(); ++i) items.add(target->getItemText(i));
    require(items.contains("Return A FX") && items.contains("Return D FX") && items.contains("Master FX"), "it lists the returns' FX racks");
    target->setSelectedId(alien::PluginRuntime::returnIndex(1) + 1, juce::sendNotificationSync);
    plugins.refresh({"Track 1"}, {}, none);
    require(plugins.destination() == alien::PluginRuntime::returnIndex(1), "choosing Return B FX targets return B's rack");

    // The plugin host keeps a return's saved FX even when the plugin is missing.
    auto runtime = std::make_unique<alien::PluginRuntime>();
    alien::PluginHost host(*runtime);
    juce::PluginDescription desc; desc.name = "Missing delay"; desc.pluginFormatName = "VST3"; desc.fileOrIdentifier = "/missing/delay.vst3";
    std::vector<alien::PluginRackState> tracks(4); alien::PluginRackState master; alien::ReturnRacks returns;
    returns[2].effects.push_back({desc.createXml()->toString(), "YWJj", true});
    const auto saved = returns;
    const auto errors = host.restore(tracks, master, returns, 48000);
    require(errors.isNotEmpty() && runtime->racks[static_cast<std::size_t>(alien::PluginRuntime::returnIndex(2))].effectCount == 1, "a missing return FX is reported and its slot kept");
    host.snapshot(tracks, master, returns);
    require(returns == saved, "and its saved state survives a snapshot");
}

static void stemCaptureTiming() {
    Rig rig; rig.returnEffect(0,1.0f,4);
    rig.track().send[0].store(0.5f); rig.track().send[1].store(0.5f);
    rig.engine->stemCapture=std::make_unique<alien::StemCapture>();
    rig.engine->stemCapture->prepare(*rig.engine->plugins);
    float* outputs[]{rig.left.data(),rig.right.data()};
    const auto before=allocations;
    rig.engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,512,{});
    require(allocations == before, "capturing stems allocates nothing on audio callback");
    const auto& buses=rig.engine->stemCapture->buses;
    for (int i=0;i<512;++i) {
        float sum=0; for (const auto& bus : buses) sum+=bus.getSample(0,i);
        require(approx(sum,rig.left[static_cast<std::size_t>(i)]), "captured buses reconstruct the pre-master mix");
    }
    const auto first=[&](int bus) { int i=0; while(i<512 && std::abs(buses[static_cast<std::size_t>(bus)].getSample(0,i))<1e-7f) ++i; return i; };
    require(first(0)==4 && first(alien::StemCapture::returnBase)==4 && first(alien::StemCapture::returnBase+1)==4,
        "dry track, delayed return and immediate return stems align");
}

static void stemPluginFailure() {
    auto project=std::make_unique<alien::SessionProjectData>();
    auto song=std::make_unique<alien::ArrangementPlayback>(); song->timeline.setLengthBars(1);
    alien::timeline::Region region; region.row=0; region.source=0;
    require(song->timeline.place(region), "failure fixture region"); project->timeline=song->timeline;
    auto engine=std::make_unique<ToneEngine>();
    auto& master=engine->plugins->racks[alien::PluginRuntime::masterIndex];
    master.effectCount=1; master.effects[0].processor=std::make_unique<TestProcessor>(false,0.5f);
    auto& bad=engine->plugins->racks[alien::PluginRuntime::returnIndex(0)];
    bad.effectCount=1; bad.effects[0].processor=std::make_unique<TestProcessor>(false,std::numeric_limits<float>::quiet_NaN());
    const auto folder=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienFaultStems","",false);
    alien::WavExportOptions options; options.stems=true;
    alien::DrumSamplePointers drums{}; std::atomic<bool> stop{false}; juce::String error;
    require(!alien::exportArrangementWav(folder,*project,*song,drums,stop,error,engine.get(),options)
        && error.containsIgnoreCase("plugin failed") && !folder.exists(), "plugin failure never publishes partial stems");
    require(!master.effects[0].bypass, "export restores the supplied engine's master bypass state");
}

static void freezeWorkflow() {
    auto engine=std::make_unique<ToneEngine>();engine->prepare(48000);
    alien::ProjectController c(*engine);c.pushDocumentToEngine();
    alien::PianoRollPattern notes;notes.loopSteps=16;notes.add(60,0,16,1);
    alien::test::setNotes(c, 0,0,notes, "Notes");
    require(alien::command::CommandEngine(c).batch({alien::command::SetSongLength{1}}, "Length").changed,"short freeze song");
    require(alien::test::placeSongClip(c,0,0,0),"freeze source region");
    auto project = alien::toProjectData(c.document());
    project.plugins[0].effects.push_back({"<PLUGIN name=\"Original FX\"/>", {}, false});
    const auto instance = project.plugins[0].effects[0].instanceId;
    c.setPluginRacks(project.plugins, project.masterPlugins);
    {
        alien::automation_edit::LaneRef lane; lane.plugin = {instance, "cutoff"};
        require(alien::test::run(c, {alien::command::AddAutomationPoint{lane, 0, 0.25f}, alien::command::AddAutomationPoint{lane, 960, 0.75f}}, "Parameter automation"),
                "parameter lane added before freeze");
    }
    require(alien::command::CommandEngine(c).batch({alien::command::SetTrackVolume{0, 0.65},
        alien::command::SetTrackPan{0, -0.25}, alien::command::SetTrackSend{0, 0, 0.4}}, "Freeze mixer settings").changed,
        "freeze fixture has non-default mixer settings");
    const auto original=c.timeline();
    auto cached=std::make_shared<alien::SessionAudioClip>();cached->sampleRate=48000;cached->channels=1;cached->frames=144000;
    cached->left.assign(cached->frames,0.4f);cached->buildWaveform();
    const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienFreezeWorkflow",".wav");
    {auto writer=alien::openExportWriter(file,true);juce::AudioBuffer<float> data(2,144000);data.clear();
     require(writer && writer->writeFromAudioSampleBuffer(data,0,144000) && writer->flush(),"freeze fixture WAV");}
    require(alien::command::CommandEngine(c).execute(alien::command::FreezeTrack{alien::freeze_edit::capture(c.document(), 0), file, cached}).changed && c.isTrackFrozen(0),"install freezes one track");
    require(c.undoLabel()=="Freeze track" && c.timeline().frozenOriginals.size()==1 && c.timeline().lengthBars==2,"freeze archives source and extends for tail");
    const auto frozen=c.timeline();
    require(frozen.parameterLanes == original.parameterLanes
        && c.document().tracks[0].plugins.effects[0].instanceId == instance,
        "freezing retains saved parameter target and original plugin identity");
    {
        alien::timeline::Ids all; for (const auto& r : c.timeline().regions) all.push_back(r.id);
        require(!all.empty() && !alien::command::CommandEngine(c).execute(alien::command::DeleteSongClips{all}).ok && c.timeline()==frozen,"frozen cache is read-only");
    }
    require(!alien::command::CommandEngine(c).execute(alien::command::RemoveClipAudio{0,c.document().tracks[0].settings.freezeScene}).ok && !c.deleteScene(0),"original and cache source cells protected");
    alien::PianoRollPattern changed;changed.add(80,0,1);alien::test::setNotes(c, 0,0,changed);
    require(c.document().clip(0,0).notes().notes[0].pitch==60,"original MIDI is read-only while frozen");
    require(c.undo() && !c.isTrackFrozen(0) && c.timeline()==original && file.existsAsFile(),"undo freeze restores original without deleting file");
    require(c.redo() && c.isTrackFrozen(0) && c.timeline()==frozen,"redo freeze restores cache");
    require(c.moveScene(0,1),"reorder scenes with frozen cache");c.commit("Move scene");
    require(c.document().tracks[0].settings.freezeScene==0 && engine->tracks[0].freezeScene.load()==0
        && alien::toProjectData(c.document()).valid(),"frozen cache references follow reordered scenes");
    require(c.undo() && c.timeline()==frozen,"scene reorder undo restores frozen references");

    {
        namespace commands = alien::command;
        commands::CommandEngine flatten(c);
        const int freezeScene = c.document().tracks[0].settings.freezeScene;
        const auto cacheId = frozen.regions.front().id;
        const auto settings = c.document().tracks[0].settings;
        const auto preview = flatten.preview(commands::FlattenTrack{0});
        require(preview.ok && preview.changed && !preview.after.tracks[0].settings.frozen() && c.isTrackFrozen(0),
            "preview shows a flattened track without changing the project");
        engine->recording.phase.store(alien::RecordControls::countIn);
        require(!flatten.execute(commands::FlattenTrack{0}).ok && c.timeline() == frozen,
            "flatten is blocked during count-in");
        engine->recording.phase.store(alien::RecordControls::idle);
        require(flatten.execute(commands::FlattenTrack{0}).changed && c.undoLabel() == "Flatten frozen track",
            "flatten is one named edit");
        const auto& mixed = c.document().tracks[0].settings;
        require(!c.isTrackFrozen(0) && engine->tracks[0].freezeScene.load() == -1
            && mixed.gain == settings.gain && mixed.pan == settings.pan && mixed.send == settings.send
            && c.timeline().find(cacheId) != nullptr && c.timeline().regions == frozen.regions
            && c.timeline().lengthBars == frozen.lengthBars && c.timeline().freezeBaseLengthBars == 0,
            "flatten keeps the rendered placement, mixer controls and tail");
        require(c.document().clip(0, freezeScene).audio == cached && file.existsAsFile()
            && c.timeline().frozenOriginals.empty() && c.document().tracks[0].plugins.effects.empty()
            && c.timeline().parameterLanes.empty() && alien::toProjectData(c.document()).valid(),
            "flatten reuses the same WAV and removes the baked effects and their automation");
        require(flatten.execute(commands::SetSongClipGain{{cacheId}, 1.0}).changed && c.undo(),
            "the flattened placement can be edited");
        require(c.undo() && c.isTrackFrozen(0) && c.timeline() == frozen
            && c.document().tracks[0].plugins.effects[0].instanceId == instance && file.existsAsFile(),
            "one Undo restores the freeze, original clips, rack and automation");
        require(c.redo() && !c.isTrackFrozen(0) && c.undo() && c.isTrackFrozen(0),
            "redo reapplies flatten and leaves the original fixture available");
    }

    require(alien::command::CommandEngine(c).execute(alien::command::UnfreezeTrack{0}).changed && !c.isTrackFrozen(0) && c.timeline().lengthBars==1
        && c.timeline().find(original.regions.front().id)!=nullptr && c.timeline().frozenOriginals.empty(),"unfreeze restores originals and song length");
    require(c.timeline().parameterLanes == original.parameterLanes
        && c.document().tracks[0].plugins.effects[0].instanceId == instance,
        "unfreeze restores the same plugin automation target");
    require(c.undo() && c.isTrackFrozen(0),"unfreeze is undoable");
    alien::command::CommandEngine(c).execute(alien::command::SetTempo{130});
    require(!c.anyFrozenTrack() && c.document().bpm==130 && c.timeline().frozenOriginals.empty(),"tempo change safely unfreezes");
    require(c.undo() && c.isTrackFrozen(0) && c.document().bpm==120,"tempo undo restores freeze state");
    require(alien::command::CommandEngine(c).execute(alien::command::SetTempoChange{alien::timeline::ticksPerBar,90.0}).changed && !c.anyFrozenTrack() && c.timeline().tempoChanges.size()==1
        && c.undoLabel()=="Tempo change","a tempo change on the song unfreezes too, in one undo step");
    require(c.undo() && c.isTrackFrozen(0) && c.timeline().tempoChanges.empty(),"undoing it restores the freeze");
    // The commands: Preview predicts the unfreeze, execute does it in one Undo step, and nothing else thaws.
    {
        alien::command::CommandEngine commands(c);
        const auto frozenDoc=c.document();
        const auto predicted=commands.preview(alien::command::SetTempo{130});
        require(predicted.ok && predicted.changed && c.isTrackFrozen(0) && predicted.after.timeline.frozenOriginals.empty() && predicted.after.tracks[0].settings.freezeScene==-1
            && predicted.changes[0].contains("unfrozen"),"SetTempo Preview predicts the unfreeze and leaves the track frozen");
        require(commands.execute(alien::command::SetTempo{130}).changed && !c.anyFrozenTrack() && alien::sameContent(predicted.after,c.document()) && c.undoLabel()=="Change tempo",
            "SetTempo does what Preview said");
        require(c.undo() && c.isTrackFrozen(0) && c.document().bpm==120 && c.timeline()==frozen,"one Undo restores the tempo and the freeze");
        const auto history=c.undoLabel();
        require(commands.execute(alien::command::SetTempo{120}).ok && c.isTrackFrozen(0) && c.undoLabel()==history,"an unchanged tempo does not unfreeze");
        require(commands.execute(alien::command::RemoveTempoChange{alien::timeline::ticksPerBar}).ok && c.isTrackFrozen(0),"removing an absent tempo change does not unfreeze");
        require(commands.execute(alien::command::ClearTempoChanges{}).ok && c.isTrackFrozen(0),"clearing no tempo changes does not unfreeze");
        const auto mapped=commands.preview(alien::command::SetTempoChange{alien::timeline::ticksPerBar/2,90.0});
        require(mapped.ok && mapped.changed && mapped.after.timeline.tempoChanges.size()==1 && mapped.after.timeline.frozenOriginals.empty() && c.isTrackFrozen(0),"SetTempoChange Preview predicts the unfreeze");
        require(commands.execute(alien::command::SetTempoChange{alien::timeline::ticksPerBar/2,90.0}).changed && !c.anyFrozenTrack() && alien::sameContent(mapped.after,c.document()),"SetTempoChange does what Preview said");
        require(c.undo() && c.isTrackFrozen(0) && c.timeline()==frozen,"one Undo restores the map and the freeze");
        // UnfreezeTrack (the Song track menu's Unfreeze): Preview predicts it without thawing anything, and it is one Undo step.
        const auto thawed=commands.preview(alien::command::UnfreezeTrack{0});
        require(thawed.ok && thawed.changed && c.isTrackFrozen(0) && c.timeline()==frozen && thawed.after.tracks[0].settings.freezeScene==-1
            && thawed.after.timeline.frozenOriginals.empty() && thawed.after.timeline.lengthBars==1 && thawed.changes[0].contains("Unfreeze"),
            "UnfreezeTrack Preview predicts the original clips and song length and leaves the track frozen");
        require(commands.execute(alien::command::UnfreezeTrack{0}).changed && !c.isTrackFrozen(0) && alien::sameContent(thawed.after,c.document())
            && c.undoLabel()=="Unfreeze track" && engine->tracks[0].freezeScene.load()==-1,"UnfreezeTrack does what Preview said and tells the engine");
        require(!commands.execute(alien::command::UnfreezeTrack{0}).ok && commands.preview(alien::command::UnfreezeTrack{0}).error.contains("not frozen")
            && !commands.preview(alien::command::UnfreezeTrack{9}).ok,"a track that is not frozen, or missing, is refused");
        require(c.undo() && c.isTrackFrozen(0) && c.timeline()==frozen && engine->tracks[0].freezeScene.load()==c.document().tracks[0].settings.freezeScene,
            "one Undo freezes the track again");
        engine->recording.phase.store(alien::RecordControls::countIn);
        require(!commands.execute(alien::command::UnfreezeTrack{0}).ok && c.isTrackFrozen(0),"unfreezing is refused while recording counts in");
        engine->recording.phase.store(alien::RecordControls::idle);
        {
            juce::String error;
            const auto parsed=alien::command::parse("UnfreezeTrack",alien::command::arguments(alien::command::UnfreezeTrack{0}),error);
            require(parsed && std::holds_alternative<alien::command::UnfreezeTrack>(*parsed) && std::get<alien::command::UnfreezeTrack>(*parsed).track==0,
                "UnfreezeTrack round-trips through its written arguments");
        }
        // A rack channel may not be routed into a frozen track, and a channel in one holds the rack's channels still.
        require(commands.execute(alien::command::AddRackChannel{"kick"}).changed,"rack channel fixture");
        const int channel=c.document().channelRack.channelCount-1;
        require(!commands.execute(alien::command::SetRackChannelOutput{channel,0}).ok && c.document().channelRack.channels[static_cast<std::size_t>(channel)].output==alien::rack::masterOutput,"routing a rack channel into a frozen track is refused");
        require(commands.preview(alien::command::SetRackChannelOutput{channel,0}).error.contains("Unfreeze"),"and says why");
        require(c.undo() && c.timeline()==frozen,"rack channel fixture undoes");
        // A channel feeding a frozen track holds the rack's patterns still, though an edit that changes nothing is accepted.
        {
            auto held=c.document();
            held.channelRack.channels[0].output=0;
            const int shown=held.channelRack.selectedPattern;
            using PatternKind=alien::rack_pattern::Kind;
            alien::rack_pattern::Edit step; step.kind=PatternKind::setStep; step.pattern=shown; step.channel=0; step.step=0; step.on=!held.channelRack.pattern(shown).steps[0][0].on;
            alien::rack_pattern::Edit swing; swing.kind=PatternKind::swing; swing.amount=held.channelRack.swing<.5f?.75:.25;
            alien::rack_pattern::Edit same; same.kind=PatternKind::swing; same.amount=held.channelRack.swing;
            require(alien::rack_pattern::refusal(held,step).contains("Unfreeze"),"a frozen receiver holds a channel's steps");
            require(alien::rack_pattern::refusal(held,swing).contains("Unfreeze"),"and the rack's swing");
            require(alien::rack_pattern::refusal(held,same).isEmpty(),"but an unchanged setting is accepted");
            alien::rack_channel::Edit sound; sound.kind=alien::rack_channel::Kind::sound; sound.channel=0; sound.text=held.channelRack.info[0].sample=="builtin:hat"?"kick":"hat";
            require(alien::rack_channel::refusal(held,sound).contains("Unfreeze"),"and what a channel plays");
            alien::rack_channel::Edit sample; sample.kind=alien::rack_channel::Kind::sample; sample.channel=0; sample.description="C:/samples/held.wav"; sample.text="held";
            require(alien::rack_channel::refusal(held,sample).contains("Unfreeze"),"and which sample a channel loads");
            auto heldNotes=alien::rack::channelNotes(held.channelRack.pattern(shown),0); heldNotes.add(60,1.0,1.0);
            alien::rack_pattern::Edit notes; notes.kind=PatternKind::notes; notes.pattern=shown; notes.channel=0; notes.notes=std::make_shared<const alien::PianoRollPattern>(heldNotes);
            require(alien::rack_pattern::refusal(held,notes).contains("Unfreeze"),"and a channel's notes");
            alien::midi_import::ImportedClip beat; beat.lengthTicks=alien::PianoRollPattern::ticksPerStep*16; beat.notes.push_back({alien::midi_import::gmDrumChannel,36,0,60,.8f});
            alien::rack_pattern::Edit groove; groove.kind=PatternKind::groove; groove.groove=std::make_shared<const alien::midi_import::ImportedClip>(beat); groove.text="Beat";
            require(alien::rack_pattern::refusal(held,groove).contains("Unfreeze"),"and a groove, as a new pattern can play through that channel");
        }
        const auto metered=commands.preview(alien::command::SetMeterChange{0,3,4});
        require(metered.ok && metered.changed && !metered.after.timeline.frozenOriginals.empty(),"a time signature keeps the freeze");
        require(commands.execute(alien::command::SetMeterChange{0,3,4}).changed && c.isTrackFrozen(0) && alien::sameContent(metered.after,c.document()),"SetMeterChange does what Preview said");
        require(c.undo() && alien::sameContent(frozenDoc,c.document()),"one Undo restores the time signature");
    }
    require(alien::toProjectData(c.document()).valid(),"frozen controller state remains serializable");
    file.deleteFile();
}
static void freezeAudioAndSuspension() {
    auto project=std::make_unique<alien::SessionProjectData>();
    auto song=std::make_unique<alien::ArrangementPlayback>();song->timeline.setLengthBars(1);
    alien::timeline::Region region;region.row=0;region.source=0;
    require(song->timeline.place(region),"freeze render region");project->timeline=song->timeline;
    alien::PianoRollPattern notes;notes.loopSteps=16;notes.add(60,0,16,1);song->clips[0][0].pattern=notes;
    project->trackSettings[0].gain=0.1f;project->trackSettings[0].pan=0.5f;
    auto renderer=std::make_unique<ToneEngine>();auto& rack=renderer->plugins->racks[0];
    rack.instrumentAssigned=true;rack.instrument.processor=std::make_unique<TestProcessor>(true);
    rack.effectCount=1;rack.effects[0].processor=std::make_unique<TestProcessor>(false,12.0f,4);
    const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienFreezeAudio",".wav");
    alien::WavExportOptions options;options.freezeTrack=0;options.toTick=alien::timeline::ticksPerBar;
    alien::DrumSamplePointers drums{};std::atomic<bool> stop{false};juce::String error;
    require(alien::exportArrangementWav(file,*project,*song,drums,stop,error,renderer.get(),options),error.toRawUTF8());
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    require(reader && reader->usesFloatingPointData && reader->bitsPerSample==32,"freeze writes float32 headroom");
    juce::AudioBuffer<float> probe(2,512);require(reader->read(&probe,0,512,512,true,true),"read frozen audio");
    require(approx(probe.getSample(0,200),2.4f) && approx(probe.getSample(1,200),2.4f),"cache includes FX but ignores fader/pan and preserves values above full scale");
    reader.reset();auto imported=alien::importSessionAudioClip(file);require(imported.clip!=nullptr,"import frozen WAV");
    auto live=std::make_unique<ToneEngine>();live->prepare(48000);alien::ProjectController c(*live);c.pushDocumentToEngine();
    alien::test::setNotes(c, 0,0,notes, "Notes");require(alien::test::placeSongClip(c,0,0,0),"place original notes");
    auto& liveRack=live->plugins->racks[0];liveRack.instrumentAssigned=true;
    auto instrument=std::make_unique<TestProcessor>(true);auto* instrumentRaw=instrument.get();liveRack.instrument.processor=std::move(instrument);
    auto effect=std::make_unique<TestProcessor>(false,12.0f,4);auto* effectRaw=effect.get();liveRack.effects[0].processor=std::move(effect);liveRack.effectCount=1;
    live->plugins->prepare(48000);
    live->tracks[0].gain.store(0.1f);live->tracks[0].pan.store(0.5f);c.trackSettingsEdited(0);c.commit("Mix");
    require(alien::command::CommandEngine(c).execute(alien::command::FreezeTrack{alien::freeze_edit::capture(c.document(), 0), file, imported.clip}).changed, "install rendered cache");
    live->patternMode.store(2);live->timelineSeek.store(0);live->playing.store(true);
    std::array<float,512> l{},right{};float* outputs[]{l.data(),right.data()};
    for(int block=0;block<24;++block)live->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,512,{});
    require(instrumentRaw->processCalls==0 && effectRaw->processCalls==0,"frozen track never processes original instrument/effects");
    require(approx(l[400],0.12f) && approx(right[400],0.24f),"cache gain compensation preserves audible track level");
    const auto before=allocations;live->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,512,{});
    require(before==allocations,"frozen playback allocates nothing in callback");
    require(alien::command::CommandEngine(c).execute(alien::command::AddAutomationPoint{{0,alien::automation::Parameter::volume},0,0.2f}).changed,"automation remains editable");
    live->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,512,{});
    require(approx(l[400],0.24f) && approx(right[400],0.48f),"automation applies once after frozen cache");
    require(alien::command::CommandEngine(c).execute(alien::command::UnfreezeTrack{0}).changed,"restore original DSP");live->timelineSeek.store(0);
    live->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,512,{});
    require(instrumentRaw->processCalls>0 && effectRaw->processCalls>0,"unfreeze resumes original processing");
    imported.clip.reset();file.deleteFile();
}

static void mixerCommandHistory() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    alien::TrackMixerPanel panel(c, engine->tracks, engine->returns, engine->masterControls, engine->buses);
    panel.setSize(1400, 640);
    int commands = 0;
    panel.onTrackMixCommandExecuted = [&](int track) { require(track == 0, "command notification identifies its track"); ++commands; };
    auto* strip = panel.trackStrip(0);
    juce::Slider *gain = nullptr, *pan = nullptr; juce::Button *mute = nullptr, *solo = nullptr;
    const auto name = c.document().tracks[0].name;
    for (auto* child : strip->getChildren()) {
        if (child->getName() == name + " volume") gain = dynamic_cast<juce::Slider*>(child);
        if (child->getName() == name + " balance") pan = dynamic_cast<juce::Slider*>(child);
        if (child->getName() == name + " mute") mute = dynamic_cast<juce::Button*>(child);
        if (child->getName() == name + " solo") solo = dynamic_cast<juce::Button*>(child);
    }
    require(gain && pan && mute && solo, "mixer exposes all four track mix controls");
    c.selectClip(2, 1); c.markAsNewBaseline(); const auto baseline = c.document();
    engine->requestedPianoRollClip[0].store(1);
    gain->onDragStart(); gain->setValue(75, juce::sendNotificationSync);
    require(c.undoLabel() == "Set track volume" && c.document().tracks[0].settings.gain == .75f && engine->tracks[0].gain.load() == .75f,
        "mixer volume command immediately updates document, engine and named history");
    juce::Thread::sleep(alien::DocumentHistory::coalesceMilliseconds + 20);
    gain->setValue(50, juce::sendNotificationSync); gain->onDragEnd();
    require(c.undo() && !c.canUndo() && alien::sameContent(c.document(), baseline), "one long mixer drag is one undo step");
    panel.refreshSettings(); require(approx(static_cast<float>(gain->getValue()/100), baseline.tracks[0].settings.gain), "undo refresh restores the visible Mixer value");
    require(c.redo() && engine->tracks[0].gain.load() == .5f, "redo restores final drag value"); panel.refreshSettings();
    gain->onDragStart(); gain->setValue(60, juce::sendNotificationSync); gain->onDragEnd();
    require(c.undo() && engine->tracks[0].gain.load() == .5f && c.canUndo(), "a second drag is a separate undo step"); panel.refreshSettings();
    const auto count = commands;
    gain->onDragStart(); gain->onValueChange(); gain->onDragEnd();
    require(c.canRedo() && commands == count, "no-op drag preserves redo without notifications");
    pan->onDragStart(); pan->setValue(-25, juce::sendNotificationSync); pan->setValue(-50, juce::sendNotificationSync); pan->onDragEnd();
    require(c.undoLabel() == "Set track pan" && c.document().tracks[0].settings.pan == -.5f && c.undo() && engine->tracks[0].pan.load() == baseline.tracks[0].settings.pan,
        "pan command has independent one-gesture undo"); panel.refreshSettings();
    c.setExternalBusy(true); gain->setValue(20, juce::sendNotificationSync); pan->setValue(90, juce::sendNotificationSync);
    mute->setToggleState(true, juce::dontSendNotification); mute->onClick();
    require(engine->tracks[0].gain.load() == .5f && engine->tracks[0].pan.load() == baseline.tracks[0].settings.pan && !engine->tracks[0].mute.load() && c.canRedo(),
        "busy controls refuse without engine writes or redo loss"); c.setExternalBusy(false);
    mute->setToggleState(true, juce::dontSendNotification); mute->onClick();
    require(c.undoLabel() == "Set track mute" && c.document().tracks[0].settings.mute && c.undo() && !engine->tracks[0].mute.load() && c.redo(), "mute command supports undo and redo");
    c.setTrackSolo(1, true); c.commit("Other solo");
    solo->setToggleState(true, juce::dontSendNotification); solo->onClick();
    require(c.undoLabel() == "Set track solo" && engine->tracks[0].solo.load() && engine->tracks[1].solo.load() && c.undo() && !engine->tracks[0].solo.load() && engine->tracks[1].solo.load(),
        "solo is additive and undo preserves other tracks");
    alien::SessionTrackStrip session(c, *engine); session.setSize(alien::SessionTrackStrip::width, 400);
    session.onMixCommandExecuted = [&](int) { panel.refreshSettings(); };
    const auto point = session.ledRect(0).getCentre().toFloat(); const auto now = juce::Time::getCurrentTime();
    session.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
        1, 0, 0, 0, 0, &session, &session, now, point, now, 1, false));
    require(!c.document().tracks[0].settings.mute && !mute->getToggleState(), "Session mute command refreshes the same Mixer state");
    require(c.document().selectedTrack == 2 && c.document().selectedScene == 1 && engine->requestedPianoRollClip[0].load() == 1,
        "mix commands avoid legacy commits and preserve selection and queued playback");
    gain->onDragStart(); require(c.moveTrack(0, 1), "reorder track during queued drag"); c.commit("Move row");
    const auto moved = c.document(); const int notified = commands;
    // UISCALE-07: the panel hears the reorder and makes its strips again, so the dragged fader is gone rather than
    // stale. Nothing is left that could edit the track now in that place.
    require(panel.builtForLatestChange() && panel.trackStrip(0) != nullptr,
        "a reorder rebuilds the strips without being asked");
    require(alien::sameContent(c.document(), moved) && commands == notified, "stale Mixer events cannot edit a replacement track");
    std::cout << "PASS: Mixer command history, long/separate/no-op gestures, busy rejection, stable identity and Session synchronization\n";
}

static void directOutputMenuAndProject() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    engine->cueOutput.activeChannels.store(0b1111);
    alien::TrackMixerPanel panel(controller, engine->tracks, engine->returns, engine->masterControls,
                                engine->buses, nullptr, &engine->cueOutput);
    // REQ-27: the Control Room keys under the master fader drive the monitor flags.
    const std::function<juce::Button*(juce::Component&, const juce::String&)> button =
        [&button](juce::Component& parent, const juce::String& name) -> juce::Button* {
        for (auto* child : parent.getChildren()) {
            if (child->getName() == name) return dynamic_cast<juce::Button*>(child);
            if (auto* found = button(*child, name)) return found;
        }
        return nullptr;
    };
    for (const auto& [name, flag] : {std::pair{"Monitor mono", &engine->cueOutput.monitorMono},
                                     std::pair{"Monitor dim", &engine->cueOutput.monitorDim},
                                     std::pair{"Monitor mute", &engine->cueOutput.monitorMute}}) {
        auto* key = button(panel, name);
        require(key != nullptr && !key->getToggleState() && !flag->load(), "the Mixer has the monitor keys, off");
        key->setToggleState(true, juce::sendNotificationSync);
        require(flag->load(), "a monitor key turns its flag on");
        key->setToggleState(false, juce::sendNotificationSync);
        require(!flag->load(), "and off again");
    }
    {   // REQ-27: the second pair of speakers
        auto& cue = engine->cueOutput;
        auto* key = button(panel, "Alternate speakers");
        require(key != nullptr && key->isVisible() && !key->isEnabled(), "the Alt key waits for its outputs to be chosen");
        const std::function<juce::ComboBox*(juce::Component&)> chooserIn = [&chooserIn](juce::Component& parent) -> juce::ComboBox* {
            for (auto* child : parent.getChildren()) {
                if (child->getName() == "Alternate speaker outputs") return dynamic_cast<juce::ComboBox*>(child);
                if (auto* found = chooserIn(*child)) return found;
            }
            return nullptr;
        };
        auto* chooser = chooserIn(panel);
        require(chooser != nullptr && chooser->getNumItems() == 1 && chooser->getSelectedId() == 0, "the one extra pair is offered, not chosen");
        int remembered = -5;
        panel.master().onAltSpeakersChosen = [&](int pair) { remembered = pair; };
        chooser->setSelectedId(chooser->getItemId(0), juce::sendNotificationSync);
        require(cue.altPair.load() == 2 && remembered == 2 && key->isEnabled() && !cue.altSpeakers.load(), "choosing a pair is remembered and does not switch");
        key->setToggleState(true, juce::sendNotificationSync);
        require(cue.altSpeakers.load(), "the Alt key switches");
        cue.activeChannels.store(0b11);
        panel.master().tick();
        require(!cue.altSpeakers.load() && !key->getToggleState() && !key->isVisible() && cue.altPair.load() == 2, "without the pair the key goes off and away, and the choice is kept");
        cue.activeChannels.store(0b1111);
        panel.master().tick();
        require(key->isVisible() && key->isEnabled() && !key->getToggleState(), "and is back, off, with the pair");
        const auto file = juce::File::createTempFile(".xml");
        require(alien::loadAltSpeakers(file) == alien::noAltSpeakers, "no file, no second pair");
        require(alien::saveAltSpeakers(6, file) && alien::loadAltSpeakers(file) == 6, "the pair is kept on this machine");
        require(alien::saveAltSpeakers(3, file) && alien::loadAltSpeakers(file) == alien::noAltSpeakers, "a pair that cannot be is ignored");
        file.deleteFile();
    }
    constexpr int destination = -2;
    const int menuId = alien::trackOutputMenuId(destination);
    auto& menu = panel.trackStrip(0)->outputBox();
    require(menu.indexOfItemId(menuId) >= 0, "the Mixer lists active hardware pairs");
    menu.setSelectedId(menuId, juce::sendNotificationSync);
    require(controller.document().tracks[0].settings.output == destination && engine->tracks[0].output.load() == destination,
        "selecting a pair updates both the project and engine through the routing command");
    require(controller.undo() && engine->tracks[0].output.load() == -1
        && controller.redo() && engine->tracks[0].output.load() == destination, "direct output supports undo and redo");
    require(!panel.chooseOutput(0, -3) && engine->tracks[0].output.load() == destination, "non-pair destinations are refused");
    engine->cueOutput.activeChannels.store(0b0011);
    panel.tick();
    require(menu.getText().contains("unavailable") && engine->tracks[0].output.load() == destination,
        "unplugging the pair keeps the saved destination visible");

    alien::SessionProjectData project;
    project.trackSettings[0].output = destination;
    auto json = alien::serializeSessionProject(project);
    alien::SessionProjectData back;
    juce::String error;
    require(alien::parseSessionProject(json, back, error) && back.trackSettings[0].output == destination,
        "direct output round-trips through the project format");
    auto older = juce::JSON::parse(json);
    older.getDynamicObject()->setProperty("version", 75);
    require(!alien::parseSessionProject(juce::JSON::toString(older), back, error) && error.contains("format 76"),
        "older formats cannot claim to contain hardware output routes");
}

// LIVE-04: with more tracks than the eager limit, a strip is made when it scrolls into view.
static void stripsOnDemand() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::TrackMixerPanel panel(controller, engine->tracks, engine->returns, engine->masterControls,
                                engine->buses, nullptr, &engine->cueOutput);
    panel.setSize(900, 500);
    while (controller.document().canAddTrack()) require(controller.addTrack(), "tracks can be added");
    const int tracks = controller.document().trackCount();
    panel.setEagerStripLimit(8);
    require(panel.trackStripCount() == tracks, "every track still counts");
    require(panel.madeStripCount() > 0 && panel.madeStripCount() < tracks / 2, "only the strips in view are made");
    const int before = panel.madeStripCount();
    auto& viewport = panel.stripViewport();
    viewport.setViewPosition(viewport.getViewedComponent()->getWidth(), 0);
    require(panel.madeStripCount() > before, "scrolling makes the strips that came into view");
    auto* middle = panel.trackStrip(tracks / 2);
    require(middle != nullptr && middle->getWidth() > 0, "a strip asked for is made and placed");
    std::cout << "PASS: Mixer strips are made as they scroll into view\n";
}

static void trackStereoUtilities() {
    alien::TrackMixer mixer;
    mixer.prepare(48000);
    alien::TrackSettings settings;
    mixer.setTarget(settings, false);
    float left = 0.75f, right = 0.25f;
    mixer.process(left, right);
    require(left == 0.75f && right == 0.25f, "default stereo controls are transparent");

    settings.stereoWidth = 0.0f;
    settings.invertPolarity = true;
    mixer.setTarget(settings, false);
    mixer.process(left, right);
    require(left > 0.0f && left < 0.75f && !mixer.settled(), "live stereo changes glide");
    for (int i = 0; i < 4096; ++i) {
        left = 0.75f; right = 0.25f;
        mixer.process(left, right);
    }
    require(left == -0.5f && right == -0.5f && mixer.settled(), "zero width averages both channels and flips polarity");

    mixer.prepare(48000);
    settings.stereoWidth = 2.0f;
    settings.gain = 0.5f;
    settings.pan = 0.25f;
    left = 0.75f; right = 0.25f;
    mixer.processAutomated(left, right, settings, false);
    require(left == -0.375f && right == 0.0f, "automated fader and balance follow stereo width and polarity");

    Rig rig;
    rig.track().invertPolarity.store(true);
    const auto [outLeft, outRight] = rig.settled();
    require(approx(outLeft, -0.2f) && approx(outRight, -0.2f), "track polarity reaches the engine master output");
}

// REQ-39: Simple mode hides the advanced controls of a strip that are at their defaults, and changes nothing else.
static void simpleModeStrips() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::TrackMixerPanel panel(controller, engine->tracks, engine->returns, engine->masterControls, engine->buses);
    panel.setSize(1200, 800);
    auto* strip = panel.trackStrip(0);
    const auto find = [strip](const char* suffix) -> juce::Component* {
        for (auto* child : strip->getChildren()) if (child->getName().endsWith(suffix)) return child;
        return nullptr;
    };
    auto* delay = find(" delay");
    auto* polarity = dynamic_cast<juce::Button*>(find(" invert polarity"));
    auto* output = find(" output");
    auto& vca = strip->vcaChoice();
    require(delay && polarity && output, "the strip has the advanced controls");
    require(delay->isVisible() && polarity->isVisible() && output->isVisible() && vca.isVisible(), "Pro shows them");
    const auto serial = controller.changeSerial();
    panel.setSimple(true);
    require(!delay->isVisible() && !polarity->isVisible() && !output->isVisible() && !vca.isVisible()
            && !panel.routingControl().isVisible(), "Simple hides delay, phase, output, VCA and Routing");
    require(controller.changeSerial() == serial, "switching the mode does not change the project");
    panel.setSimple(false);
    polarity->setToggleState(true, juce::dontSendNotification);
    polarity->onClick();
    panel.setSimple(true);
    require(polarity->isVisible() && !delay->isVisible(), "an inverted track keeps its phase button in Simple");
    panel.rebuild();
    require(!panel.trackStrip(0)->vcaChoice().isVisible(), "rebuilt strips stay Simple");
    panel.setSimple(false);
    require(panel.routingControl().isVisible() && panel.trackStrip(0)->vcaChoice().isVisible(), "Pro brings them back");
    std::cout << "PASS: Simple mode mixer strips\n";
}

static void trackStereoPanelAndProject() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::TrackMixerPanel panel(controller, engine->tracks, engine->returns, engine->masterControls, engine->buses);
    auto* strip = panel.trackStrip(0);
    juce::Slider* width = nullptr;
    juce::Button* polarity = nullptr;
    for (auto* child : strip->getChildren()) {
        if (child->getName().endsWith(" stereo width")) width = dynamic_cast<juce::Slider*>(child);
        if (child->getName().endsWith(" invert polarity")) polarity = dynamic_cast<juce::Button*>(child);
    }
    require(width && polarity, "track strips expose both stereo controls");
    strip->setSize(118, 410);
    require(!width->getBounds().isEmpty() && !polarity->getBounds().isEmpty()
        && !width->getBounds().intersects(polarity->getBounds()), "stereo controls fit on a narrow strip");

    width->onDragStart();
    width->setValue(125, juce::sendNotificationSync);
    width->setValue(150, juce::sendNotificationSync);
    width->onDragEnd();
    polarity->setToggleState(true, juce::dontSendNotification);
    polarity->onClick();
    require(controller.document().tracks[0].settings.stereoWidth == 1.5f
        && controller.document().tracks[0].settings.invertPolarity
        && engine->tracks[0].stereoWidth.load() == 1.5f && engine->tracks[0].invertPolarity.load(),
        "mixer edits reach the document and engine");
    require(controller.undo() && !engine->tracks[0].invertPolarity.load()
        && engine->tracks[0].stereoWidth.load() == 1.5f, "polarity has its own undo step");
    require(controller.undo() && engine->tracks[0].stereoWidth.load() == 1.0f, "a width drag is one undo step");
    require(controller.redo() && controller.redo() && engine->tracks[0].invertPolarity.load(), "both edits redo");

    alien::SessionProjectData project, loaded;
    project.trackSettings[0] = controller.document().tracks[0].settings;
    juce::String error;
    auto json = alien::serializeSessionProject(project);
    require(alien::parseSessionProject(json, loaded, error) && loaded.trackSettings[0].stereoWidth == 1.5f
        && loaded.trackSettings[0].invertPolarity, "stereo utilities round-trip");
    const auto malformed = juce::JSON::parse(json);
    const auto trackSettings = malformed.getProperty("trackSettings", {});
    (*trackSettings.getArray())[0].getDynamicObject()->setProperty("stereoWidth", 2.5);
    require(!alien::parseSessionProject(juce::JSON::toString(malformed), loaded, error)
        && error.contains("stereo width"), "out-of-range width is rejected");
    auto legacy = juce::JSON::parse(alien::serializeSessionProject(alien::SessionProjectData{}));
    legacy.getDynamicObject()->setProperty("version", 94);
    require(alien::parseSessionProject(juce::JSON::toString(legacy), loaded, error)
        && loaded.trackSettings[0].stereoWidth == 1.0f && !loaded.trackSettings[0].invertPolarity,
        "older projects restore neutral stereo controls");
}

static void splitStereoPan() {
    alien::TrackMixer mixer;
    mixer.prepare(48000);
    alien::TrackSettings settings;
    settings.splitPan.enabled = true;
    mixer.setTarget(settings, false);
    float left = 0.75f, right = 0.25f;
    mixer.process(left, right);
    require(left == 0.75f && right == 0.25f, "default split pan preserves both channels");

    settings.splitPan = {1.0f, 0.0f, true};
    mixer.setTarget(settings, false);
    mixer.process(left, right);
    require(left < 0.75f && left > 0.125f && !mixer.settled(), "split pan changes glide from the old position");
    for (int i = 0; i < 4096; ++i) {
        left = 0.75f; right = 0.25f;
        mixer.process(left, right);
    }
    require(left == 0.125f && right == 0.875f && mixer.settled(), "each input is panned independently");

    settings.splitPan.right = -1.0f;
    mixer.prepare(48000);
    mixer.setTarget(settings, false);
    left = 0.75f; right = 0.25f;
    mixer.process(left, right);
    require(left == 0.25f && right == 0.75f, "opposite hard pans swap the channels");

    settings.splitPan.right = 0.0f;
    settings.gain = 0.5f;
    settings.pan = 0.25f;
    mixer.prepare(48000);
    left = 0.75f; right = 0.25f;
    mixer.processAutomated(left, right, settings, false);
    require(left == 0.046875f && right == 0.4375f, "balance and fader automation apply after split pan");
}

static void splitPanPanelAndProject() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::TrackMixerPanel panel(controller, engine->tracks, engine->returns, engine->masterControls, engine->buses);
    auto* strip = panel.trackStrip(0);
    juce::Button* mode = nullptr;
    juce::Slider* left = nullptr;
    juce::Slider* right = nullptr;
    juce::Slider* balance = nullptr;
    for (auto* child : strip->getChildren()) {
        const auto name = child->getName();
        if (name.endsWith(" pan mode")) mode = dynamic_cast<juce::Button*>(child);
        if (name.endsWith(" left channel pan")) left = dynamic_cast<juce::Slider*>(child);
        if (name.endsWith(" right channel pan")) right = dynamic_cast<juce::Slider*>(child);
        if (name.endsWith(" balance")) balance = dynamic_cast<juce::Slider*>(child);
    }
    require(mode && left && right && balance && balance->isVisible() && !left->isVisible() && !right->isVisible(),
        "legacy balance is the default pan mode");
    strip->setSize(118, 410);
    mode->setToggleState(true, juce::dontSendNotification);
    mode->onClick();
    require(!balance->isVisible() && left->isVisible() && right->isVisible()
        && !left->getBounds().isEmpty() && !right->getBounds().isEmpty() && !left->getBounds().intersects(right->getBounds()),
        "split mode presents both panners on a narrow strip");
    left->onDragStart();
    left->setValue(-50, juce::sendNotificationSync);
    left->setValue(25, juce::sendNotificationSync);
    left->onDragEnd();
    right->setValue(0, juce::sendNotificationSync);
    const alien::SplitPanSettings positioned{0.25f, 0.0f, true};
    require(controller.document().tracks[0].settings.splitPan == positioned
        && engine->tracks[0].snapshot().splitPan == positioned, "both panners reach project and engine");
    require(controller.undo() && controller.undo()
        && engine->tracks[0].snapshot().splitPan == alien::SplitPanSettings{-1.0f, 1.0f, true},
        "the left drag and right change are separate undo steps");
    require(controller.undo() && !engine->tracks[0].snapshot().splitPan.enabled
        && controller.redo() && controller.redo() && controller.redo(), "mode has its own undo step");
    strip->refreshSettings();
    mode->setToggleState(false, juce::dontSendNotification);
    mode->onClick();
    const alien::SplitPanSettings bypassed{0.25f, 0.0f, false};
    require(engine->tracks[0].snapshot().splitPan == bypassed && balance->isVisible(),
        "switching to balance preserves the stored split positions");

    alien::SessionProjectData project, loaded;
    project.trackSettings[0].splitPan = bypassed;
    project.trackSettings[1].splitPan = positioned;
    const auto json = alien::serializeSessionProject(project);
    juce::String error;
    require(alien::parseSessionProject(json, loaded, error) && loaded.trackSettings[0].splitPan == bypassed
        && loaded.trackSettings[1].splitPan == positioned && loaded.trackSettings[2].splitPan == alien::SplitPanSettings{},
        "split pan round-trips in either mode and defaults when absent");
    const auto malformed = juce::JSON::parse(json);
    const auto tracks = malformed.getProperty("trackSettings", {});
    const auto split = (*tracks.getArray())[0].getProperty("splitPan", {});
    split.getDynamicObject()->setProperty("right", 1.001);
    require(!alien::parseSessionProject(juce::JSON::toString(malformed), loaded, error)
        && error.contains("split stereo pan"), "invalid split pan positions are rejected");
}

static void trackDelay() {
    alien::TrackMixer mixer;
    mixer.prepare(48000, true);
    alien::TrackSettings settings;
    mixer.setTarget(settings, false);
    mixer.setDelay(0);
    float left = 0.5f, right = -0.25f;
    mixer.process(left, right);
    require(left == 0.5f && right == -0.25f && mixer.settled(), "no delay leaves the signal bit-identical");

    mixer.setDelay(5);
    require(!mixer.settled(), "a delayed track is never skipped as silent");
    std::array<float, 16> out{};
    for (int i = 0; i < 16; ++i) {
        float l = i == 0 ? 1.0f : 0.0f, r = l * 0.5f;
        mixer.process(l, r);
        out[static_cast<std::size_t>(i)] = l;
        if (i == 5) require(r == 0.5f, "both channels are delayed together");
    }
    require(out[5] == 1.0f && out[0] == 0.0f && out[4] == 0.0f && out[6] == 0.0f, "an impulse arrives exactly the delay later");

    mixer.setDelay(0);
    mixer.setDelay(3);
    float l = 0.0f, r = 0.0f;
    mixer.process(l, r);
    require(l == 0.0f, "raising a delay from none starts from silence");

    alien::TrackSettings invalid;
    invalid.delayMs = alien::maxTrackDelayMs + 1.0f;
    require(!invalid.valid(), "a delay beyond the limit is invalid");
    invalid.delayMs = std::nanf("");
    require(!invalid.valid(), "a non-finite delay is invalid");
}

static void trackDelayPanelAndProject() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::TrackMixerPanel panel(controller, engine->tracks, engine->returns, engine->masterControls, engine->buses);
    auto* strip = panel.trackStrip(0);
    strip->setSize(118, 450);
    juce::Slider* delay = nullptr;
    for (auto* child : strip->getChildren())
        if (child->getName().endsWith(" delay")) delay = dynamic_cast<juce::Slider*>(child);
    require(delay && !delay->getBounds().isEmpty(), "track strips expose a delay control");
    delay->onDragStart();
    delay->setValue(4.0, juce::sendNotificationSync);
    delay->setValue(8.0, juce::sendNotificationSync);
    delay->onDragEnd();
    require(controller.document().tracks[0].settings.delayMs == 8.0f && engine->tracks[0].delayMs.load() == 8.0f
        && engine->tracks[0].snapshot().delayMs == 8.0f, "the delay reaches the document and engine");
    require(controller.undo() && engine->tracks[0].delayMs.load() == 0.0f, "a delay drag is one undo step");
    require(controller.redo() && engine->tracks[0].delayMs.load() == 8.0f, "the delay redoes");
    require(!controller.editTrackDelay(0, alien::maxTrackDelayMs + 1.0f) && !controller.editTrackDelay(0, std::nanf("")),
        "an out-of-range delay is refused");

    alien::SessionProjectData project, loaded;
    project.trackSettings[0].delayMs = -12.5f;
    const auto json = alien::serializeSessionProject(project);
    juce::String error;
    require(alien::parseSessionProject(json, loaded, error) && loaded.trackSettings[0].delayMs == -12.5f
        && loaded.trackSettings[1].delayMs == 0.0f, "track delay round-trips and defaults to none");
    const auto malformed = juce::JSON::parse(json);
    const auto tracks = malformed.getProperty("trackSettings", {});
    (*tracks.getArray())[0].getDynamicObject()->setProperty("delayMs", 900.0);
    require(!alien::parseSessionProject(juce::JSON::toString(malformed), loaded, error) && error.contains("delay"),
        "an out-of-range saved delay is rejected");
    auto legacy = juce::JSON::parse(alien::serializeSessionProject(alien::SessionProjectData{}));
    legacy.getDynamicObject()->setProperty("version", 148);
    require(alien::parseSessionProject(juce::JSON::toString(legacy), loaded, error) && loaded.trackSettings[0].delayMs == 0.0f,
        "older projects load with no delay");
}

static void sessionCrossfadePersist() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::TrackMixerPanel panel(controller, engine->tracks, engine->returns, engine->masterControls,
                                 engine->buses, &engine->crossfadePosition);
    panel.rebuild();
    auto* strip = panel.trackStrip(0);
    juce::ComboBox* assignment = nullptr;
    for (auto* child : strip->getChildren())
        if (child->getName() == "Track crossfader assignment") assignment = dynamic_cast<juce::ComboBox*>(child);
    require(assignment && assignment->isVisible(), "track strips expose a crossfader assignment");
    juce::Slider* crossfader = nullptr;
    for (auto* child : panel.getChildren())
        if (child->getName() == "Session crossfader") crossfader = dynamic_cast<juce::Slider*>(child);
    require(crossfader && crossfader->isVisible(), "the mixer shows the Session crossfader");

    assignment->setSelectedId(2, juce::sendNotificationSync); // XF: A
    require(controller.document().tracks[0].settings.crossfade == alien::CrossfadeSide::a
        && engine->tracks[0].crossfadeSide.load() == alien::CrossfadeSide::a,
        "assigning A reaches the document and engine");
    crossfader->onDragStart();
    crossfader->setValue(0.5, juce::sendNotificationSync);
    crossfader->setValue(1.0, juce::sendNotificationSync);
    crossfader->onDragEnd();
    require(controller.document().crossfadePosition == 1.0f
        && engine->crossfadePosition.load() == 1.0f, "moving the crossfader updates document and engine");
    require(controller.undo() && controller.document().crossfadePosition == 0.0f
        && engine->crossfadePosition.load() == 0.0f, "a crossfader drag is one undo step");
    require(controller.undo() && controller.document().tracks[0].settings.crossfade == alien::CrossfadeSide::off
        && engine->tracks[0].crossfadeSide.load() == alien::CrossfadeSide::off,
        "assignment has its own undo step");
    require(controller.redo() && controller.redo()
        && controller.document().tracks[0].settings.crossfade == alien::CrossfadeSide::a
        && controller.document().crossfadePosition == 1.0f, "both crossfader edits redo");

    const auto data = alien::toProjectData(controller.document());
    require(data.crossfadePosition == 1.0f && data.trackSettings[0].crossfade == alien::CrossfadeSide::a,
            "toProjectData keeps crossfader state");
    juce::String error;
    const auto json = alien::serializeSessionProject(data);
    require(juce::JSON::parse(json).getProperty("version", 0) == juce::var(alien::sessionProjectFormatVersion),
            "crossfader projects use the current format");
    alien::SessionProjectData loaded;
    require(alien::parseSessionProject(json, loaded, error)
        && loaded.crossfadePosition == 1.0f && loaded.trackSettings[0].crossfade == alien::CrossfadeSide::a,
        "crossfader assignment and position round-trip");

    auto fromData = alien::fromProjectData(loaded);
    require(fromData.crossfadePosition == 1.0f && fromData.tracks[0].settings.crossfade == alien::CrossfadeSide::a,
            "fromProjectData restores crossfader state");
    controller.newProject();
    panel.rebuild();
    require(controller.document().crossfadePosition == 0.0f
        && controller.document().tracks[0].settings.crossfade == alien::CrossfadeSide::off
        && engine->crossfadePosition.load() == 0.0f
        && engine->tracks[0].crossfadeSide.load() == alien::CrossfadeSide::off,
        "a new project centres the crossfader and clears assignments");

    auto damaged = juce::JSON::parse(json);
    (*damaged.getProperty("trackSettings", {}).getArray())[0].getDynamicObject()->setProperty("crossfade", "left");
    require(!alien::parseSessionProject(juce::JSON::toString(damaged), loaded, error)
        && error.contains("crossfader assignment"), "bad assignment strings are refused");
    damaged = juce::JSON::parse(json);
    damaged.getDynamicObject()->setProperty("crossfadePosition", 1.5);
    require(!alien::parseSessionProject(juce::JSON::toString(damaged), loaded, error)
        && error.contains("crossfader position"), "out-of-range position is refused");
    auto legacy = juce::JSON::parse(alien::serializeSessionProject(alien::SessionProjectData{}));
    legacy.getDynamicObject()->setProperty("version", 100);
    (*legacy.getProperty("trackSettings", {}).getArray())[0].getDynamicObject()->setProperty("crossfade", "a");
    require(!alien::parseSessionProject(juce::JSON::toString(legacy), loaded, error)
        && error.contains("format 101"), "format 100 cannot carry crossfader assignments");
}

static void trackCuePfl() {
    Rig rig;
    rig.engine->cueOutput.activeChannels.store(0b110101);
    rig.engine->cueOutput.target.store(4);
    rig.engine->cueOutput.pflTracks.store(1);
    rig.track().gain.store(0.0f);
    rig.track().pan.store(1.0f);
    rig.track().mute.store(true);
    rig.track(1).solo.store(true);
    std::array<float, 1024> headphoneLeft{}, headphoneRight{};
    float* outputs[]{rig.left.data(), rig.right.data(), headphoneLeft.data(), headphoneRight.data()};
    const auto render = [&] {
        const auto before = allocations;
        rig.engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 4, 1024, {});
        require(allocations == before, "PFL routing allocates no memory in the audio callback");
    };
    for (int block = 0; block < 12; ++block) render();
    require(approx(headphoneLeft.back(), 0.2f) && approx(headphoneRight.back(), 0.2f)
        && approx(rig.left.back(), 0.0f) && approx(rig.right.back(), 0.0f),
        "PFL hears the cued track before pan and fader, even if muted or excluded by solo");
    rig.engine->masterControls.gain.store(0.0f);
    render();
    require(approx(headphoneLeft.back(), 0.2f) && approx(headphoneRight.back(), 0.2f), "PFL ignores the master fader");
    outputs[3] = nullptr;
    render();
    require(approx(headphoneLeft.back(), 0.0f), "PFL requires both hardware buffers");
    outputs[3] = headphoneRight.data();
    for (const int destination : {alien::cueMuted, alien::cueOnMain}) {
        rig.engine->cueOutput.target.store(destination);
        render();
        require(approx(headphoneLeft.back(), 0.0f) && approx(headphoneRight.back(), 0.0f)
            && approx(rig.left.back(), 0.0f) && approx(rig.right.back(), 0.0f), "PFL never falls back to Main");
    }

    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController controller(*engine);
    alien::TrackMixerPanel panel(controller, engine->tracks, engine->returns, engine->masterControls,
                                engine->buses, nullptr, &engine->cueOutput);
    juce::Button* cue = nullptr;
    for (auto* child : panel.trackStrip(0)->getChildren())
        if (child->getName().endsWith(" pre-fader cue")) cue = dynamic_cast<juce::Button*>(child);
    require(cue && cue->isVisible(), "the strip exposes a Cue switch");
    cue->setToggleState(true, juce::dontSendNotification);
    cue->onClick();
    require(engine->cueOutput.pflTracks.load() == 1 && !controller.undo(), "Cue is a monitoring control outside project history");
    require(controller.moveTrack(0, 1), "reorder a cued track");
    panel.rebuild();
    require(engine->cueOutput.pflTracks.load() == 2, "the cue follows the track across reorder");
    controller.newProject();
    panel.rebuild();
    require(engine->cueOutput.pflTracks.load() == 0, "replacing the project clears track cues");
}

// PARITY-32: a collapsed track folder folds its other members' strips away in the Mixer; the first member stays.
static void mixerFoldsCollapsedFolders() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    alien::command::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    while (c.document().trackCount() < 4) c.addTrack();
    alien::TrackMixerPanel panel(c, engine->tracks, engine->returns, engine->masterControls, engine->buses);
    panel.setSize(1400, 640);
    const auto& d = c.document();
    require(!panel.trackStripHidden(1) && panel.trackStrip(1)->isVisible(), "without a folder every strip shows");
    const auto widthBefore = panel.trackStrip(0)->getWidth();
    alien::TrackFolders folders;
    const auto id = folders.create("Strings", {d.trackId(alien::TrackRole::session, 1), d.trackId(alien::TrackRole::session, 2)});
    require(id != 0 && commands.execute(alien::command::SetTrackFolders{folders}).changed, "a folder is set");
    panel.refreshSettings();
    require(!panel.trackStripHidden(1) && !panel.trackStripHidden(2), "an expanded folder hides nothing");
    folders.setCollapsed(id, true);
    require(commands.execute(alien::command::SetTrackFolders{folders}).changed, "the folder collapses");
    panel.refreshSettings();
    require(!panel.trackStripHidden(1) && panel.trackStripHidden(2) && !panel.trackStripHidden(3), "a collapsed folder keeps its first member only");
    require(panel.trackStrip(1)->isVisible() && !panel.trackStrip(2)->isVisible() && panel.trackStrip(3)->isVisible(), "the folded strip is not shown");
    require(panel.trackStrip(3)->getX() == panel.trackStrip(2)->getX() && panel.trackStrip(3)->getX() > panel.trackStrip(1)->getX(),
            "the next strip closes the gap");
    require(panel.trackStrip(0)->getWidth() >= widthBefore, "the freed room is shared out");
    require(c.undo(), "undo");
    panel.refreshSettings();
    require(!panel.trackStripHidden(2) && panel.trackStrip(2)->isVisible(), "undoing the collapse brings the strip back");
}

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    trackCuePfl();
    splitStereoPan();
    splitPanPanelAndProject();
    trackDelay();
    trackDelayPanelAndProject();
    stripsOnDemand();
    trackStereoUtilities();
    trackStereoPanelAndProject();
    simpleModeStrips();
    sessionCrossfadePersist();
    directOutputMenuAndProject();
    mixerCommandHistory();
    freezeWorkflow();
    freezeAudioAndSuspension();
    stemPluginFailure();
    stemCaptureTiming();
    sendLevels();
    sessionCrossfade();
    returnStrips();
    delayCompensation();
    realTimeSafety();
    projectFormat();
    undoAndPanels();
    mixerFoldsCollapsedFolders();
    std::cout << "PASS: sends (pre/post, mute, solo), return strips and FX, return delay compensation, no allocation, format, undo, panels, Session crossfader persist\n";
    return 0;
}
