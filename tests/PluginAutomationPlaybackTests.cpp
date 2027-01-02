// Plugin parameter automation playback (T1-09 part 3, AUTO-03): a Song lane drives its plugin parameter, found by
// the plugin's instance ID and the parameter's ID (never a slot index), once per audio block, with no allocation;
// lanes for plugins that are missing, replaced or switched off do nothing; a plugin that crashes while receiving
// automation is switched off like any other failure. The automation editor offers the track's plugin parameters.
// RACK-01 part 2: a rack macro's Song lane moves every parameter mapped to the macro the same way.
#include <array>
#include <thread>
#include "ToneEngine.h"
#include "PluginHost.h"
#include "ProjectController.h"
#include "TimelineView.h"
#include "AutomationWriter.h"
#include <cstdlib>
#include <cstring>
#include <iostream>

using namespace alien;

static thread_local std::size_t allocations{};
void* operator new(std::size_t n) { ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}
static volatile std::uintptr_t zeroAddress = 0;

// A parameter that crashes when it is set, as a broken plugin might.
struct CrashingParameter final : juce::AudioParameterFloat {
    CrashingParameter() : juce::AudioParameterFloat(juce::ParameterID{"broken", 1}, "Broken", 0.0f, 1.0f, 0.5f) {}
    void setValue(float) override { *reinterpret_cast<volatile int*>(zeroAddress) = 1; }
};
// An effect with a "cutoff" and a "mix" parameter (and, if asked, a "broken" one), passing audio through.
struct TestEffect final : juce::AudioProcessor {
    explicit TestEffect(bool broken)
        : juce::AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo()).withOutput("Out", juce::AudioChannelSet::stereo())) {
        addParameter(cutoff = new juce::AudioParameterFloat(juce::ParameterID{"cutoff", 1}, "Cutoff", 0.0f, 1.0f, 0.5f));
        addParameter(mix = new juce::AudioParameterFloat(juce::ParameterID{"mix", 1}, "Mix", 0.0f, 1.0f, 1.0f));
        if (broken) addParameter(new CrashingParameter());
    }
    const juce::String getName() const override { return "Test effect"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override { return true; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        for (const auto metadata : midi) { if (heard++ == 0) heardAt = frames + metadata.samplePosition; }
        frames += buffer.getNumSamples();
        if (seen < static_cast<int>(sizes.size())) {
            const auto at = static_cast<std::size_t>(seen);
            sizes[at] = buffer.getNumSamples();
            if (auto* head = getPlayHead()) if (const auto position = head->getPosition()) times[at] = position->getTimeInSamples().orFallback(-1);
        }
        ++seen;
        if (auto* head = getPlayHead()) if (const auto position = head->getPosition()) told = *position;
        if (cutoff != nullptr) { lowest = std::min(lowest, cutoff->get()); highest = std::max(highest, cutoff->get()); } ++processed; }
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override { ++bypassed; }
    int processed{}, bypassed{};
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    juce::AudioParameterFloat* cutoff{};
float lowest{1.0f}, highest{0.0f};   // the cutoff values processBlock has seen
    // How processBlock was called since `seen` was last zeroed: each block's size and the playhead's sample time in it.
    int seen{}, frames{}, heard{}, heardAt{-1};   // and the MIDI it was given: how much, and where the first event fell
    std::array<int, 64> sizes{};
    std::array<juce::int64, 64> times{};
    juce::AudioPlayHead::PositionInfo told;   // the playhead in the latest block
    juce::AudioParameterFloat* mix{};
};

static PluginState effect(const char* id) {
    juce::PluginDescription d; d.name = id; d.pluginFormatName = "VST3"; d.fileOrIdentifier = id; d.isInstrument = false;
    return PluginState(d.createXml()->toString(), {});
}
// The same plugin as a Channel Rack channel's instrument, with an identity of its own.
static PluginState instrument(const char* id, std::uint64_t instance) {
    juce::PluginDescription d; d.name = id; d.pluginFormatName = "VST3"; d.fileOrIdentifier = id; d.isInstrument = true;
    PluginState state(d.createXml()->toString(), {});
    state.instanceId = instance;
    return state;
}
static TestEffect& channelAt(PluginRuntime& runtime, int channel) {
    return *dynamic_cast<TestEffect*>(runtime.rackChannels[static_cast<std::size_t>(channel)].processor.get());
}
static PluginFactory factory() {
    return [](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioProcessor> {
        return std::make_unique<TestEffect>(d.fileOrIdentifier == "broken");
    };
}
static TestEffect& effectAt(PluginRuntime& runtime, int rack, int slot) {
    return *dynamic_cast<TestEffect*>(runtime.racks[static_cast<std::size_t>(rack)].effects[static_cast<std::size_t>(slot)].processor.get());
}
static automation::ParameterLane ramp(std::uint64_t instance, const char* id, std::int64_t end) {
    automation::ParameterLane lane; lane.target = {instance, id};
    lane.put({0, 0.0f, automation::Curve::linear});
    lane.put({end, 1.0f, automation::Curve::linear});
    return lane;
}

static void lookups() {
    std::vector<automation::ParameterBinding> bindings{{7, "b", 0, 0, 1}, {3, "z", 1, -1, 0}, {7, "a", 0, 0, 0}, {3, "a", 2, 1, 4}};
    automation::sortBindings(bindings);
    require(bindings[0].instance == 3 && bindings[0].parameterId == "a" && bindings[3].parameterId == "b", "bindings sort by instance, then ID");
    const auto* found = automation::findSorted({7, "a"}, bindings);
    require(found != nullptr && found->parameter == 0 && automation::findSorted({3, "z"}, bindings)->slot == -1, "a target is found by binary search");
    require(automation::findSorted({7, "c"}, bindings) == nullptr && automation::findSorted({0, "a"}, bindings) == nullptr, "an unknown or invalid target is not");
    bindings.push_back({7, "a", 0, 1, 0});
    automation::sortBindings(bindings);
    require(automation::findSorted({7, "a"}, bindings) == nullptr, "an ambiguous target drives nothing");
    std::puts("PASS: bindings are found by instance and parameter ID");
}

// A plugin that reports things by itself, as real ones do (T1-09): Steinberg's Tranceformer reports "program and
// parameter list changed" every time it is prepared, and a meter reports values from the audio thread.
class SelfReportingEffect final : public juce::AudioProcessor {
public:
    SelfReportingEffect() : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo()).withOutput("Out", juce::AudioChannelSet::stereo())) {
        addParameter(depth = new juce::AudioParameterFloat(juce::ParameterID{"depth", 1}, "Depth", 0.0f, 1.0f, 0.5f));
        addParameter(meter = new juce::AudioParameterFloat(juce::ParameterID{"meter", 1}, "Meter", juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f,
                                                           juce::AudioParameterFloatAttributes().withAutomatable(false)));
    }
    void report() { updateHostDisplay(ChangeDetails().withProgramChanged(true).withParameterInfoChanged(true)); }
    const juce::String getName() const override { return "Self-reporting effect"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override { return true; }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& out) override { juce::MemoryOutputStream stream(out, false); stream.writeInt(patch); stream.writeFloat(depth->get()); }
    void setStateInformation(const void*, int) override {}
    juce::AudioParameterFloat* depth{};
    juce::AudioParameterFloat* meter{};
    int patch{};   // state that is not a parameter, such as which sound a sampler has loaded
};

static void selfReports() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, [](const juce::PluginDescription&, double, int, juce::String&) -> std::unique_ptr<juce::AudioProcessor> {
        return std::make_unique<SelfReportingEffect>();
    });
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].effects = {effect("reporter")};
    juce::MemoryBlock saved; SelfReportingEffect().getStateInformation(saved);   // a saved project, opened
    racks[0].effects[0].stateBase64 = saved.toBase64Encoding();
    require(host.restore(racks, master, 48000).isEmpty(), "the reporting effect loads");
    auto& plugin = *dynamic_cast<SelfReportingEffect*>(rt->racks[0].effects[0].processor.get());
    const auto reported = [&](auto&& action) { host.changed.store(false); action(); return host.changed.load(); };
    const auto elsewhere = [](auto&& action) { std::thread(action).join(); };

    require(!reported([&] { plugin.report(); }), "a report with nothing different is not an edit");
    require(!reported([&] { rt->prepare(48000); plugin.report(); }), "nor is the report a plugin makes when Save prepares it again");
    require(!reported([&] { elsewhere([&] { plugin.meter->setValueNotifyingHost(0.7f); }); }), "a meter moving on the audio thread is not an edit");
    require(reported([&] { elsewhere([&] { plugin.depth->setValueNotifyingHost(0.2f); }); }), "a parameter a MIDI controller moves on the audio thread is");
    require(reported([&] { plugin.depth->setValueNotifyingHost(0.9f); }), "so is one set in the plugin's window or by a MIDI mapping");
    require(reported([&] { plugin.patch = 5; plugin.report(); }), "a program change that alters the state is an edit");
    require(!reported([&] { plugin.report(); }), "and is counted once");
    require(reported([&] { plugin.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true)); }),
            "a plugin that says its state changed is believed");
    plugin.patch = 8;
    host.snapshot(racks, master);
    require(!reported([&] { plugin.report(); }), "a state that has just been saved is the one later reports are compared with");
    std::puts("PASS: what a plugin reports by itself does not count as an edit");
}

static void runtime() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].effects = {effect("first"), effect("second")};
    racks[1].effects = {effect("broken")};
    require(host.restore(racks, master, 48000).isEmpty(), "the test effects load");
    require(rt->parameterBindings.size() == 7, "restoring binds every automatable parameter with an ID");
    const auto first = racks[0].effects[0].instanceId, second = racks[0].effects[1].instanceId, broken = racks[1].effects[0].instanceId;

    std::vector<automation::ParameterLane> lanes{ramp(second, "cutoff", 1000), ramp(first, "mix", 1000)};
    lanes[1].points = {{0, 0.25f, automation::Curve::hold}};
    lanes.push_back(ramp(12345, "cutoff", 1000));   // a plugin that is not loaded
    auto off = ramp(first, "cutoff", 1000); off.enabled = false; lanes.push_back(off);
    const auto before = allocations;
    const int changed = rt->applyParameterAutomation(lanes, 250.0);
    require(allocations == before, "applying automation does not allocate");
    require(changed == 2 && std::abs(effectAt(*rt, 0, 1).cutoff->get() - 0.25f) < 1e-6f && std::abs(effectAt(*rt, 0, 0).mix->get() - 0.25f) < 1e-6f,
            "each lane sets its own plugin's parameter, by instance ID, not slot");
    require(effectAt(*rt, 0, 0).cutoff->get() == 0.5f, "a disabled lane, and a lane for a missing plugin, change nothing");
    require(rt->applyParameterAutomation(lanes, 250.0) == 0, "an unchanged value is not sent again");
    rt->applyParameterAutomation(lanes, 2000.0);
    require(effectAt(*rt, 0, 1).cutoff->get() == 1.0f, "after the last point the lane holds its value");

    // The FX are swapped round: the lanes follow the plugins.
    std::swap(racks[0].effects[0], racks[0].effects[1]);
    host.restore(racks, master, 48000);
    rt->applyParameterAutomation(lanes, 750.0);
    require(std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.75f) < 1e-6f && effectAt(*rt, 0, 1).cutoff->get() == 0.5f,
            "after a reorder the lane still drives the same plugin");

    // A plugin that crashes while receiving automation is switched off and reported, nothing else.
    std::vector<automation::ParameterLane> crashing{ramp(broken, "broken", 1000)};
    rt->applyParameterAutomation(crashing, 100.0);
    PluginFault fault;
    require(rt->racks[1].effects[0].faulted.get() && rt->faults.pop(fault) && fault.phase == PluginPhase::automation && fault.rack == 1,
            "a crash while receiving automation switches the plugin off");
    require(rt->applyParameterAutomation(crashing, 200.0) == 0, "and it is not called again");
    std::puts("PASS: lanes drive plugin parameters without allocating, through reorders and crashes");
}

// Through the engine: a one-bar Song with a lane from 0 to 1 sweeps the parameter while it plays.
static void engine() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    PluginHost host(*engine->plugins, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].effects = {effect("swept")};
    host.restore(racks, master, 48000);
    auto& swept = effectAt(*engine->plugins, 0, 0);
    auto song = std::make_unique<ArrangementPlayback>();
    song->timeline.setLengthBars(1);
    song->timeline.parameterLanes.push_back(ramp(racks[0].effects[0].instanceId, "cutoff", timeline::ticksPerBar));
    require(engine->arrangementMailbox.publish(*song), "the song is accepted");
    std::array<float, 512> left{}, right{};
    const auto render = [&](int blocks) {
        float* outputs[]{left.data(), right.data()};
        for (int b = 0; b < blocks; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
    };
    engine->patternMode.store(2);
    render(4);
    require(swept.cutoff->get() == 0.5f, "stopped, the parameter keeps its own value");
    engine->playing.store(true);
    // One bar at the default tempo; render a quarter of it and check where the sweep is.
    const double barSeconds = 4.0 * 60.0 / engine->bpm.load();
    const int quarter = static_cast<int>(barSeconds * 48000.0 / 4.0 / 512.0);
    float previous = -1.0f; bool rising = true;
    for (int b = 0; b < quarter; ++b) { render(1); rising = rising && swept.cutoff->get() >= previous; previous = swept.cutoff->get(); }
    const float expected = static_cast<float>(quarter * 512) / static_cast<float>(barSeconds * 48000.0);
    require(rising && expected > 0.2f && std::abs(swept.cutoff->get() - expected) < 0.05f,
            "while the song plays the parameter follows the lane, a block at a time");
    engine->playing.store(false);
    render(2);
    const float stopped = swept.cutoff->get();
    render(4);
    require(swept.cutoff->get() == stopped, "stopping leaves the last value");
    std::puts("PASS: a Song lane sweeps its plugin parameter while the song plays");
}

// PARITY-33: a bypass lane switches its plugin out and back in while the Song plays.
static void bypassLane() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    PluginHost host(*engine->plugins, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    master.effects = {effect("limiter")};
    require(host.restore(racks, master, 48000).isEmpty(), "a master FX loads");
    auto& fx = effectAt(*engine->plugins, PluginRuntime::masterIndex, 0);
    const auto run = [&](std::optional<float> value) {
        auto song = std::make_unique<ArrangementPlayback>();
        song->timeline.setLengthBars(1);
        if (value) song->timeline.parameterLanes.push_back({{master.effects[0].instanceId, automation::bypassParameterId}, true, {{0, *value, automation::Curve::hold}}});
        require(engine->arrangementMailbox.publish(*song), "the song is accepted");
        std::array<float, 512> left{}, right{};
        float* outputs[]{left.data(), right.data()};
        engine->patternMode.store(2); engine->playing.store(true);
        fx.processed = fx.bypassed = 0;
        const auto before = allocations;
        for (int b = 0; b < 4; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
        require(allocations == before, "a bypass lane does not allocate");
        engine->playing.store(false);
    };
    run(1.0f);
    require(fx.processed == 0 && fx.bypassed > 0, "a bypass lane at 1 bypasses the plugin");
    run(0.0f);
    require(fx.processed > 0 && fx.bypassed == 0, "at 0 it plays");
    run(std::nullopt);
    require(fx.processed > 0 && fx.bypassed == 0, "without a lane the plugin's own switch counts");
    std::puts("PASS: a bypass lane switches its plugin");
}

// T1-09 part 5: the Channel Rack's plugin instruments and the master's, returns' and buses' plugins are automated the
// same way: bound by identity after either kind of restore, driven without allocation, contained when they crash,
// and offered to the editor by place.
static void rackAndMaster() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    PluginHost host(*engine->plugins, {}, factory());
    auto& rt = *engine->plugins;
    std::vector<PluginRackState> racks(1); PluginRackState master;
    master.effects = {effect("limiter")};
    require(host.restore(racks, master, 48000).isEmpty(), "a master FX loads");
    require(host.restoreRackChannels({instrument("keys", 501), instrument("broken", 502)}, 48000).isEmpty(), "two rack instruments load");
    require(rt.parameterBindings.size() == 2 + 2 + 3, "restoring the rack binds its instruments' parameters too, next to the master's");
    // The mixer restored again (as after a plugin change) keeps the rack's instruments bound.
    require(host.restore(racks, master, 48000).isEmpty() && rt.parameterBindings.size() == 7, "and a mixer restore keeps them");
    const auto masterFx = master.effects[0].instanceId;

    std::vector<automation::ParameterLane> lanes{ramp(501, "cutoff", 1000), ramp(masterFx, "mix", 1000)};
    const auto before = allocations;
    require(rt.applyParameterAutomation(lanes, 250.0) == 2, "a rack instrument's lane and a master FX lane both play");
    require(allocations == before, "without allocating");
    require(std::abs(channelAt(rt, 0).cutoff->get() - 0.25f) < 1e-6f && std::abs(effectAt(rt, PluginRuntime::masterIndex, 0).mix->get() - 0.25f) < 1e-6f,
            "each drives its own plugin");
    rt.applyParameterAutomation(lanes, 900.0);
    require(std::abs(channelAt(rt, 0).cutoff->get() - 0.9f) < 1e-6f && channelAt(rt, 1).cutoff->get() == 0.5f,
            "the other rack instrument is left alone");

    // A rack instrument that crashes while receiving automation is switched off and reported by its channel.
    std::vector<automation::ParameterLane> crashing{ramp(502, "broken", 1000)};
    rt.applyParameterAutomation(crashing, 100.0);
    PluginFault fault;
    require(rt.rackChannels[1].faulted.get() && rt.faults.pop(fault) && fault.phase == PluginPhase::automation
            && fault.rack == PluginRuntime::channelBase + 1, "a crash while receiving automation switches the rack instrument off");
    require(rt.applyParameterAutomation(crashing, 200.0) == 0, "and it is not called again");

    // Through the engine: a Song lane sweeps the rack instrument's parameter while the song plays.
    auto song = std::make_unique<ArrangementPlayback>();
    song->timeline.setLengthBars(1);
    song->timeline.parameterLanes.push_back(ramp(501, "mix", timeline::ticksPerBar));
    require(engine->arrangementMailbox.publish(*song), "the song is accepted");
    std::array<float, 512> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    engine->patternMode.store(2);
    engine->playing.store(true);
    const auto playing = allocations;
    for (int b = 0; b < 24; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
    require(allocations == playing, "playing rack-instrument automation does not allocate");
    require(channelAt(rt, 0).mix->get() > 0.1f && channelAt(rt, 0).mix->get() < 0.5f, "the song sweeps the rack instrument's parameter");
    engine->playing.store(false);

    // What the editor is offered.
    const auto rackChoices = host.parameterChoices(PluginHost::channelRackChoices);
    require(rackChoices.size() == 2 && rackChoices[0].plugin == "Channel 1: keys" && rackChoices[0].target == automation::ParameterTarget{501, "cutoff"},
            "the Channel Rack offers each working instrument's parameters, by channel");
    const auto masterChoices = host.parameterChoices(PluginRuntime::masterIndex);
    require(masterChoices.size() == 2 && masterChoices[0].plugin == "FX 1: limiter", "the master offers its FX's parameters");
    ToneEngine other;
    ProjectController controller(other);
    const auto targets = PluginHost::automationTargets(controller.document());
    int returnsInUse = 0;
    for (const auto& ret : controller.document().returns) returnsInUse += ret.used ? 1 : 0;
    const int channels = controller.document().channelRack.channelCount;
    require(targets.front() == std::pair<int, juce::String>{PluginRuntime::masterIndex, "Master"}
            && static_cast<int>(targets.size()) == 2 + returnsInUse + channels && targets[1].first == PluginRuntime::returnIndex(0)
            && targets[static_cast<std::size_t>(1 + returnsInUse)] == std::pair<int, juce::String>{PluginHost::channelRackChoices, "Channel Rack"}
            && targets.back().first == PluginRuntime::channelBase + channels - 1,
            "the editor's other places: the master, each return in use, the Channel Rack, then each channel");
    std::puts("PASS: rack instruments and master FX are automated like track plugins");
}

static juce::MouseEvent mouse(juce::Component& c, juce::Point<float> p, bool right = false) {
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p,
        juce::ModifierKeys(right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier),
        1.0f, 0, 0, 0, 0, &c, &c, now, p, now, 1, false);
}
// The automation editor lists the chosen track's plugin parameters, one submenu per plugin, and draws their lanes.
static void editor() {
    ToneEngine engine;
    ProjectController c(engine);
    c.pushDocumentToEngine();
    TrackAutomationEditor editor(c);
    editor.setSize(900, 180);
    editor.pluginParameters = [](int track) {
        std::vector<TrackAutomationEditor::PluginParameter> list;
        if (track == 0) {
            list.push_back({{42, "cutoff"}, "FX 1: Filter", "Cutoff"});
            list.push_back({{42, "mix"}, "FX 1: Filter", "Mix"});
            list.push_back({{77, "decay"}, "FX 2: Reverb", "Decay"});
        }
        return list;
    };
    editor.refresh();
    juce::ComboBox* parameter = nullptr; juce::ComboBox* track = nullptr; juce::TextButton* read = nullptr;
    for (auto* child : editor.getChildren()) {
        if (child->getName() == "Automation parameter") parameter = dynamic_cast<juce::ComboBox*>(child);
        if (child->getName() == "Automation track") track = dynamic_cast<juce::ComboBox*>(child);
        if (child->getName() == "Automation read") read = dynamic_cast<juce::TextButton*>(child);
    }
    require(parameter != nullptr && track != nullptr && read != nullptr, "the editor's controls");
    juce::StringArray menus;
    for (juce::PopupMenu::MenuItemIterator it(*parameter->getRootMenu()); it.next();) if (it.getItem().subMenu) menus.add(it.getItem().text);
    require(menus == juce::StringArray({"Macros", "FX 1: Filter", "FX 2: Reverb"}) && parameter->getItemText(parameter->getNumItems() - 1) == "Decay",
            "the rack's macros, then each plugin's parameters, are offered in a submenu of their own");
    parameter->setSelectedId(TrackAutomationEditor::pluginBase + 1, juce::sendNotificationSync);
    editor.mouseDown(mouse(editor, {450, 42}));
    editor.mouseUp(mouse(editor, {450, 42}));
    const auto& lanes = c.timeline().parameterLanes;
    require(lanes.size() == 1 && lanes[0].target == automation::ParameterTarget{42, "mix"} && lanes[0].points.size() == 1
            && lanes[0].points[0].value == 1.0f && c.timeline().automationLanes.empty(),
            "drawing at the top makes a plugin lane point at the parameter's maximum, not a track lane");
    editor.mouseDown(mouse(editor, {450, 42}, true));
    editor.mouseUp(mouse(editor, {450, 42}, true));
    require(c.timeline().parameterLanes[0].points.empty(), "right-clicking the point deletes it");
    require(c.undo() && c.timeline().parameterLanes[0].points.size() == 1, "which undoes in one step");
    read->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    require(!c.timeline().parameterLanes[0].enabled, "Read switches the plugin lane off");
    // P0 WS-5: a plugin parameter's lane can be armed to record from the plugin's own window.
    juce::ComboBox* mode = nullptr;
    for (auto* child : editor.getChildren()) if (child->getName() == "Automation mode") mode = dynamic_cast<juce::ComboBox*>(child);
    require(mode != nullptr && mode->isEnabled() && mode->getSelectedId() == 1, "the mode chooser is offered for a plugin lane, Off to start");
    mode->setSelectedId(4, juce::sendNotificationSync);
    require(c.timeline().parameterLanes[0].mode == automation::WriteMode::touch && c.undoLabel() == "Set automation mode", "choosing Touch arms the plugin lane");
    require(c.undo() && c.timeline().parameterLanes[0].mode == automation::WriteMode::read, "one Undo disarms it");
    editor.refresh();
    editor.refresh();
    require(parameter->getSelectedId() == TrackAutomationEditor::pluginBase + 1, "the parameter stays chosen across a refresh");
    // A macro lane (RACK-01 part 2): drawn like a plugin's, 0 to 1, named by the rack's track identity.
    parameter->setSelectedId(TrackAutomationEditor::macroBase + 3, juce::sendNotificationSync);
    editor.mouseDown(mouse(editor, {450, 42}));
    editor.mouseUp(mouse(editor, {450, 42}));
    const auto& macroLanes = c.timeline().macroLanes;
    require(macroLanes.size() == 1 && macroLanes[0].track == c.document().trackId(TrackRole::session, 0).value && macroLanes[0].macro == 3
            && macroLanes[0].points.size() == 1 && macroLanes[0].points[0].value == 1.0f && c.timeline().automationLanes.empty(),
            "drawing at the top of Macro 4 makes the track's macro lane at its maximum");
    editor.refresh();
    require(parameter->getSelectedId() == TrackAutomationEditor::macroBase + 3 && read->getToggleState(), "the macro stays chosen, its lane playing");
    track->setSelectedId(2, juce::sendNotificationSync);
    require(parameter->getSelectedId() == 1 && parameter->getNumItems() == 3 + 4 + 6 + 8, "a track without plugins offers its own lanes, its synth settings and its macros");

    // The master and the Channel Rack (T1-09 part 5): only their plugins' parameters, and no track lane is ever made.
    editor.pluginTargets = [] { return std::vector<std::pair<int, juce::String>>{{PluginRuntime::masterIndex, "Master"}, {PluginHost::channelRackChoices, "Channel Rack"}}; };
    editor.pluginParameters = [](int rack) {
        std::vector<TrackAutomationEditor::PluginParameter> list;
        if (rack == PluginHost::channelRackChoices) list.push_back({{501, "cutoff"}, "Channel 1: Keys", "Cutoff"});
        return list;
    };
    editor.refresh();
    require(track->getItemText(track->getNumItems() - 2) == "Master" && track->getItemText(track->getNumItems() - 1) == "Channel Rack",
            "the master and the Channel Rack are offered after the tracks");
    track->setSelectedId(TrackAutomationEditor::targetBase + PluginHost::channelRackChoices, juce::sendNotificationSync);
    require(parameter->getNumItems() == 1 && parameter->getSelectedId() == TrackAutomationEditor::pluginBase,
            "the Channel Rack offers its instruments' parameters only, the first one chosen");
    const auto lanesBefore = c.timeline().parameterLanes.size();
    editor.mouseDown(mouse(editor, {450, 100}));
    editor.mouseUp(mouse(editor, {450, 100}));
    require(c.timeline().parameterLanes.size() == lanesBefore + 1 && c.timeline().parameterLanes.back().target == automation::ParameterTarget{501, "cutoff"}
            && c.timeline().automationLanes.empty(), "drawing there makes the instrument's lane");
    track->setSelectedId(TrackAutomationEditor::targetBase + PluginRuntime::masterIndex, juce::sendNotificationSync);
    require(parameter->getNumItems() == 10 && parameter->getSelectedId() == TrackAutomationEditor::mixBase, "the master without plugins offers its Volume and Mute, then its macros");
    parameter->setSelectedId(TrackAutomationEditor::macroBase, juce::sendNotificationSync);
    editor.mouseDown(mouse(editor, {450, 100}));
    editor.mouseUp(mouse(editor, {450, 100}));
    require(c.timeline().macroLanes.size() == 2 && c.timeline().macroLanes[1].track == c.document().trackId(TrackRole::master).value
            && c.timeline().automationLanes.empty(), "and drawing there makes the master's macro lane");
    editor.pluginParameters = [](int) { return std::vector<TrackAutomationEditor::PluginParameter>{}; };
    track->setSelectedId(TrackAutomationEditor::targetBase + PluginHost::channelRackChoices, juce::sendNotificationSync);
    require(parameter->getNumItems() == 1 && parameter->getSelectedId() == TrackAutomationEditor::noParameter, "a place without plugins or macros says so");
    const auto snapshot = c.timeline();
    editor.mouseDown(mouse(editor, {450, 100}));
    editor.mouseUp(mouse(editor, {450, 100}));
    require(c.timeline() == snapshot, "and drawing there changes nothing");
    editor.pluginTargets = [] { return std::vector<std::pair<int, juce::String>>{}; };
    editor.refresh();
    require(track->getSelectedId() == 1, "a place that has gone falls back to track 1");
    std::puts("PASS: the automation editor offers and draws plugin parameter lanes");
}

// RACK-01: a rack's macros set the parameters mapped to them on the loaded plugins, each across its own range, by
// instance and parameter ID; a target that is not loaded is skipped, and a plugin that crashes on it is switched off.
static void macros() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].effects = {effect("first"), effect("second")};
    racks[1].effects = {effect("broken")};
    require(host.restore(racks, master, 48000).isEmpty(), "the test effects load");
    const auto first = racks[0].effects[0].instanceId, second = racks[0].effects[1].instanceId, broken = racks[1].effects[0].instanceId;
    require(std::abs(host.parameterValue(0, first, "cutoff") - 0.5f) < 1e-6f && host.parameterValue(0, first, "nothing") < 0
            && host.parameterValue(0, 12345, "cutoff") < 0, "a loaded parameter's value can be read, by instance and ID");

    auto& macro = racks[0].macros[0];
    macro.value = 0.25f;
    macro.targets = {{second, "cutoff", 0, 1}, {first, "mix", 1, 0}, {12345, "cutoff", 0, 1}, {first, "nothing", 0, 1}};
    racks[0].macros[1].value = 1; racks[0].macros[1].targets = {{first, "cutoff", 0.2f, 0.6f}};
    require(racks[0].valid(), "two macros on different parameters");
    require(host.applyMacros(0, racks[0]) == 3, "each loaded target is set once; a missing device or parameter is skipped");
    require(std::abs(effectAt(*rt, 0, 1).cutoff->get() - 0.25f) < 1e-6f && std::abs(effectAt(*rt, 0, 0).mix->get() - 0.75f) < 1e-6f
            && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.6f) < 1e-6f, "each parameter goes to its place in its target's range, reversed ones too");
    macro.value = 1;
    host.applyMacros(0, racks[0]);
    require(effectAt(*rt, 0, 1).cutoff->get() == 1.0f && effectAt(*rt, 0, 0).mix->get() == 0.0f, "the macro at its top sets each range's end");
    require(host.applyMacros(1, racks[0]) == 0, "on another rack the targets' devices are not there, so nothing is set");
    require(host.applyMacros(-1, racks[0]) == 0 && host.applyMacros(PluginRuntime::rackCount, racks[0]) == 0, "a rack number out of range sets nothing");

    racks[1].macros[0].targets = {{broken, "broken", 0, 1}};
    require(host.applyMacros(1, racks[1]) == 0 && rt->racks[1].effects[0].faulted.get(), "a plugin that crashes when a macro sets it is switched off");
    require(host.applyMacros(1, racks[1]) == 0, "and it is not called again");
    std::puts("PASS: rack macros set their mapped plugin parameters by instance and ID");
}

// RACK-01 part 2: a macro lane moves each parameter its macro is mapped to, across that target's range, a block at a
// time and without allocating; a lane that does not play, and a target that is not loaded, do nothing.
static void macroLanes() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].effects = {effect("first"), effect("second")};
    racks[1].effects = {effect("broken")};
    require(host.restore(racks, master, 48000).isEmpty(), "the test effects load");
    const auto first = racks[0].effects[0].instanceId, second = racks[0].effects[1].instanceId, broken = racks[1].effects[0].instanceId;

    automation::MacroPlayback macro;
    macro.lane = {1, 0, true, {}};
    macro.lane.put({0, 0.0f, automation::Curve::linear});
    macro.lane.put({1000, 1.0f, automation::Curve::linear});
    macro.targets = {{{second, "cutoff"}, 0.5f, 1.0f}, {{first, "mix"}, 1.0f, 0.0f}, {{first, "cutoff"}, 0.0f, 0.5f}, {{12345, "cutoff"}, 0.0f, 1.0f}};
    auto off = macro; off.lane.enabled = false; off.targets = {{{second, "mix"}, 0.0f, 0.0f}};
    std::vector<automation::MacroPlayback> macros{macro, off};
    const auto before = allocations;
    const int changed = rt->applyMacroAutomation(macros, 500.0);
    require(allocations == before, "applying macro lanes does not allocate");
    require(changed == 3 && std::abs(effectAt(*rt, 0, 1).cutoff->get() - 0.75f) < 1e-6f && std::abs(effectAt(*rt, 0, 0).mix->get() - 0.5f) < 1e-6f
            && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.25f) < 1e-6f, "each mapped parameter goes to its place in its own range, reversed ones too");
    require(effectAt(*rt, 0, 1).mix->get() == 1.0f, "a macro lane that does not play changes nothing");
    require(rt->applyMacroAutomation(macros, 500.0) == 0, "an unchanged value is not sent again");
    rt->applyMacroAutomation(macros, 5000.0);
    require(effectAt(*rt, 0, 1).cutoff->get() == 1.0f && effectAt(*rt, 0, 0).mix->get() == 0.0f, "after the last point the lane holds its value");

    std::vector<automation::MacroPlayback> crashing{macro};
    crashing[0].targets = {{{broken, "broken"}, 0.0f, 1.0f}};
    rt->applyMacroAutomation(crashing, 100.0);
    PluginFault fault;
    require(rt->racks[1].effects[0].faulted.get() && rt->faults.pop(fault) && fault.phase == PluginPhase::automation,
            "a plugin that crashes when a macro lane sets it is switched off");
    require(rt->applyMacroAutomation(crashing, 200.0) == 0, "and it is not called again");
    std::puts("PASS: macro lanes move their mapped parameters without allocating");
}

// PARITY-34 part 1: a macro whose LFO is on moves each mapped parameter around the knob's value, a block at a time and
// without allocating; an LFO that is off, a macro a Song lane plays, and a target that is not loaded do nothing.
static void macroLfos() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].effects = {effect("first"), effect("second")};
    racks[1].effects = {effect("broken")};
    require(host.restore(racks, master, 48000).isEmpty(), "the LFO test effects load");
    const auto first = racks[0].effects[0].instanceId, second = racks[0].effects[1].instanceId, broken = racks[1].effects[0].instanceId;

    automation::MacroLfoPlayback playback;
    playback.track = 7; playback.macro = 3; playback.base = 0.5f;
    playback.lfo.on = true; playback.lfo.shape = static_cast<int>(LfoShape::square); playback.lfo.sync = false; playback.lfo.rate = 1.0f; playback.lfo.depth = 0.25f;
    playback.targets = {{{second, "cutoff"}, 0.0f, 1.0f}, {{first, "mix"}, 1.0f, 0.0f}, {{12345, "cutoff"}, 0.0f, 1.0f}};
    std::vector<automation::MacroLfoPlayback> lfos{playback};
    const auto never = [](const automation::MacroLfoPlayback&) { return false; };
    const auto before = allocations;
    const int changed = rt->applyMacroLfos(lfos, 0.1, 0.0, never);   // the first half of a cycle: high
    require(allocations == before, "applying macro LFOs does not allocate");
    require(changed == 2 && std::abs(effectAt(*rt, 0, 1).cutoff->get() - 0.75f) < 1e-6f && std::abs(effectAt(*rt, 0, 0).mix->get() - 0.25f) < 1e-6f,
            "the knob's value plus the LFO sets each mapped parameter in its own range, reversed ones too");
    require(rt->applyMacroLfos(lfos, 0.2, 0.0, never) == 0, "an unchanged value is not sent again");
    require(rt->applyMacroLfos(lfos, 0.6, 0.0, never) == 2 && std::abs(effectAt(*rt, 0, 1).cutoff->get() - 0.25f) < 1e-6f, "the second half of the cycle is low");
    require(rt->applyMacroLfos(lfos, 0.1, 0.0, [](const automation::MacroLfoPlayback& m) { return m.macro == 3; }) == 0 && std::abs(effectAt(*rt, 0, 1).cutoff->get() - 0.25f) < 1e-6f,
            "a macro that is left out (a Song lane plays it) is not moved");
    lfos[0].lfo.on = false;
    require(rt->applyMacroLfos(lfos, 0.1, 0.0, never) == 0, "an LFO that is off moves nothing");
    lfos[0].lfo.on = true; lfos[0].lfo.sync = true; lfos[0].lfo.division = 2;   // a quarter note
    require(rt->applyMacroLfos(lfos, 99.0, 0.25, never) == 2 && std::abs(effectAt(*rt, 0, 1).cutoff->get() - 0.75f) < 1e-6f, "a synced LFO follows the beats, not the seconds");
    // Past the ends of the range the macro is held at 0 or 1.
    lfos[0].base = 0.9f; lfos[0].lfo.depth = 1.0f;
    rt->applyMacroLfos(lfos, 99.0, 0.25, never);
    require(effectAt(*rt, 0, 1).cutoff->get() == 1.0f, "the macro stops at its top");

    std::vector<automation::MacroLfoPlayback> crashing{playback};
    crashing[0].targets = {{{broken, "broken"}, 0.0f, 1.0f}};
    rt->applyMacroLfos(crashing, 0.1, 0.0, never);
    PluginFault fault;
    require(rt->racks[1].effects[0].faulted.get() && rt->faults.pop(fault) && fault.phase == PluginPhase::automation,
            "a plugin that crashes when an LFO sets it is switched off");
    require(rt->applyMacroLfos(crashing, 0.6, 0.0, never) == 0, "and it is not called again");
    std::puts("PASS: macro LFOs move their mapped parameters without allocating");
}

// REQ-29: in the engine, a note a track plays starts the envelope that listens to it.
static void envelopeInEngine() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    PluginHost host(*engine->plugins, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].effects = {effect("first")};
    host.restore(racks, master, 48000);
    auto& first = effectAt(*engine->plugins, 0, 0);
    auto song = std::make_unique<ArrangementPlayback>();
    automation::MacroLfoPlayback playback;
    playback.track = 7; playback.macro = 0; playback.base = 0.25f; playback.envelopeSource = 0;
    playback.envelope.on = true; playback.envelope.source = 1; playback.envelope.attackMs = 1.0f; playback.envelope.sustain = 1.0f;
    playback.envelope.releaseMs = 1.0f; playback.envelope.depth = 0.5f;
    playback.targets = {{{racks[0].effects[0].instanceId, "cutoff"}, 0.0f, 1.0f}};
    song->lfos.push_back(playback);
    require(engine->arrangementMailbox.publish(*song), "the song is accepted");
    std::array<float, 512> left{}, right{};
    const auto render = [&](int blocks) {
        float* outputs[]{left.data(), right.data()};
        for (int b = 0; b < blocks; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
    };
    render(3);
    require(std::abs(first.cutoff->get() - 0.25f) < 1e-5f, "with no note the macro sits at its knob");
    engine->trackAuditions.push(36, 1.0f);
    render(3);
    require(std::abs(first.cutoff->get() - 0.75f) < 1e-5f, "a note on the track opens it");
    engine->trackAuditions.push(36, 0.0f);
    render(3);
    require(std::abs(first.cutoff->get() - 0.25f) < 1e-5f, "and letting go closes it");
    std::puts("PASS: a track's notes start its macro envelope in the engine");
}

// REQ-29: an audio-rate LFO steps every 16 samples, inside one device callback.
static void audioRateLfo() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    PluginHost host(*engine->plugins, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].effects = {effect("first")};
    host.restore(racks, master, 48000);
    auto& first = effectAt(*engine->plugins, 0, 0);
    std::array<float, 512> left{}, right{};
    const auto render = [&](int samples) {
        float* outputs[]{left.data(), right.data()};
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, samples, {});
    };
    const auto span = [&](bool fast) {
        auto song = std::make_unique<ArrangementPlayback>();
        automation::MacroLfoPlayback playback;
        playback.track = 7; playback.macro = 0; playback.base = 0.5f;
        playback.lfo.on = true; playback.lfo.shape = static_cast<int>(LfoShape::square); playback.lfo.sync = false;
        playback.lfo.rate = 500.0f; playback.lfo.depth = 0.5f; playback.lfo.fast = fast;
        playback.targets = {{{racks[0].effects[0].instanceId, "cutoff"}, 0.0f, 1.0f}};
        song->lfos.push_back(playback);
        require(engine->arrangementMailbox.publish(*song), "the song is accepted");
        for (int b = 0; b < 3; ++b) render(512);
        first.lowest = 1.0f; first.highest = 0.0f;
        render(512);
        return std::pair{first.lowest, first.highest};
    };
    const auto slow = span(false);
    require(slow.first == slow.second, "without audio rate one device block holds one value");
    const auto quick = span(true);
    require(quick.first < 0.01f && quick.second > 0.99f, "an audio-rate LFO reaches both ends inside one device block");
    render(7);
    std::puts("PASS: an audio-rate macro LFO steps inside a device block");
}

// T1-04 D41: an audio-rate LFO cuts only the device it moves into 16-sample steps. Every other device still gets the
// whole block, and the stepped device's playhead moves along with its steps.
static void audioRateLfoStepsOnlyItsDevices() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    PluginHost host(*engine->plugins, {}, factory());
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].effects = {effect("first"), effect("second")};
    racks[1].effects = {effect("first")};
    require(host.restore(racks, master, 48000).isEmpty(), "the stepping test effects load");
    auto& moved = effectAt(*engine->plugins, 0, 0);
    auto& beside = effectAt(*engine->plugins, 0, 1);
    auto& elsewhere = effectAt(*engine->plugins, 1, 0);
    auto song = std::make_unique<ArrangementPlayback>();
    automation::MacroLfoPlayback playback;
    playback.track = 7; playback.macro = 0; playback.base = 0.5f;
    playback.lfo.on = true; playback.lfo.shape = static_cast<int>(LfoShape::square); playback.lfo.sync = false;
    playback.lfo.rate = 500.0f; playback.lfo.depth = 0.5f; playback.lfo.fast = true;
    playback.targets = {{{racks[0].effects[0].instanceId, "cutoff"}, 0.0f, 1.0f}};
    song->lfos.push_back(playback);
    require(engine->arrangementMailbox.publish(*song), "the song is accepted");
    engine->playing.store(true);
    std::array<float, 512> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    const auto render = [&] { engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {}); };
    for (int b = 0; b < 3; ++b) render();
    moved.seen = beside.seen = elsewhere.seen = 0;
    render();
    require(beside.seen == 1 && beside.sizes[0] == 512, "a device beside the modulated one gets the whole block");
    require(elsewhere.seen == 1 && elsewhere.sizes[0] == 512, "a device on another track gets the whole block");
    require(moved.seen == 32, "the modulated device is stepped 32 times in a 512-sample block");
    for (std::size_t k = 0; k < 32; ++k) {
        require(moved.sizes[k] == alien::fastModulationChunk, "each step is 16 samples");
        require(std::llabs(moved.times[k] - (moved.times[0] + static_cast<juce::int64>(16 * k))) <= 1, "the playhead moves with each step");
    }
    require(moved.times[0] == beside.times[0], "and the first step starts where the block does");
    std::puts("PASS: an audio-rate macro LFO steps only the device it moves");
}

// T1-04 D41: a stepped instrument hears each note at its own sample, and the track's layers still hear the notes after
// it. A bypass moved at audio rate switches within the block.
static void steppedInstrumentAndBypass() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].instrument = instrument("lead", 601);
    racks[0].layers = {InstrumentLayer{instrument("pad", 602), 0, 127, 1.0f}};
    racks[0].effects = {effect("first")};
    require(host.restore(racks, master, 48000).isEmpty(), "the stepped instrument loads");
    auto& lead = *dynamic_cast<TestEffect*>(rt->racks[0].instrument.processor.get());
    auto& pad = *dynamic_cast<TestEffect*>(rt->racks[0].layers[0].processor.get());
    auto& fx = effectAt(*rt, 0, 0);
    automation::MacroLfoPlayback playback;
    playback.track = 0; playback.macro = 0; playback.base = 0.5f;
    playback.lfo.on = true; playback.lfo.shape = static_cast<int>(LfoShape::square); playback.lfo.sync = false;
    playback.lfo.rate = 500.0f; playback.lfo.depth = 0.5f; playback.lfo.fast = true;
    playback.targets = {{{601, "cutoff"}, 0.0f, 1.0f}, {{racks[0].effects[0].instanceId, automation::bypassParameterId}, 0.0f, 1.0f}};
    const std::vector<automation::MacroLfoPlayback> lfos{playback};
    const auto never = [](const automation::MacroLfoPlayback&) { return false; };
    const auto block = [&] {
        rt->begin(512, 120.0, false, 0.0);
        rt->useTracks(1);
        rt->beginAutomationBlock();
        rt->midi[0].addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 100);
        rt->applyMacroLfos(lfos, 0.0, 0.0, never);
        rt->stepAudioRateLfos(lfos, 0.0, 0.0, 120.0, never, nullptr, 0, nullptr, 0);
        rt->instruments(512);
        rt->effectsAndAlign(512);
    };
    block();   // the first block may grow buffers
    for (auto* device : {&lead, &pad, &fx}) device->seen = device->frames = device->heard = device->bypassed = 0;
    const auto before = allocations;
    block();
    require(allocations == before, "stepping a device does not allocate");
    require(lead.seen == 32 && lead.heard == 1 && lead.heardAt == 100, "a stepped instrument hears its note at its own sample, once");
    require(pad.seen == 1 && pad.heard == 1 && pad.heardAt == 100, "the layer, not stepped, still hears the track's note");
    require(rt->midi[0].getNumEvents() == 1, "and the track's notes are as they were");
    require(fx.seen > 0 && fx.bypassed > 0 && fx.seen + fx.bypassed == 32, "a bypass at audio rate switches between steps");
    std::puts("PASS: a stepped instrument keeps its notes in place, and a bypass switches between steps");
}

// REQ-29: a note envelope on a macro: its shape per block, the notes that start it, and what it adds to the knob.
// PARITY-34 (format 153): the Shaper adds its step to the macro, then the formula bends the sum; neither allocates.
static void macroShapersAndFormulas() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].effects = {effect("first")};
    require(host.restore(racks, master, 48000).isEmpty(), "the Shaper test effect loads");
    const auto first = racks[0].effects[0].instanceId;
    automation::MacroLfoPlayback playback;
    playback.track = 7; playback.macro = 1; playback.base = 0.5f;
    playback.shaper.on = true; playback.shaper.count = 2; playback.shaper.steps = {1.0f, -1.0f}; playback.shaper.division = 2; playback.shaper.depth = 0.25f;   // a beat a pass
    playback.targets = {{{first, "cutoff"}, 0.0f, 1.0f}};
    std::vector<automation::MacroLfoPlayback> lfos{playback};
    const auto never = [](const automation::MacroLfoPlayback&) { return false; };
    require(rt->applyMacroLfos(lfos, 0.0, 0.1, never) == 1 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.75f) < 1e-6f, "the Shaper's first step lifts the knob");
    require(rt->applyMacroLfos(lfos, 0.0, 0.6, never) == 1 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.25f) < 1e-6f, "its second step lowers it");
    lfos[0].formula.on = true; lfos[0].formula.text = "1-x"; lfos[0].formulaProgram = MacroFormula::compile("1-x");
    require(rt->applyMacroLfos(lfos, 0.0, 0.6, never) == 1 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.75f) < 1e-6f, "the formula bends what the Shaper made");
    lfos[0].shaper.on = false; lfos[0].formula.text = "x*x"; lfos[0].formulaProgram = MacroFormula::compile("x*x");
    require(rt->applyMacroLfos(lfos, 0.0, 0.6, never) == 1 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.25f) < 1e-6f, "a formula alone remaps the knob (0.5 squared)");
    lfos[0].formulaProgram = {};   // not compiled: the value is left as it was
    require(rt->applyMacroLfos(lfos, 0.0, 0.6, never) == 1 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.5f) < 1e-6f, "a formula that did not compile changes nothing");
    lfos[0].shaper.on = true; lfos[0].formula.on = true; lfos[0].formulaProgram = MacroFormula::compile("1-x");
    const auto before = allocations;   // text and programs are made above, off the audio thread; applying only reads them
    for (int i = 0; i < 8; ++i) rt->applyMacroLfos(lfos, 0.0, 0.1 + 0.3 * i, never);
    require(allocations == before, "applying the Shaper and the formula does not allocate");
}

static void macroEnvelopes() {
    {
        alien::MacroEnvelope e; e.on = true; e.source = 1; e.attackMs = 100.0f; e.decayMs = 100.0f; e.sustain = 0.5f; e.releaseMs = 100.0f;
        require(e.valid() && !alien::MacroEnvelope{true, 0}.valid() && alien::MacroEnvelope{}.valid() && alien::MacroEnvelope{}.isDefault(), "an envelope needs a track");
        alien::MacroEnvelope::State state;
        alien::NoteGate gate;
        require(e.advance(state, gate.starts, gate.held(), 0.05) == 0.0f, "no note, no level");
        gate.note(60, true);
        require(std::abs(e.advance(state, gate.starts, gate.held(), 0.05) - 0.5f) < 1e-5f, "a note starts the attack");
        require(std::abs(e.advance(state, gate.starts, gate.held(), 0.05) - 1.0f) < 1e-5f, "which reaches full level");
        require(std::abs(e.advance(state, gate.starts, gate.held(), 0.05) - 0.75f) < 1e-5f
                && std::abs(e.advance(state, gate.starts, gate.held(), 1.0) - 0.5f) < 1e-5f, "then decays to the sustain level and holds");
        gate.note(64, true);
        require(e.advance(state, gate.starts, gate.held(), 0.025) > 0.7f, "another note starts the attack again from where it is");
        gate.note(60, false);
        require(gate.held(), "one key is still down");
        gate.note(64, false);
        const float before = state.level;
        require(e.advance(state, gate.starts, gate.held(), 0.025) < before && e.advance(state, gate.starts, gate.held(), 1.0) == 0.0f, "letting every key go releases to nothing");
        gate.note(60, true); gate.note(60, false);
        require(e.advance(state, gate.starts, gate.held(), 0.02) > 0.1f, "a note shorter than a block is still heard by the envelope");
        gate.note(60, true); gate.clear();
        require(!gate.held(), "a panic lets every key go");
    }
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].effects = {effect("first")};
    require(host.restore(racks, master, 48000).isEmpty(), "the envelope test effects load");
    const auto first = racks[0].effects[0].instanceId;
    automation::MacroLfoPlayback playback;
    playback.track = 7; playback.macro = 1; playback.base = 0.25f; playback.envelopeSource = 0;
    playback.envelope.on = true; playback.envelope.source = 5; playback.envelope.depth = 0.5f;
    playback.targets = {{{first, "cutoff"}, 0.0f, 1.0f}};
    std::vector<automation::MacroLfoPlayback> lfos{playback};
    const auto never = [](const automation::MacroLfoPlayback&) { return false; };
    float levels[1] = {1.0f};
    const auto before = allocations;
    require(rt->applyMacroLfos(lfos, 0, 0, never, nullptr, 0, levels, 1) == 1 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.75f) < 1e-6f, "an envelope at full level adds its depth to the knob");
    require(allocations == before, "applying an envelope does not allocate");
    std::puts("PASS: macro note envelopes move their mapped parameters");
}

// PARITY-34 part 2: an envelope follower adds the level it follows (times its depth) to the knob's value, with or
// without an LFO; a follower that is off, one with no track, and one past the levels given move nothing.
static void macroFollowers() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].effects = {effect("first")};
    require(host.restore(racks, master, 48000).isEmpty(), "the follower test effects load");
    const auto first = racks[0].effects[0].instanceId;
    automation::MacroLfoPlayback playback;
    playback.track = 7; playback.macro = 1; playback.base = 0.25f; playback.source = 0;
    playback.follower.on = true; playback.follower.source = 5; playback.follower.depth = 0.5f;
    playback.targets = {{{first, "cutoff"}, 0.0f, 1.0f}};
    std::vector<automation::MacroLfoPlayback> lfos{playback};
    const auto never = [](const automation::MacroLfoPlayback&) { return false; };
    float levels[2] = {1.0f, 0.0f};
    const auto before = allocations;
    require(rt->applyMacroLfos(lfos, 0, 0, never, levels, 2) == 1 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.75f) < 1e-6f, "a follower at full level adds its depth to the knob");
    require(allocations == before, "applying a follower does not allocate");
    levels[0] = 0.5f;
    rt->applyMacroLfos(lfos, 0, 0, never, levels, 2);
    require(std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.5f) < 1e-6f, "half the level adds half the depth");
    lfos[0].follower.depth = -1.0f; levels[0] = 1.0f;
    rt->applyMacroLfos(lfos, 0, 0, never, levels, 2);
    require(effectAt(*rt, 0, 0).cutoff->get() == 0.0f, "a negative depth moves the macro down, stopping at 0");
    lfos[0].follower.depth = 0.5f; levels[0] = 0.0f;
    rt->applyMacroLfos(lfos, 0, 0, never, levels, 2);
    require(std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.25f) < 1e-6f, "with no level the macro rests at the knob");
    lfos[0].lfo.on = true; lfos[0].lfo.shape = static_cast<int>(LfoShape::square); lfos[0].lfo.sync = false; lfos[0].lfo.rate = 1.0f; lfos[0].lfo.depth = 0.25f; levels[0] = 1.0f;
    rt->applyMacroLfos(lfos, 0.1, 0.0, never, levels, 2);
    require(std::abs(effectAt(*rt, 0, 0).cutoff->get() - 1.0f) < 1e-6f, "an LFO and a follower on one macro add up (0.25 + 0.25 + 0.5)");
    lfos[0].lfo.on = false; lfos[0].source = -1; levels[0] = 1.0f;
    require(rt->applyMacroLfos(lfos, 0, 0, never, levels, 2) == 0 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 1.0f) < 1e-6f, "a follower whose track is gone moves nothing");
    lfos[0].source = 0; lfos[0].follower.on = false;
    require(rt->applyMacroLfos(lfos, 0, 0, never, levels, 2) == 0, "a follower that is off moves nothing");
    lfos[0].follower.on = true; levels[0] = 1.0f;
    lfos[0].follower.curve = 1.0f; lfos[0].follower.threshold = 0.0f; lfos[0].follower.depth = 1.0f; levels[0] = 0.25f; lfos[0].lfo.on = false; lfos[0].base = 0.0f;
    require(rt->applyMacroLfos(lfos, 0, 0, never, levels, 2) == 1 && std::abs(effectAt(*rt, 0, 0).cutoff->get() - 0.5f) < 1e-5f, "a follower's response curve bends the level before it moves the macro");
    lfos[0].follower.curve = 0.0f; lfos[0].follower.depth = 0.5f; lfos[0].base = 0.5f; levels[0] = 1.0f;
    require(rt->applyMacroLfos(lfos, 0, 0, never, levels, 0) == 0 && rt->applyMacroLfos(lfos, 0, 0, never) == 0, "a follower past the levels given, or with none, moves nothing");
    std::puts("PASS: macro envelope followers move their mapped parameters without allocating");
}

// Through the engine and the controller: a macro lane published with the Song sweeps its mapped parameter while the
// song plays, and a new mapping is published with the lane.
static void macroEngine() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    ProjectController c(*engine);
    c.pushDocumentToEngine();
    command::CommandEngine commands(c);
    require(commands.execute(command::InsertDevice{RackStage::track, 0, 0, effect("swept")}).changed, "a device on track 1");
    const auto instance = c.document().tracks[0].plugins.effects[0].instanceId;
    PluginHost host(*engine->plugins, {}, factory());
    std::vector<PluginRackState> racks{c.document().tracks[0].plugins};
    require(host.restore(racks, c.document().masterPlugins, 48000).isEmpty() && racks[0].effects[0].instanceId == instance,
            "the engine loads the device with the document's identity");
    auto& swept = effectAt(*engine->plugins, 0, 0);
    require(commands.execute(command::SetSongLength{1}).ok, "a one-bar song");
    const auto lane = automation_edit::macroLaneRef(RackStage::track, 0, 0);
    require(commands.execute(command::AddAutomationPoint{lane, 0, 0.0f, automation::Curve::linear}).changed
            && commands.execute(command::AddAutomationPoint{lane, timeline::ticksPerBar, 1.0f, automation::Curve::linear}).changed, "draw the macro lane");
    require(commands.execute(command::MapRackMacro{RackStage::track, 0, 0, instance, "cutoff", 0.0, 0.5}).changed, "map the macro after drawing it");
    std::array<float, 512> left{}, right{};
    const auto render = [&](int blocks) {
        float* outputs[]{left.data(), right.data()};
        for (int b = 0; b < blocks; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
    };
    engine->patternMode.store(2);
    render(2);
    require(swept.cutoff->get() == 0.5f, "stopped, the parameter keeps its own value");
    engine->playing.store(true);
    const double barSeconds = 4.0 * 60.0 / engine->bpm.load();
    const int quarter = static_cast<int>(barSeconds * 48000.0 / 4.0 / 512.0);
    render(quarter);
    const float expected = 0.5f * static_cast<float>(quarter * 512) / static_cast<float>(barSeconds * 48000.0);
    require(expected > 0.1f && std::abs(swept.cutoff->get() - expected) < 0.03f,
            "the mapping is published with the lane: it sweeps the parameter across the mapped range while the song plays");
    engine->playing.store(false);
    std::puts("PASS: a Song macro lane sweeps its mapped parameter while the song plays");
}

// Instrument racks part 2 (T2-02): the host loads a track's layers into slots of their own, with their keys and level;
// automation and the editor's choices find a layer's parameters by identity; master racks never load layers.
static void layerHost() {
    auto rt = std::make_unique<PluginRuntime>();
    rt->prepare(48000);
    PluginHost host(*rt, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].instrument = instrument("lead", 501);
    racks[0].layers = {InstrumentLayer{instrument("pad", 502), 48, 72, 0.5f}};
    master.layers = {InstrumentLayer{instrument("stray", 503), 0, 127, 1.0f}};
    require(host.restore(racks, master, 48000).isEmpty(), "an instrument and a layer load");
    auto& rack = rt->racks[0];
    require(rack.layerCount == 1 && rack.layers[0].processor != nullptr && rack.layers[0].instanceId == 502
            && rack.layerSettings[0].lowKey == 48 && rack.layerSettings[0].highKey == 72 && rack.layerSettings[0].gain == 0.5f,
            "the layer loads into its own slot with its keys and level");
    require(rt->racks[PluginRuntime::masterIndex].layerCount == 0 && rt->racks[PluginRuntime::masterIndex].layers[0].processor == nullptr,
            "the master never loads layers");
    std::vector<automation::ParameterLane> lanes{ramp(502, "cutoff", 1000)};
    const auto before = allocations;
    require(rt->applyParameterAutomation(lanes, 250.0) == 1 && allocations == before, "a layer's parameter is automated without allocating");
    auto& pad = *dynamic_cast<TestEffect*>(rack.layers[0].processor.get());
    require(std::abs(pad.cutoff->get() - 0.25f) < 1e-6f, "the lane drives the layer's parameter, found by identity");
    const auto choices = host.parameterChoices(0);
    require(std::any_of(choices.begin(), choices.end(), [](const auto& c) { return c.target.instance == 502 && c.plugin.startsWith("Layer 1: "); }),
            "the automation editor offers the layer's parameters, named as the layer");
    std::vector<PluginRackState> saved = racks; PluginRackState savedMaster;
    host.snapshot(saved, savedMaster);
    require(saved[0].layers.size() == 1 && saved[0].layers[0].instrument.instanceId == 502 && saved[0].layers[0].lowKey == 48,
            "a snapshot keeps the layer, its identity and its keys");
    // Part 3: a layer's own FX load into slots of their own and are automated by identity.
    racks[0].layers[0].effects = {effect("layer fx")};
    const auto layerFx = racks[0].layers[0].effects[0].instanceId;
    require(host.restore(racks, master, 48000).isEmpty() && rack.layerEffectCount[0] == 1 && rack.layerEffects[0][0].processor != nullptr
            && rack.layerEffects[0][0].instanceId == layerFx, "a layer's FX load into the layer's own chain");
    std::vector<automation::ParameterLane> fxLanes{ramp(layerFx, "cutoff", 1000)};
    require(rt->applyParameterAutomation(fxLanes, 750.0) == 1, "a layer FX's parameter is automated");
    auto& fxProcessor = *dynamic_cast<TestEffect*>(rack.layerEffects[0][0].processor.get());
    require(std::abs(fxProcessor.cutoff->get() - 0.75f) < 1e-6f, "by its identity");
    const auto fxChoices = host.parameterChoices(0);
    require(std::any_of(fxChoices.begin(), fxChoices.end(), [&](const auto& c) { return c.target.instance == layerFx && c.plugin.startsWith("Layer 1 FX 1: "); }),
            "the editor offers the layer FX's parameters, named as that layer's FX");
    saved = racks; host.snapshot(saved, savedMaster);
    require(saved[0].layers[0].effects.size() == 1 && saved[0].layers[0].effects[0].instanceId == layerFx, "a snapshot keeps the layer's FX");
    racks[0].layers.clear();
    host.restore(racks, master, 48000);
    require(rack.layerCount == 0 && rack.layers[0].processor == nullptr && rack.layerEffects[0][0].processor == nullptr && rt->parameterBindings.size() == 2,
            "a removed layer is unloaded with its FX and their parameters are no longer bound");
    std::puts("PASS: the host loads, automates and snapshots instrument layers");
}

// P0 WS-5: a plugin parameter's lane records what the person sets in the plugin's own window while they hold the
// control (its change gesture). The lane's playback and a value set outside a gesture are not moves; while the lane is
// written the engine leaves the parameter to the person; letting go in Touch commits the pass as one Undo step.
static void pluginRecording() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    ProjectController c(*engine);
    c.pushDocumentToEngine();
    command::CommandEngine commands(c);
    require(commands.execute(command::InsertDevice{RackStage::track, 0, 0, effect("recorded")}).changed, "a device on track 1");
    const auto instance = c.document().tracks[0].plugins.effects[0].instanceId;
    PluginHost host(*engine->plugins, {}, factory());
    std::vector<PluginRackState> racks{c.document().tracks[0].plugins};
    require(host.restore(racks, c.document().masterPlugins, 48000).isEmpty(), "the engine loads the device");
    auto& knob = *effectAt(*engine->plugins, 0, 0).cutoff;
    require(commands.execute(command::SetSongLength{1}).ok, "a one-bar song");
    automation_edit::LaneRef lane; lane.plugin = {instance, "cutoff"};
    require(commands.execute(command::AddAutomationPoint{lane, 0, 0.0f, automation::Curve::linear}).changed
            && commands.execute(command::AddAutomationPoint{lane, timeline::ticksPerBar, 1.0f, automation::Curve::linear}).changed, "draw the lane");
    require(commands.execute(command::SetAutomationMode{lane, automation::WriteMode::touch}).changed, "arm it in Touch");
    require(host.parameterTouch(lane.plugin).has_value() && !host.parameterTouch({instance, "missing"}) && !host.parameterTouch({instance + 999, "cutoff"}),
            "the host answers for a loaded parameter only");

    AutomationWriter writer;
    const AutomationWriter::PluginTouches touches = [&](const automation::ParameterTarget& t) { return host.parameterTouch(t); };
    const auto play = [&](std::int64_t tick, double ms) {
        const int committed = writer.update(c, {true, tick}, ms, touches);
        engine->setParametersWriting(writer.pluginsWriting());
        return committed;
    };
    std::array<float, 512> left{}, right{};
    const auto render = [&](int blocks) {
        float* outputs[]{left.data(), right.data()};
        for (int b = 0; b < blocks; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
    };
    engine->patternMode.store(2);
    engine->playing.store(true);
    render(8);
    require(knob.get() > 0.0f, "the lane plays");
    require(play(0, 0) == 0 && writer.pluginsWriting().empty(), "the lane's own playback is not a move");
    knob.setValueNotifyingHost(0.3f);
    require(play(240, 50) == 0 && writer.pluginsWriting().empty(), "a value set outside a gesture is not a move");
    knob.beginChangeGesture();
    knob.setValueNotifyingHost(0.9f);
    require(play(480, 100) == 0 && writer.pluginsWriting() == std::vector<automation::ParameterTarget>{lane.plugin},
            "grabbing the control in the plugin's window starts the pass");
    require(engine->parameterLaneWriting(lane.plugin) && !engine->parameterLaneWriting({instance, "mix"}) && !engine->parameterLaneWriting({instance + 1, "cutoff"}),
            "the engine knows exactly which plugin lane is written");
    const auto before = allocations;
    render(4);
    require(allocations == before && knob.get() == 0.9f, "while it is written the engine leaves the parameter to the person, without allocating");
    knob.setValueNotifyingHost(0.6f);
    require(play(960, 150) == 0, "the move is heard");
    knob.endChangeGesture();
    require(play(1440, 200) == 1 && c.undoLabel() == "Record automation" && writer.pluginsWriting().empty(), "letting go in Touch commits the pass");
    const auto points = [&] {
        for (const auto& l : c.timeline().parameterLanes) if (l.target == lane.plugin) return l.points;
        return std::vector<automation::Point>{};
    };
    {
        const auto written = points();
        const std::vector<std::pair<std::int64_t, float>> expected{{0, 0.0f}, {240, 0.3f}, {480, 0.9f}, {960, 0.6f}, {timeline::ticksPerBar, 1.0f}};
        bool same = written.size() == expected.size();
        for (std::size_t i = 0; same && i < written.size(); ++i) same = written[i].tick == expected[i].first && std::abs(written[i].value - expected[i].second) < 1e-5f;
        require(same, "the pass starts from the value before the grab and keeps the lane outside it");
    }
    engine->setParametersWriting(writer.pluginsWriting());
    require(!engine->parameterLaneWriting(lane.plugin), "the engine plays the lane again");
    require(c.undo() && points().size() == 2, "one Undo removes the pass");
    require(commands.execute(command::SetAutomationMode{lane, automation::WriteMode::read}).changed, "set back to Off");
    knob.beginChangeGesture(); knob.setValueNotifyingHost(0.2f); knob.endChangeGesture();
    require(play(1600, 300) == 0 && writer.pluginsWriting().empty() && writer.update(c, {false, -1}, 350, touches) == 0, "a lane set back to Off records nothing");
    engine->playing.store(false);
    std::puts("PASS: a plugin parameter's lane records the plugin's own window by its gestures");
}

// PARITY-09: a track's MIDI effect numbers are offered as lanes, drawn in whole steps, and follow their effect.
static void midiFxEditor() {
    ToneEngine engine;
    ProjectController c(engine);
    c.pushDocumentToEngine();
    midifx::ChainSettings chain;
    require(chain.add(midifx::Device::make(midifx::Kind::chord)) && chain.add(midifx::Device::make(midifx::Kind::pitch)), "editor test chain");
    require(c.setTrackMidiFx(0, chain), "the track has a chain");
    TrackAutomationEditor editor(c);
    editor.setSize(900, 180);
    editor.refresh();
    juce::ComboBox* parameter = nullptr; juce::ComboBox* mode = nullptr;
    for (auto* child : editor.getChildren()) {
        if (child->getName() == "Automation parameter") parameter = dynamic_cast<juce::ComboBox*>(child);
        if (child->getName() == "Automation mode") mode = dynamic_cast<juce::ComboBox*>(child);
    }
    require(parameter != nullptr && mode != nullptr, "the editor's controls");
    juce::StringArray menus;
    for (juce::PopupMenu::MenuItemIterator it(*parameter->getRootMenu()); it.next();) if (it.getItem().subMenu) menus.add(it.getItem().text);
    require(menus.contains("MIDI effects"), "the track offers its MIDI effects");
    require(parameter->indexOfItemId(TrackAutomationEditor::fxBase + 6) >= 0
            && parameter->getItemText(parameter->indexOfItemId(TrackAutomationEditor::fxBase + 6)) == "2. Pitch: Semitones"
            && parameter->indexOfItemId(TrackAutomationEditor::fxBase + 7) < 0, "a chord has six numbers and Pitch one, named by their place in the chain");
    parameter->setSelectedId(TrackAutomationEditor::fxBase + 6, juce::sendNotificationSync);
    require(!mode->isEnabled(), "a MIDI effect lane is drawn, not recorded");
    editor.mouseDown(mouse(editor, {450, 42}));
    editor.mouseUp(mouse(editor, {450, 42}));
    const auto& lanes = c.timeline().midiFxLanes;
    require(lanes.size() == 1 && lanes[0].track == 0 && lanes[0].device == chain.devices[1].id && lanes[0].param == 0
            && lanes[0].points.size() == 1 && lanes[0].points[0].value == 1.0f && c.timeline().automationLanes.empty(),
            "drawing at the top makes a MIDI effect lane at the number's maximum");
    editor.mouseDown(mouse(editor, {450, 107}));
    editor.mouseUp(mouse(editor, {450, 107}));
    require(lanes[0].points.size() == 1 && lanes[0].points[0].value == 0.5f, "a point lands on a whole step: halfway is zero semitones");
    editor.refresh();
    require(parameter->getSelectedId() == TrackAutomationEditor::fxBase + 6, "the number stays chosen across a refresh");
    // The effect is taken out: its lane goes, and the chooser falls back to a track lane.
    auto without = chain;
    require(without.remove(1) && c.setTrackMidiFx(0, without) && c.timeline().midiFxLanes.empty(), "removing the effect drops its lane");
    editor.refresh();
    require(parameter->getSelectedId() == 1, "the chooser falls back to Volume");
}


// Automation must follow delay compensation: what runs behind a latent plugin reads its lane that much later. Each case
// plays one Song with and without an Alien Saturator (40 samples late at 48 kHz), in 40-sample blocks.
namespace latency_timing {
static int failures = 0;
constexpr int block = 40, late = 40, step = 4000;   // the lanes change at sample `step`, tick 160 at 120 bpm
constexpr std::int64_t stepTick = 160;

static PluginState saturator() {
    return PluginState(stock::describe(stock::catalog[6]).createXml()->toString(), {});
}
static PluginFactory laggingFactory() {
    return [](const juce::PluginDescription& d, double, int, juce::String&) -> std::unique_ptr<juce::AudioProcessor> {
        auto plugin = std::make_unique<TestEffect>(false);
        if (d.fileOrIdentifier == "lagging") plugin->setLatencySamples(late);
        return plugin;
    };
}

struct Rig {
    std::unique_ptr<ToneEngine> engine = std::make_unique<ToneEngine>();
    std::unique_ptr<PluginHost> host;
    std::vector<PluginRackState> racks{2};
    PluginRackState master;
    std::unique_ptr<ArrangementPlayback> song = std::make_unique<ArrangementPlayback>();
    Rig() {
        engine->prepare(48000);
        host = std::make_unique<PluginHost>(*engine->plugins, juce::File{}, laggingFactory());
        song->timeline.setLengthBars(2);
        require(song->timeline.placeBars(0, 0, 0, 1), "a region plays");
        PianoRollPattern note;
        require(note.add(60, 0, note.loopSteps, 0.8f) != 0, "a held note");
        song->clips[0][0].pattern = note;
    }
    ReturnRacks returns{};
    BusRacks buses{};
    std::vector<PluginState> channels;
    void load() {
        require(host->restore(racks, master, returns, buses, 48000).isEmpty(), "the plugins load");
        if (!channels.empty()) require(host->restoreRackChannels(channels, 48000).isEmpty(), "the rack instruments load");
    }
    void start() {
        require(engine->arrangementMailbox.publish(*song), "the song is accepted");
        engine->patternMode.store(2);
        engine->playing.store(true);
    }
    void render(std::array<float, block>& left) {
        std::array<float, block> right{};
        float* outputs[]{left.data(), right.data()};
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, block, {});
    }
};

static std::vector<automation::Point> drop() { return {{0, 1.0f, automation::Curve::hold}, {stepTick, 0.25f, automation::Curve::hold}}; }

// The whole output with a latent plugin elsewhere is the output without it, 40 samples later.
template <class Setup>
static void shiftsAsOne(const char* name, int samples, Setup&& setup) {
    const auto run = [&](bool latent) {
        Rig rig;
        setup(rig);
        if (latent) rig.racks[1].effects = {saturator()};
        rig.load();
        rig.start();
        std::vector<float> out;
        std::array<float, block> left{};
        while (static_cast<int>(out.size()) < samples + late) { rig.render(left); out.insert(out.end(), left.begin(), left.end()); }
        return out;
    };
    const auto plain = run(false), latent = run(true);
    float loudest = 0.0f, worst = 0.0f; int at = -1;
    for (int n = 0; n < samples; ++n) {
        loudest = std::max(loudest, std::abs(plain[static_cast<std::size_t>(n)]));
        const float difference = std::abs(latent[static_cast<std::size_t>(n + late)] - plain[static_cast<std::size_t>(n)]);
        if (difference > 1e-6f && at < 0) at = n;
        worst = std::max(worst, difference);
    }
    require(loudest > 0.01f, "the Song is heard");
    if (at >= 0) std::cerr << name << ": differs by " << worst << " from sample " << at << '\n';
    std::printf("%s %s\n", at < 0 ? "ok  " : "EARLY", name);
    if (at >= 0) ++failures;
}

// The first block in which the probe's cutoff has taken the lane's second value.
template <class Setup>
static void probeFlips(const char* name, int expected, int rack, int slot, Setup&& setup) {
    Rig rig;
    setup(rig);
    rig.load();
    auto& plugin = effectAt(*rig.engine->plugins, rack, slot);
    const auto& state = rack == PluginRuntime::masterIndex ? rig.master : rack == PluginRuntime::returnIndex(0) ? rig.returns[0]
        : rack == PluginRuntime::busIndex(0) ? rig.buses[0] : rig.racks[static_cast<std::size_t>(rack)];
    const automation::ParameterTarget target{state.effects[static_cast<std::size_t>(slot)].instanceId, "cutoff"};
    rig.song->timeline.parameterLanes.push_back({target, true, {{0, 0.0f, automation::Curve::hold}, {stepTick, 1.0f, automation::Curve::hold}}});
    rig.start();
    std::array<float, block> left{};
    int flipped = -1;
    for (int b = 0; b < step / block + 8 && flipped < 0; ++b) { rig.render(left); if (plugin.cutoff->get() == 1.0f) flipped = b; }
    std::printf("%s %s: block %d, expected %d\n", flipped == expected ? "ok  " : "EARLY", name, flipped, expected);
    if (flipped != expected) ++failures;
}

// The same for a parameter of the first layer's own FX `effectIndex`.
template <class Setup>
static void layerProbeFlips(const char* name, int expected, int effectIndex, Setup&& setup) {
    Rig rig;
    setup(rig);
    rig.load();
    auto& slot = rig.engine->plugins->racks[0].layerEffects[0][static_cast<std::size_t>(effectIndex)];
    auto& plugin = *dynamic_cast<TestEffect*>(slot.processor.get());
    rig.song->timeline.parameterLanes.push_back({{slot.instanceId, "cutoff"}, true, {{0, 0.0f, automation::Curve::hold}, {stepTick, 1.0f, automation::Curve::hold}}});
    rig.start();
    std::array<float, block> left{};
    int flipped = -1;
    for (int b = 0; b < step / block + 8 && flipped < 0; ++b) { rig.render(left); if (plugin.cutoff->get() == 1.0f) flipped = b; }
    std::printf("%s %s: block %d, expected %d\n", flipped == expected ? "ok  " : "EARLY", name, flipped, expected);
    if (flipped != expected) ++failures;
}
}

static void latencyTiming() {
    using namespace latency_timing;
    using automation::MixStage;
    using automation::Parameter;
    // Audio: mixer lanes.
    shiftsAsOne("master volume", 8000, [](Rig& rig) { rig.song->timeline.mixLanes.push_back({MixStage::master, 0, Parameter::volume, true, drop()}); });
    shiftsAsOne("bus volume", 8000, [](Rig& rig) {
        rig.engine->buses[0].active.store(true); rig.engine->tracks[0].output.store(0);
        rig.song->timeline.mixLanes.push_back({MixStage::bus, 0, Parameter::volume, true, drop()});
    });
    shiftsAsOne("return volume", 8000, [](Rig& rig) {
        rig.engine->tracks[0].send[0].store(1.0f);
        rig.song->timeline.mixLanes.push_back({MixStage::returnTrack, 0, Parameter::volume, true, drop()});
    });
    shiftsAsOne("track volume", 8000, [](Rig& rig) { rig.song->timeline.automationLanes.push_back({0, Parameter::volume, true, drop()}); });
    // One bar loop: just after the wrap the faders still play the end of the bar.
    shiftsAsOne("track volume across a loop wrap", 100000, [](Rig& rig) {
        auto& tl = rig.song->timeline;
        tl.loopEnabled = true; tl.loopStart = 0; tl.loopEnd = timeline::ticksPerBar;
        tl.automationLanes.push_back({0, Parameter::volume, true,
            {{0, 1.0f, automation::Curve::hold}, {timeline::ticksPerBar / 2, 0.25f, automation::Curve::hold}}});
    });
    // Parameters: the block in which the probe's cutoff changes. 100 is on time, 101 is behind the latency.
    const int now = step / block, after = now + late / block;
    probeFlips("first FX, nothing latent", now, 0, 0, [](Rig& rig) { rig.racks[0].effects = {effect("probe")}; });
    probeFlips("first FX, latency on another track", now, 0, 0, [](Rig& rig) {
        rig.racks[0].effects = {effect("probe")}; rig.racks[1].effects = {saturator()}; });
    probeFlips("track FX after a latent FX", after, 0, 1, [](Rig& rig) { rig.racks[0].effects = {saturator(), effect("probe")}; });
    probeFlips("post-fader FX behind another track's latency", after, 0, 0, [](Rig& rig) {
        rig.racks[0].effects = {effect("probe")}; rig.racks[0].postFader = 1; rig.racks[1].effects = {saturator()}; });
    probeFlips("master FX", after, PluginRuntime::masterIndex, 0, [](Rig& rig) {
        rig.master.effects = {effect("probe")}; rig.racks[1].effects = {saturator()}; });
    probeFlips("bus FX", after, PluginRuntime::busIndex(0), 0, [](Rig& rig) {
        rig.engine->buses[0].active.store(true); rig.buses[0].effects = {effect("probe")}; rig.racks[1].effects = {saturator()}; });
    probeFlips("return FX", after, PluginRuntime::returnIndex(0), 0, [](Rig& rig) {
        rig.returns[0].effects = {effect("probe")}; rig.racks[1].effects = {saturator()}; });
    probeFlips("track FX behind a latent rack instrument", after, 0, 0, [](Rig& rig) {
        rig.racks[0].effects = {effect("probe")}; rig.channels = {instrument("lagging", 501)}; });
    // A layer's own FX hear the layer's instrument and the layer's earlier FX, so they wait for those.
    const auto layered = [](Rig& rig, const char* keys, std::vector<PluginState> effects) {
        InstrumentLayer layer{instrument(keys, 502), 0, 127, 1.0f};
        layer.effects = std::move(effects);
        rig.racks[0].layers = {std::move(layer)};
    };
    layerProbeFlips("layer FX, nothing latent", now, 0, [&](Rig& rig) { layered(rig, "pad", {effect("probe")}); });
    layerProbeFlips("layer FX after a latent FX in the layer", after, 1, [&](Rig& rig) { layered(rig, "pad", {saturator(), effect("probe")}); });
    layerProbeFlips("layer FX behind a latent layer instrument", after, 0, [&](Rig& rig) { layered(rig, "lagging", {effect("probe")}); });
    // A macro lane reaches the same FX, so it has to wait the same time.
    {
        Rig rig;
        rig.racks[0].effects = {saturator(), effect("probe")};
        rig.load();
        auto& plugin = effectAt(*rig.engine->plugins, 0, 1);
        automation::MacroPlayback macro;
        macro.lane = {0, 0, true, {}};
        macro.lane.put({0, 0.0f, automation::Curve::hold});
        macro.lane.put({stepTick, 1.0f, automation::Curve::hold});
        macro.targets = {{{rig.racks[0].effects[1].instanceId, "cutoff"}, 0.0f, 1.0f}};
        rig.song->macros.push_back(macro);
        rig.start();
        std::array<float, latency_timing::block> left{};
        int flipped = -1;
        for (int b = 0; b < now + 8 && flipped < 0; ++b) { rig.render(left); if (plugin.cutoff->get() == 1.0f) flipped = b; }
        std::printf("%s macro lane after a latent FX: block %d, expected %d\n", flipped == after ? "ok  " : "EARLY", flipped, after);
        if (flipped != after) ++failures;
    }
    // Instruments hear their notes at the song's position, so their lanes do not wait.
    {
        Rig rig;
        rig.channels = {instrument("keys", 501)};
        rig.racks[1].effects = {saturator()};
        rig.load();
        auto& plugin = channelAt(*rig.engine->plugins, 0);
        rig.song->timeline.parameterLanes.push_back({{501, "cutoff"}, true, {{0, 0.0f, automation::Curve::hold}, {stepTick, 1.0f, automation::Curve::hold}}});
        rig.start();
        std::array<float, latency_timing::block> left{};
        int flipped = -1;
        for (int b = 0; b < now + 8 && flipped < 0; ++b) { rig.render(left); if (plugin.cutoff->get() == 1.0f) flipped = b; }
        require(flipped == now, "an instrument's lane is read where its notes are");
    }
}

// PLUG-01: a plug-in is told that the Song loops, where the loop lies and that the app is recording.
static void transportLoopAndRecording() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    PluginHost host(*engine->plugins, {}, factory());
    std::vector<PluginRackState> racks(1); PluginRackState master;
    racks[0].effects = {effect("first")};
    require(host.restore(racks, master, 48000).isEmpty(), "the test effect loads");
    auto& plugin = effectAt(*engine->plugins, 0, 0);
    constexpr auto beat = timeline::ticksPerBeat;
    auto song = std::make_unique<ArrangementPlayback>();
    song->timeline.loopEnabled = true; song->timeline.loopStart = beat; song->timeline.loopEnd = 2 * beat;
    require(engine->arrangementMailbox.publish(*song), "the song is accepted");
    engine->patternMode.store(2);
    engine->bpm.store(120.0f);
    std::array<float, 512> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    // 500 samples a callback: 48 of them are exactly one beat at 120 bpm.
    const auto render = [&](int blocks = 1) {
        for (int b = 0; b < blocks; ++b) engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 500, {});
    };
    const auto closeTo = [](double a, double b) { return std::abs(a - b) < 0.01; };
    const auto loops = [&] {
        const auto points = plugin.told.getLoopPoints();
        return points && closeTo(points->ppqStart, 1.0) && closeTo(points->ppqEnd, 2.0);
    };
    render(2);
    require(plugin.told.getIsLooping() && loops(), "a stopped Song reports its loop");
    require(!plugin.told.getIsRecording(), "and is not recording");
    engine->playing.store(true);
    render();
    require(plugin.told.getIsPlaying() && plugin.told.getIsLooping() && loops(), "the first block of playback reports the loop");
    render(95);   // blocks 2 to 96 end exactly on the loop's end
    render();
    const auto wrapped = plugin.told.getPpqPosition();
    require(wrapped && closeTo(*wrapped, 1.0), "the block where the loop wraps starts at the loop's start, not its end");
    require(plugin.told.getTimeInSamples().orFallback(-1) >= 23999 && plugin.told.getTimeInSamples().orFallback(-1) <= 24001, "in samples too");

    engine->playing.store(false);
    render();
    engine->recording.songMidi.store(true);
    engine->recording.targetTrack.store(0);
    engine->recording.targetScene.store(0);
    engine->recording.countInBars.store(1);
    engine->recording.startRequested.store(true);
    render();
    require(engine->recording.phase.load() == RecordControls::countIn && !plugin.told.getIsRecording(), "a count-in is not recording yet");
    render(200);   // one bar at 120 bpm is 192 blocks
    require(plugin.told.getIsPlaying() && plugin.told.getIsRecording(), "recording is reported");
    engine->recording.stopRequested.store(true);
    render();
    require(!plugin.told.getIsRecording(), "and its end");

    auto off = std::make_unique<ArrangementPlayback>();
    off->timeline.loopStart = beat; off->timeline.loopEnd = 2 * beat;
    require(engine->arrangementMailbox.publish(*off), "the edited song is accepted");
    render(2);
    require(!plugin.told.getIsLooping() && !plugin.told.getLoopPoints(), "a loop switched off is gone");

    require(engine->arrangementMailbox.publish(*song), "the looping song is accepted again");
    engine->patternMode.store(1);
    render(2);
    require(!plugin.told.getIsLooping() && !plugin.told.getLoopPoints(), "the Song's loop is not the Session's");
    std::puts("PASS: plug-ins are told the loop and the recording state");
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    midiFxEditor();
    transportLoopAndRecording();
    lookups();
    selfReports();
    runtime();
    macros();
    macroLanes();
    macroLfos();
    macroFollowers(); macroEnvelopes(); envelopeInEngine(); audioRateLfo(); audioRateLfoStepsOnlyItsDevices(); steppedInstrumentAndBypass(); macroShapersAndFormulas();
    macroEngine();
    engine();
    rackAndMaster();
    bypassLane();
    latencyTiming();
    require(latency_timing::failures == 0, "automation follows delay compensation");
    editor();
    layerHost();
    pluginRecording();
    return 0;
}
