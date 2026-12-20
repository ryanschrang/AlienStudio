#include "ToneEngine.h"
#include "PluginHost.h"
#include <iostream>
#include <vector>
#include <cstdlib>
#include <algorithm>
#include <functional>

static thread_local std::size_t allocations{};
void* operator new(std::size_t n){++allocations;if(auto* p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);} void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}void operator delete[](void* p,std::size_t) noexcept{std::free(p);}
static void require(bool b,const char* message){if(!b){std::cerr<<message<<'\n';std::exit(1);}}
class TestProcessor final : public juce::AudioProcessor {
public:
    explicit TestProcessor(bool instrument=false,float gain=1,int latency=0)
        : juce::AudioProcessor(BusesProperties().withInput("In",juce::AudioChannelSet::stereo(),!instrument).withOutput("Out",juce::AudioChannelSet::stereo(),true)),synth(instrument),factor(gain),delay(latency){setLatencySamples(latency);}
    void prepareToPlay(double,int) override{position=0;ring.fill(0);active=false;}
    void releaseResources() override{}
    void processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer& midi) override {
        auto it=midi.begin();const auto end=midi.end();
        for(int i=0;i<b.getNumSamples();++i){
            while(it!=end && (*it).samplePosition<=i){
                const auto msg=(*it).getMessage(); const int channel=msg.getChannel();
                if(msg.isController()) {
                    lastController=msg.getControllerNumber(); controlChannel=channel;
                    if(lastController==64) {
                        sustain[channel]=msg.getControllerValue()>=64;
                        if(!sustain[channel] && !held && noteChannel==channel) active=false;
                    }
                }
                if(msg.isPitchWheel()) {lastWheel=msg.getPitchWheelValue();controlChannel=channel;}
                if(msg.isNoteOn()) {active=held=true;noteChannel=channel;}
                else if(msg.isAllSoundOff() || msg.isAllNotesOff()) {if(noteChannel==channel) active=held=false;}
                else if(msg.isNoteOff() && noteChannel==channel) {held=false;if(!sustain[channel])active=false;}
                ++it;
            }
            for(int c=0;c<b.getNumChannels();++c)b.setSample(c,i,(synth?(active?0.2f:0.0f):b.getSample(c,i))*factor);
            if(delay){const auto value=b.getSample(0,i);const auto out=ring[position];ring[position]=value;position=(position+1)%delay;b.setSample(0,i,out);b.setSample(1,i,out);}
        }
        auto info=getPlayHead()?getPlayHead()->getPosition():juce::Optional<juce::AudioPlayHead::PositionInfo>{};
        sawTempo=info && info->getBpm() && *info->getBpm()==120;
    }
    const juce::String getName() const override{return "Original test processor";}
    bool acceptsMidi() const override{return synth;} bool producesMidi() const override{return false;}
    double getTailLengthSeconds() const override{return 0;}
    int getNumPrograms() override{return 1;}int getCurrentProgram() override{return 0;}void setCurrentProgram(int) override{}
    const juce::String getProgramName(int) override{return {}; }void changeProgramName(int,const juce::String&) override{}
    bool hasEditor() const override{return false;}juce::AudioProcessorEditor* createEditor() override{return nullptr;}
    void getStateInformation(juce::MemoryBlock& data) override{data.append(&factor,sizeof(factor));}
    void setStateInformation(const void* data,int n) override{if(n==sizeof(factor))std::memcpy(&factor,data,n);}
    std::array<bool,17> sustain{}; bool held{},synth{},active{},sawTempo{};float factor;int delay{},position{},noteChannel{},controlChannel{},lastController{-1},lastWheel{};std::array<float,16> ring{};
};
class PresetProgramProcessor final : public juce::AudioProcessor {
public:
    explicit PresetProgramProcessor(bool fail = false)
        : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo(), true)
            .withOutput("Out", juce::AudioChannelSet::stereo(), true)), fail(fail) {}
    const juce::String getName() const override { return "Preset programs"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 3; }
    int getCurrentProgram() override { return current; }
    void setCurrentProgram(int program) override { current = program; if (fail) throw std::runtime_error("program failed after changing state"); }
    const juce::String getProgramName(int) override { return "Program"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& data) override { data.append(&current, sizeof(current)); }
    void setStateInformation(const void* data, int size) override { if (size == sizeof(current)) std::memcpy(&current, data, size); }
    int current{}; bool fail{};
};
static void presetPreparationChecks() {
    juce::PluginDescription description;
    description.name = "Programs"; description.pluginFormatName = "VST3";
    alien::PluginState source{description.createXml()->toString(), {}};
    alien::plugin_presets::Preset preset; preset.program = 2;
    const alien::PluginFactory factory = [](const auto&, double, int, auto&) { return std::make_unique<PresetProgramProcessor>(); };
    juce::String output;
    require(alien::preparePluginPreset(source, false, preset, 48000, output, factory).isEmpty(), "prepare program state");
    juce::MemoryBlock decoded; int program = -1;
    require(decoded.fromBase64Encoding(output) && decoded.getSize() == sizeof(program), "program produces saved state");
    std::memcpy(&program, decoded.getData(), sizeof(program));
    require(program == 2, "prepared state contains selected program");
    preset.program = 3;
    require(alien::preparePluginPreset(source, false, preset, 48000, output, factory).contains("no longer")
        && output.isEmpty(), "missing program clears prepared output");
    preset.program = 1;
    const alien::PluginFactory broken = [](const auto&, double, int, auto&) { return std::make_unique<PresetProgramProcessor>(true); };
    const auto parked = alien::PluginRuntime::quarantinedCount();
    require(alien::preparePluginPreset(source, false, preset, 48000, output, broken).contains("failed while preparing")
        && output.isEmpty() && alien::PluginRuntime::quarantinedCount() == parked + 1,
        "partial program mutation is contained in quarantined trial instance");
}
// T1-09: plugins whose buses are not plain stereo, as the check tool found on Windows (Blue Cat's mono effects, BFD
// Player's instrument with a sidechain input it cannot switch off and 32 outputs). `accepts` says which layouts the
// plugin takes; it scales its input by `gain` (an effect) or plays a constant 0.25 (an instrument).
class BusTestProcessor final : public juce::AudioProcessor {
public:
    using Accepts = std::function<bool(const BusesLayout&)>;
    using Buses = juce::AudioProcessor::BusesProperties;
    BusTestProcessor(BusesProperties buses, Accepts acceptsLayout, bool instrument, float gain = 2)
        : juce::AudioProcessor(std::move(buses)), accepts(std::move(acceptsLayout)), synth(instrument), factor(gain) {}
    bool isBusesLayoutSupported(const BusesLayout& layout) const override { return accepts(layout); }
    void prepareToPlay(double,int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override {
        const int channels = std::max(getTotalNumInputChannels(), getTotalNumOutputChannels());
        for (int c = 0; c < std::min(channels, b.getNumChannels()); ++c)
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample(c, i, synth ? (distinct ? (i == pulseAt ? 0.25f * (c + 1) : 0.0f) : 0.25f) : b.getSample(c, i) * factor);
    }
    const juce::String getName() const override { return "Bus test processor"; }
    bool acceptsMidi() const override { return synth; } bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; } void changeProgramName(int,const juce::String&) override {}
    bool hasEditor() const override { return false; } juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    void getStateInformation(juce::MemoryBlock&) override {} void setStateInformation(const void*,int) override {}
    Accepts accepts; bool synth; float factor;
    bool distinct{}; int pulseAt{};
};
static void busLayoutChecks() {
    using Set = juce::AudioChannelSet;
    using Layout = juce::AudioProcessor::BusesLayout;
    const auto monoOnly = [] { return std::make_unique<BusTestProcessor>(BusTestProcessor::Buses().withInput("In", Set::mono(), true).withOutput("Out", Set::mono(), true),
        [](const Layout& l) { return l.getMainInputChannelSet() == Set::mono() && l.getMainOutputChannelSet() == Set::mono(); }, false); };
    const auto monoToStereo = [] { return std::make_unique<BusTestProcessor>(BusTestProcessor::Buses().withInput("In", Set::mono(), true).withOutput("Out", Set::stereo(), true),
        [](const Layout& l) { return l.getMainInputChannelSet() == Set::mono() && l.getMainOutputChannelSet() == Set::stereo(); }, false); };
    // An instrument with a stereo sidechain input that must stay on, and three more stereo outputs it lets go of.
    const auto drums = [] { return std::make_unique<BusTestProcessor>(BusTestProcessor::Buses().withInput("Sidechain Input", Set::stereo(), true)
            .withOutput("Main", Set::stereo(), true).withOutput("Stereo 2", Set::stereo(), true).withOutput("Stereo 3", Set::stereo(), true).withOutput("Stereo 4", Set::stereo(), true),
        [](const Layout& l) { return l.getMainInputChannelSet() == Set::stereo() && l.getMainOutputChannelSet() == Set::stereo(); }, true); };
    // An instrument that refuses any change to its buses (as BFD Player does): a stereo input and eight stereo outputs.
    const auto wideKit = [] {
        auto buses = BusTestProcessor::Buses().withInput("Sidechain Input", Set::stereo(), true);
        for (int o = 0; o < 8; ++o) buses = buses.withOutput("Out " + juce::String(o + 1), Set::stereo(), true);
        return std::make_unique<BusTestProcessor>(buses, [](const Layout& l) {
            if (l.inputBuses.size() != 1 || l.inputBuses[0] != Set::stereo() || l.outputBuses.size() != 8) return false;
            return std::all_of(l.outputBuses.begin(), l.outputBuses.end(), [](const Set& o) { return o == Set::stereo(); }); }, true); };
    const auto quadOnly = [] { return std::make_unique<BusTestProcessor>(BusTestProcessor::Buses().withInput("In", Set::quadraphonic(), true).withOutput("Out", Set::quadraphonic(), true),
        [](const Layout& l) { return l.getMainInputChannelSet() == Set::quadraphonic() && l.getMainOutputChannelSet() == Set::quadraphonic(); }, false); };

    juce::String error;
    auto mono = monoOnly();
    require(alien::detail::configureVst3(*mono, {}, false, error) && mono->getTotalNumInputChannels() == 1 && mono->getTotalNumOutputChannels() == 1,
            "a mono-only effect is hosted with one input and one output");
    auto widening = monoToStereo();
    require(alien::detail::configureVst3(*widening, {}, false, error) && widening->getTotalNumInputChannels() == 1 && widening->getTotalNumOutputChannels() == 2,
            "a mono-to-stereo effect is hosted as it is");
    auto kit = drums();
    require(alien::detail::configureVst3(*kit, {}, true, error) && kit->getTotalNumInputChannels() == 2 && kit->getTotalNumOutputChannels() == 2,
            "an instrument whose input cannot be switched off keeps it, and its extra outputs are switched off");
    auto wide = wideKit();
    require(alien::detail::configureVst3(*wide, {}, true, error) && wide->getTotalNumInputChannels() == 2 && wide->getTotalNumOutputChannels() == 16,
            "an instrument that keeps all its outputs is hosted as it comes");
    auto quad = quadOnly();
    require(!alien::detail::configureVst3(*quad, {}, false, error) && error.contains("mono or stereo"), "a plugin with no mono or stereo layout is refused with the reason");
    auto stereoInstrument = monoOnly();
    require(!alien::detail::configureVst3(*stereoInstrument, {}, true, error), "an instrument needs a stereo output");

    // Played by the runtime: a mono effect hears L+R and plays on both sides; the instrument fills both sides.
    const auto runtimeOwner = std::make_unique<alien::PluginRuntime>();   // a runtime is too large for the stack
    auto& runtime = *runtimeOwner;
    runtime.prepare(48000);
    runtime.useTracks(4);
    const auto put = [&](int track, std::unique_ptr<juce::AudioProcessor> processor, bool instrument) {
        auto& rack = runtime.racks[static_cast<std::size_t>(track)];
        auto& slot = instrument ? rack.instrument : rack.effects[0];
        slot.processor = std::move(processor);
        runtime.prepareSlot(slot, track, instrument ? -1 : 0);
        if (instrument) rack.instrumentAssigned = true; else rack.effectCount = 1;
    };
    put(0, std::move(mono), false);
    put(1, std::move(widening), false);
    put(2, std::move(kit), true);
    put(3, std::move(wide), true);
    constexpr int samples = 256;
    runtime.instruments(samples);
    for (int t = 0; t < 2; ++t)
        for (int i = 0; i < samples; ++i) { runtime.tracks[static_cast<std::size_t>(t)].setSample(0, i, 0.4f); runtime.tracks[static_cast<std::size_t>(t)].setSample(1, i, 0.2f); }
    const auto before = allocations;
    runtime.effectsAndAlign(samples);
    require(allocations == before, "mono effects run without allocating");
    for (int t = 0; t < 2; ++t)
        for (int c = 0; c < 2; ++c)
            require(std::abs(runtime.tracks[static_cast<std::size_t>(t)].getSample(c, 100) - 0.6f) < 1e-6f, "a mono effect hears L+R and both sides play its output");
    require(runtime.tracks[2].getSample(0, 100) == 0.25f && runtime.tracks[2].getSample(1, 100) == 0.25f, "the instrument with a sidechain input plays on both sides");
    require(runtime.tracks[3].getSample(0, 100) == 0.25f && runtime.tracks[3].getSample(1, 100) == 0.25f && !runtime.racks[3].instrument.faulted.get(),
            "the instrument with 16 outputs is heard on its first two");
    require(!runtime.racks[0].effects[0].faulted.get() && !runtime.racks[2].instrument.faulted.get(), "nothing was switched off");
    std::puts("PASS: mono effects and instruments with extra buses are hosted");
}
#include "InstrumentLayerRuntimeTests.h"
#include "ParallelChainRuntimeTests.h"
static void instrumentAuxChecks() {
    using Set = juce::AudioChannelSet;
    using Runtime = alien::PluginRuntime;
    auto runtime = std::make_unique<Runtime>();
    auto kit = std::make_unique<BusTestProcessor>(BusTestProcessor::Buses()
        .withOutput("Main", Set::stereo(), true)
        .withOutput("Kick", Set::mono(), false)
        .withOutput("Room", Set::stereo(), false), [](const auto&) { return true; }, true);
    juce::String error;
    require(alien::detail::configureVst3(*kit, {}, true, error, true) && kit->getTotalNumOutputChannels() == 5,
            "the host enables distinct auxiliary buses");
    kit->distinct = true;
    kit->pulseAt = 4;
    kit->setLatencySamples(4);
    auto& source = runtime->racks[2];
    source.instrumentAssigned = true;
    source.instrument.processor = std::move(kit);
    auto& room = runtime->racks[1];
    room.effectCount = 1;
    room.effects[0].processor = std::make_unique<TestProcessor>(false, 2.0f, 3);
    runtime->prepare(48000);
    const std::array routes{alien::InstrumentAuxRoute{2, 1, 0}, alien::InstrumentAuxRoute{2, 2, 1}};
    require(runtime->configureInstrumentOutputs(routes), "both aux routes install");
    runtime->useTracks(4);
    runtime->begin(32, 120, true, 0);
    for (int channel = 0; channel < 2; ++channel) {
        runtime->tracks[0].setSample(channel, 1, 0.9f);
        runtime->tracks[3].setSample(channel, 0, 0.125f);
    }
    const auto before = allocations;
    runtime->instruments(32);
    runtime->effectsAndAlign(32);
    require(allocations == before, "routing and aligning auxiliary audio allocates nothing");
    require(runtime->latencySamples() == 7 && runtime->tracks[3].getSample(0, 7) == 0.125f,
            "the aux instrument and receiver FX latency is included in track compensation");
    require(runtime->tracks[0].getSample(0, 7) == 0.75f && runtime->tracks[0].getSample(1, 7) == 0.75f
            && runtime->tracks[0].getSample(0, 4) == 0.0f, "the mono bus replaces the receiver's local audio and feeds both channels");
    require(runtime->tracks[1].getSample(0, 7) == 2.0f && runtime->tracks[1].getSample(1, 7) == 2.0f,
            "the separate stereo bus reaches the target effect chain");
    require(runtime->tracks[2].getSample(0, 7) == 0.25f && runtime->tracks[2].getSample(1, 7) == 0.5f,
            "the source keeps its main output");
    const std::array bad{alien::InstrumentAuxRoute{2, 9, 0}};
    require(!runtime->configureInstrumentOutputs(bad), "an unavailable bus cannot install a route");
    room.effects[0].bypass = true;
    require(runtime->configureInstrumentOutputs(routes), "reinstall both aux buses");
    runtime->begin(32, 120, true, 0);
    runtime->instruments(32);
    runtime->effectsAndAlign(32);
    require(runtime->tracks[1].getSample(0, 4) == 1.0f && runtime->tracks[1].getSample(1, 4) == 1.25f,
            "the raw stereo auxiliary bus preserves channel separation");
}

static void manyEffectSlotChecks() {
    using alien::PluginRuntime;
    // The numbers older projects use for the first eight FX, the layers and their FX do not move; FX 9 to 32 follow them.
    require(PluginRuntime::fxSlot(0) == 0 && PluginRuntime::fxSlot(7) == 7, "the first eight FX keep their slot numbers");
    require(PluginRuntime::fxSlot(8) == PluginRuntime::extraEffectSlotBase && PluginRuntime::fxSlot(8) == 23, "FX 9 is bound after the layers' own FX");
    require(PluginRuntime::fxSlot(31) == alien::automation::maxBoundSlot - 1, "FX 32 is the last bindable slot");
    require(PluginRuntime::fxSlot(-1) == -1, "the instrument stays slot -1");
    for (int i = 0; i < PluginRuntime::maxEffectSlots; ++i)
        require(PluginRuntime::fxIndex(PluginRuntime::fxSlot(i)) == i && !PluginRuntime::isLayerSlot(PluginRuntime::fxSlot(i))
                && !PluginRuntime::isLayerEffectSlot(PluginRuntime::fxSlot(i)), "every FX slot number maps back to its FX and is no layer");
    require(PluginRuntime::fxIndex(PluginRuntime::layerSlotBase) == -1 && PluginRuntime::fxIndex(PluginRuntime::layerEffectSlot(0, 0)) == -1
            && PluginRuntime::fxIndex(alien::automation::maxBoundSlot) == -1, "layer slots and out-of-range numbers are no FX");

    auto runtime = std::make_unique<alien::PluginRuntime>();
    auto& rack = runtime->racks[PluginRuntime::masterIndex];
    require(&rack.slotAt(PluginRuntime::fxSlot(20)) == &rack.effects[20] && &rack.slotAt(PluginRuntime::fxSlot(3)) == &rack.effects[3],
            "slotAt reaches an FX past the eighth by its slot number");
    // An effect in the twelfth slot is processed after eleven others that do nothing.
    rack.effectCount = 12;
    for (int i = 0; i < 12; ++i) rack.effects[static_cast<std::size_t>(i)].processor = std::make_unique<TestProcessor>(false, i == 11 ? 2.0f : 1.0f);
    runtime->prepare(48000);
    runtime->begin(16, 120, true, 0);
    runtime->master.setSample(0, 0, 1.0f);
    runtime->master.setSample(1, 0, 1.0f);
    const auto before = allocations;
    runtime->processMaster(16);
    require(allocations == before, "a twelve-effect rack allocates nothing in the audio callback");
    require(std::abs(runtime->master.getSample(0, 0) - 2.0f) < 1e-6f && std::abs(runtime->master.getSample(1, 0) - 2.0f) < 1e-6f,
            "the twelfth effect processes the mix");
}
static void slotMixChecks() {
    auto runtime = std::make_unique<alien::PluginRuntime>();
    auto& rack = runtime->racks[alien::PluginRuntime::masterIndex];
    rack.effectCount = 1;
    auto& effect = rack.effects[0];
    effect.processor = std::make_unique<TestProcessor>(false, 2.0f, 4);
    effect.wet.set(0.35f);
    runtime->prepare(48000);
    runtime->begin(16, 120, true, 0);
    runtime->master.setSample(0, 0, 1.0f);
    runtime->master.setSample(1, 0, 1.0f);
    auto before = allocations;
    runtime->processMaster(16);
    require(allocations == before, "latency-compensated slot mix allocates nothing");
    require(runtime->master.getSample(0, 0) == 0.0f && runtime->master.getSample(1, 0) == 0.0f,
            "the dry impulse waits for the processor latency");
    require(std::abs(runtime->master.getSample(0, 4) - 1.35f) < 1e-6f
            && std::abs(runtime->master.getSample(1, 4) - 1.35f) < 1e-6f,
            "35 percent wet blends the coincident impulses at both outputs");

    effect.processor = std::make_unique<TestProcessor>(false, 2.0f);
    effect.wet.set(1.0f);
    runtime->prepare(48000);
    constexpr int frames = 512;
    runtime->begin(frames, 120, true, 0);
    for (int channel = 0; channel < 2; ++channel)
        for (int i = 0; i < frames; ++i) runtime->master.setSample(channel, i, 1.0f);
    effect.wet.set(0.0f);
    before = allocations;
    runtime->processMaster(frames);
    require(allocations == before && runtime->master.getSample(0, 0) > 1.9f
            && runtime->master.getSample(0, frames - 1) == 1.0f,
            "the slot ramps from wet to dry across samples without allocating");
}
static void hostedPadChecks() {
    using namespace alien;
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    float gain = 3.0f;
    PluginHost host(*engine->plugins, {}, [&](const auto&, double, int, auto&) {
        return std::make_unique<TestProcessor>(false, gain);
    });
    juce::PluginDescription description;
    description.name = "Pad effect"; description.pluginFormatName = "VST3";
    std::vector<PluginRackState> tracks(static_cast<std::size_t>(engine->activeTracks.load()));
    tracks[0].padInserts.push_back({127, 0, {description.createXml()->toString(), {}}});
    require(host.restore(tracks, {}, 48000).isEmpty(), "host loads a VST3 effect on pad 128");
    const auto address = PluginRuntime::padAddress(0, 127);
    require(host.processorAt(address, 0) != nullptr && engine->plugins->padChains.size() == 1,
        "only the configured pad gets plugin and audio storage");

    SessionAudioClip hit;
    hit.sampleRate = 48000; hit.channels = 1; hit.frames = 32;
    hit.left.assign(hit.frames, 0.25f);
    hit.buildWaveform();
    engine->tracks[0].instrument.store(1);
    engine->returns[0].active.store(true);
    engine->drumKits[0].samples[0].store(&hit);
    engine->drumKits[0].samples[127].store(&hit);
    DrumPadSettings pad;
    pad.inserts[1] = {DrumPadEffect::bitCrusher, 100};
    pad.output = 2; pad.send[0] = 0.5f;
    engine->drumKits[0].pads[127].store(pad);
    std::array<float, 512> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    const auto render = [&] {
        engine->drumAuditions[0].push(drumNoteForPad(127), 1);
        engine->drumAuditions[0].push(drumNoteForPad(0), 1);
        const auto before = allocations;
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {});
        require(allocations == before, "hosted pad processing allocates nothing in the real callback");
    };
    render();
    auto* live = engine->plugins->padChain(address);
    require(live->buffer.getSample(0, 0) == 0.25f && engine->plugins->tracks[0].getSample(0, 0) == 0.0625f,
        "VST3 gain precedes the later stock slot, and another pad stays dry");
    require(engine->tracks[1].peak.load() > 0.0f && engine->returns[0].peak.load() > 0.0f,
        "hosted pad reaches its separate track and return");
    PluginRackState master;
    host.snapshot(tracks, master);
    require(tracks[0].padInserts[0].plugin.stateBase64.isNotEmpty(), "native state is captured with its pad address");

    auto& plugin = tracks[0].padInserts[0].plugin;
    plugin.bypass = true;
    require(host.restore(tracks, {}, 48000).isEmpty(), "bypassed pad can reopen");
    render();
    require(engine->plugins->padChain(address)->buffer.getSample(0, 0) == 0.125f,
        "bypassing VST3 leaves the next stock slot active");

    plugin.bypass = false;
    plugin.stateBase64.clear();
    gain = std::numeric_limits<float>::quiet_NaN();
    require(host.restore(tracks, {}, 48000).isEmpty(), "load nonfinite test processor");
    render();
    require(engine->plugins->padChain(address)->slots[0].faulted.get(), "a bad pad plugin is faulted through the host");
    require(engine->plugins->padChain(address)->buffer.getSample(0, 0) == 0.125f,
        "a failed pad plug-in falls back to the dry input for the rest of its chain");
    juce::String faultReport;
    host.onProblem = [&](const auto& message) { faultReport = message; };
    tracks[0].padInserts.clear();
    require(host.restore(tracks, {}, 48000).isEmpty() && engine->plugins->padChain(address) == nullptr,
        "removing the last VST3 slot releases that pad's hosted chain");
    require(faultReport.contains("Pad effect") && faultReport.contains("pad 128"),
        "queued faults are attributed before the pad address is removed or reused");
}

int main(){
    manyEffectSlotChecks();
    hostedPadChecks();
    instrumentAuxChecks();
    slotMixChecks();
    presetPreparationChecks();
    busLayoutChecks();
    instrumentLayerRuntimeChecks();
    parallelChainRuntimeChecks();
    auto engine=std::make_unique<ToneEngine>();engine->prepare(48000);engine->patternMode.store(1);engine->launchQuantizationSteps.store(4);
    auto& rack=engine->plugins->racks[0];rack.instrumentAssigned=true;
    auto instrument=std::make_unique<TestProcessor>(true);auto* raw=instrument.get();rack.instrument.processor=std::move(instrument);engine->plugins->prepareSlot(rack.instrument);
    rack.effectCount=2;rack.effects[0].processor=std::make_unique<TestProcessor>(false,2);rack.effects[1].processor=std::make_unique<TestProcessor>(false,0.5f);
    for(auto& slot:rack.effects)engine->plugins->prepareSlot(slot);
    auto& master=engine->plugins->racks[alien::maxSessionTracks];master.effectCount=1;master.effects[0].processor=std::make_unique<TestProcessor>(false,0.5f);engine->plugins->prepareSlot(master.effects[0]);
    alien::SessionClipLaunch clip;clip.pattern.clear();clip.pattern.add(60,1.0,2.0);clip.clipIndex=0;engine->pianoRollLaunches[0].publish(clip);engine->playing.store(true);
    // 1024-sample callbacks cross the internal 512-sample block boundary. MIDI
    // starts exactly at sample 6000 (one sixteenth at 120 BPM / 48 kHz).
    std::array<float,1024> l{},r{};float* outputs[]{l.data(),r.data()};bool heard=false;int first=-1;
    for(int block=0;block<20;++block){const auto before=allocations;engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});require(allocations==before,"plugin callback allocated host memory");
        for(int i=0;i<1024;++i){if(std::abs(l[i])>0.001f){heard=true;if(first<0)first=block*1024+i;require(std::abs(l[i]-0.1f)<0.0001f,"instrument/track/master gain chain incorrect");}}
    }
    require(heard && first==6000,"MIDI event was not sample accurate across callback chunks");require(raw->sawTempo,"tempo/playhead missing");
    engine->playing.store(false);engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});require(!raw->active,"transport stop left plugin notes held");
    // Live input works while stopped and releases the old plugin on route changes.
    engine->liveDrumTrack.store(0);
    engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});
    engine->notes.push(60,1);
    const auto liveAllocations=allocations;
    engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});
    require(raw->active,"typing piano did not reach selected VST instrument");
    require(allocations==liveAllocations,"live instrument route allocated callback memory");
    engine->liveDrumTrack.store(-1);
    engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});
    require(!raw->active,"changing live route left plugin note held");
    engine->liveDrumTrack.store(0);
    const auto token=engine->midi.beginSession();
    engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});
    engine->midi.push(token,0x9f,60,100);
    engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});
    require(raw->active && raw->noteChannel==16,"hardware MIDI channel did not reach selected VST instrument");
    engine->midi.push(token,0xbf,1,75);
    engine->midi.push(token,0xef,0,80);
    engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});
    require(raw->lastController==1 && raw->controlChannel==16 && raw->lastWheel==10240,"live CC/pitch wheel routing failed");
    engine->midi.push(token,0xbf,64,127);
    engine->midi.push(token,0x8f,60,0);
    engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});
    require(raw->active,"sustain pedal failed to retain live note");
    engine->midi.requestReset();
    engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,1024,{});
    require(!raw->active,"device reset left plugin note held");
    // PDC: both an inherent-latency track and an immediate track align at 4.
    auto runtime=std::make_unique<alien::PluginRuntime>();runtime->racks[0].effectCount=1;runtime->racks[0].effects[0].processor=std::make_unique<TestProcessor>(false,1,4);runtime->prepare(48000);
    runtime->begin(16,120,true,0);runtime->tracks[0].setSample(0,0,1);runtime->tracks[0].setSample(1,0,1);runtime->tracks[1].setSample(0,0,1);runtime->tracks[1].setSample(1,0,1);runtime->effectsAndAlign(16);
    require(runtime->tracks[0].getSample(0,4)==1 && runtime->tracks[1].getSample(0,4)==1 && runtime->tracks[1].getSample(0,0)==0,"track latency compensation failed");
    // T1-04 C: a slot that leaves use forgets the audio its alignment delay holds. Track 1 waits 4 samples for
    // track 0; an impulse at sample 14 is still in its delay when the slot leaves, and must not play when it returns.
    {
        auto pdc=std::make_unique<alien::PluginRuntime>();pdc->racks[0].effectCount=1;pdc->racks[0].effects[0].processor=std::make_unique<TestProcessor>(false,1,4);pdc->prepare(48000);
        pdc->begin(16,120,true,0);pdc->useTracks(2);pdc->tracks[1].setSample(0,14,1);pdc->tracks[1].setSample(1,14,1);pdc->effectsAndAlign(16);
        require(pdc->tracks[1].getSample(0,14)==0,"the impulse waits in the alignment delay");
        pdc->begin(16,120,true,0);pdc->useTracks(1);pdc->effectsAndAlign(16);   // the second track is deleted
        pdc->begin(16,120,true,0);pdc->useTracks(2);pdc->effectsAndAlign(16);   // and a new one takes its slot
        bool silent=true;for(int i=0;i<16;++i)silent=silent&&pdc->tracks[1].getSample(0,i)==0&&pdc->tracks[1].getSample(1,i)==0;
        require(silent && pdc->tracksInUse()==2,"a reused track slot played audio from before it left use");
        pdc->begin(16,120,true,0);pdc->tracks[1].setSample(0,0,1);pdc->effectsAndAlign(16);
        require(pdc->tracks[1].getSample(0,4)==1,"a reused slot still aligns its new audio");
    }
    // T1-04 D: the alignment lines are sized to the latency the plugins report, not to maxDelay.
    {
        using R=alien::PluginRuntime;
        auto idle=std::make_unique<R>();idle->prepare(48000);
        for(int s=0;s<R::alignmentStageCount;++s)require(idle->alignmentCapacity(static_cast<R::AlignmentStage>(s))==0,"a project without latent plugins reserves alignment audio");
        require(idle->alignmentBytes()<std::size_t(4096)*alien::maxSessionTracks/32,"empty alignment stages still hold audio");
        require(runtime->alignmentCapacity(R::trackAlignment)==R::alignmentGranule,"a 4-sample plugin's stage is one granule long");
        require(runtime->alignmentCapacity(R::returnAlignment)==0 && runtime->alignmentCapacity(R::busAlignment)==0,"stages without latent plugins grew");

        // A plugin that reports more latency while playing: the callback clamps and counts, allocates nothing,
        // and the host's poll grows only that stage, which the next block adopts.
        auto grow=std::make_unique<R>();grow->racks[0].effectCount=1;grow->racks[0].effects[0].processor=std::make_unique<TestProcessor>(false,1,4);grow->prepare(48000);
        alien::PluginHost growHost(*grow);
        juce::String latencyText;int latencyReports=0;
        growHost.onLatencyProblem=[&](const juce::String& text){latencyText=text;++latencyReports;};
        growHost.poll();
        require(latencyReports==0,"a poll with nothing new reported plugin latency");
        const auto before=grow->alignmentShortfalls();
        grow->racks[0].effects[0].processor->setLatencySamples(3000);
        auto block=[&](int impulseAt){grow->begin(512,120,true,0);grow->useTracks(2);if(impulseAt>=0){grow->tracks[1].setSample(0,impulseAt,1);grow->tracks[1].setSample(1,impulseAt,1);}grow->effectsAndAlign(512);};
        const auto quiet=allocations;block(-1);block(-1);
        require(allocations==quiet,"a too-short alignment line allocated in the callback");
        require(grow->alignmentShortfalls()==before+2,"each short block is counted once");
        growHost.poll();
        // T1-04 D13: the moment the tracks were out of step is reported, once.
        require(latencyReports==1 && latencyText.contains("latency grew while playing") && latencyText.contains("out of step"),
                "a shortfall while playing was not reported");
        require(grow->alignmentCapacity(R::trackAlignment)==R::alignmentGranule,"the callback's storage changed before it adopted the new one");
        const auto adopt=allocations;block(0);
        require(allocations==adopt,"adopting grown alignment storage allocated in the callback");
        require(grow->alignmentCapacity(R::trackAlignment)==3072 && grow->alignmentCapacity(R::returnAlignment)==0,"only the track stage grew, to whole granules");
        int heardAt=grow->tracks[1].getSample(0,0)!=0?0:-1;
        for(int b=1;b<7&&heardAt<0;++b){block(-1);for(int i=0;i<512;++i)if(grow->tracks[1].getSample(0,i)!=0){heardAt=b*512+i;break;}}
        require(heardAt==3000,"after growing, the faster track waits exactly as long as the latent one");
        require(grow->alignmentShortfalls()==before+2,"the grown stage is long enough");
        growHost.poll();   // frees the storage the callback gave back; nothing more to grow
        require(latencyReports==1,"a shortfall was reported twice"); 
        require(grow->reserveAlignment()==0,"a stage that fits is not replaced");
        // Latency falls again: polling never shrinks (so a wobbling plugin does not reallocate); a restore does.
        grow->racks[0].effects[0].processor->setLatencySamples(4);
        growHost.poll();block(-1);
        require(grow->alignmentCapacity(R::trackAlignment)==3072,"polling shrank a stage");
        require(grow->reserveAlignment(true)==1,"a restore fits the stage to the plugins");
        block(-1);
        require(grow->alignmentCapacity(R::trackAlignment)==R::alignmentGranule,"the stage shrank after a restore");
    }
    // T1-04 D27: a line asked for no delay hands the block back as it is, but keeps the newest samples, so when
    // a delay is asked for again the first samples it gives are the ones that played just before.
    {
        using R=alien::PluginRuntime;
        auto rt=std::make_unique<R>();rt->racks[0].effectCount=1;rt->racks[0].effects[0].processor=std::make_unique<TestProcessor>(false,1,4);rt->prepare(48000);
        float next=1.0f;std::vector<float> in,outL,outR;
        auto block=[&]{
            rt->begin(64,120,true,0);rt->useTracks(2);
            for(int i=0;i<64;++i){rt->tracks[1].setSample(0,i,next);rt->tracks[1].setSample(1,i,-next);in.push_back(next);next+=1.0f;}
            rt->effectsAndAlign(64);
            for(int i=0;i<64;++i){outL.push_back(rt->tracks[1].getSample(0,i));outR.push_back(rt->tracks[1].getSample(1,i));}
        };
        block();block();                                                  // 4 samples behind the latent track
        rt->racks[0].effects[0].processor->setLatencySamples(0);
        block();block();                                                  // no delay: as played
        rt->racks[0].effects[0].processor->setLatencySamples(4);
        block();block();                                                  // 4 behind again
        bool delayed=true,straight=true,resumed=true;
        for(int i=0;i<4;++i) delayed=delayed&&outL[static_cast<std::size_t>(i)]==0.0f;
        for(std::size_t i=4;i<128;++i) delayed=delayed&&outL[i]==in[i-4]&&outR[i]==-in[i-4];
        for(std::size_t i=128;i<256;++i) straight=straight&&outL[i]==in[i]&&outR[i]==-in[i];
        for(std::size_t i=256;i<384;++i) resumed=resumed&&outL[i]==in[i-4]&&outR[i]==-in[i-4];
        require(delayed,"a track waits for the latent one");
        require(straight,"a track with nothing to wait for plays as it is");
        require(resumed,"a delay asked for after no delay plays the samples from just before");
    }
    // T1-04 D13: a chain whose plugins report more latency than maxDelay cannot be lined up; it is named, once,
    // until it is back within the limit. So is a Channel Rack instrument.
    {
        using R=alien::PluginRuntime;
        require(alien::PluginHost::latencyLimitText("track 2",120000)
                ==juce::String("The plugins on track 2 report 120,000 samples of latency, more than the 96,000 that can be lined up, "
                               "so track 2 plays 24,000 samples late. Bypass or remove a high-latency plugin there."),
                "the latency limit message changed");
        auto over=std::make_unique<R>();
        over->racks[1].effectCount=2;
        for(int i=0;i<2;++i)over->racks[1].effects[static_cast<std::size_t>(i)].processor=std::make_unique<TestProcessor>(false,1,4);
        over->rackChannels[2].processor=std::make_unique<TestProcessor>(true,1,0);
        over->prepare(48000);
        alien::PluginHost overHost(*over);
        juce::String text;int reports=0;
        overHost.onLatencyProblem=[&](const juce::String& t){text=t;++reports;};
        require(over->reportedLatency(1)==8 && over->reportedLatency(R::channelBase+2)==0,"reported latency is not the chain's sum");
        for(int i=0;i<2;++i)over->racks[1].effects[static_cast<std::size_t>(i)].processor->setLatencySamples(60000);
        overHost.poll();
        require(over->reportedLatency(1)==120000,"reported latency was clamped");
        require(reports==1 && text.contains("The plugins on track 2 report 120,000 samples") && text.contains("plays 24,000 samples late"),
                "a chain past the latency limit was not reported");
        require(!text.contains("track 1") && !text.contains("Channel Rack"),"a chain within the limit was named");
        overHost.poll();
        require(reports==1,"a chain past the limit was named again while nothing changed");
        over->rackChannels[2].processor->setLatencySamples(100000);
        overHost.poll();
        require(reports==2 && text.contains("Channel Rack channel 3 report 100,000") && !text.contains("track 2"),
                "only the newly late Channel Rack instrument should be named");
        over->racks[1].effects[1].bypass=true;   // back within the limit: forgotten, so a later excess is new
        overHost.poll();
        require(reports==2,"a chain back within the limit was reported");
        over->racks[1].effects[1].bypass=false;
        overHost.poll();
        require(reports==3 && text.contains("track 2 report 120,000"),"a chain past the limit again was not reported");
        over->racks[1].frozen=true;   // a frozen track plays its frozen audio, without plugin latency
        overHost.poll(); over->racks[1].frozen=false;
        require(reports==3,"a frozen chain was reported");
        // Without the callback, poll() leaves them for an export to collect.
        alien::PluginHost quiet(*over);
        quiet.poll();
        juce::String collected; quiet.latencyProblems(collected);
        require(collected.contains("track 2 report 120,000") && collected.contains("Channel Rack channel 3"),
                "poll() without a latency callback used up the report an export collects");
        // T1-04 D18: a freeze render collects the same report, and freezes with the warning.
        alien::PluginHost freezeHost(*over);
        int liveLate=0; freezeHost.onLatencyProblem=[&](const juce::String&){++liveLate;};
        const auto report=freezeHost.renderReport();
        require(report.failures.isEmpty() && report.latency.contains("track 2 report 120,000") && report.latency.contains("Channel Rack channel 3"),
                "a freeze render did not collect the latency report");
        require(liveLate==0 && freezeHost.onLatencyProblem!=nullptr,"collecting a render report used or removed the host's latency callback");
        const auto outcome=alien::PluginHost::freezeOutcome(report,{});
        require(outcome.install && outcome.status.contains("WARNING: The plugins on track 2 report 120,000") && !outcome.status.contains("\n"),
                "a freeze past the latency limit should install with the warning on one line");
        require(freezeHost.renderReport().latency.isEmpty(),"a chain past the limit was named again by the next render report");
        std::cout<<"PASS: plugin latency past the limit and alignment shortfalls are reported\n";
    }
    // T1-04 D15: a Channel Rack plugin instrument's line is as long as the slowest rack instrument makes it wait,
    // not 96,000 samples; it is new and empty for each instrument loaded, and one too short is counted.
    {
        using R=alien::PluginRuntime;
        auto rack=std::make_unique<R>();
        rack->rackChannels[0].processor=std::make_unique<TestProcessor>(true,1,0);
        rack->rackChannels[1].processor=std::make_unique<TestProcessor>(true,1,0);
        rack->prepare(48000);
        require(rack->channelAlignmentCapacity(0)==0 && rack->channelAlignmentCapacity(1)==0,"rack instruments without latency hold a line");
        require(rack->channelAlignmentCapacity(2)==-1,"a channel without an instrument holds a line");
        require(rack->alignmentBytes()<std::size_t(4096)*alien::maxSessionTracks/32,"two rack instruments without latency reserve alignment audio (was 1.5 MiB)");
        alien::PluginHost rackHost(*rack);
        // Channel 0 plays a note from sample `noteAt` of the block (or none); answers where its sound starts, or -1.
        auto block=[&](int noteAt,bool off=false){
            rack->begin(512,120,true,0);rack->alignToRackChannels(512);
            // The rack's instruments share one output buffer: read channel 0's before channel 1 plays.
            const auto* out=rack->processRackChannel(0,512,[&](auto&& add){if(noteAt>=0)add(noteAt,60,off?0.0f:0.8f);});
            int at=-1;
            if(out!=nullptr)for(int i=0;i<512&&at<0;++i)if(out->getSample(0,i)!=0)at=i;
            rack->processRackChannel(1,512,[](auto&&){});
            rack->rackChannelsDone();
            return at;
        };
        require(block(0)==0,"a rack instrument with nothing to wait for plays at once");
        require(block(0,true)<0,"the note ends at once");
        // Channel 1 now reports 3,000 samples: channel 0 must wait that long. Until the poll grows its line it cannot.
        rack->rackChannels[1].processor->setLatencySamples(3000);
        const auto before=rack->alignmentShortfalls();
        const auto quiet=allocations;block(-1);block(-1);
        require(allocations==quiet,"a too-short rack instrument line allocated in the callback");
        require(rack->alignmentShortfalls()==before+2,"blocks with too-short lines are not counted");
        rackHost.poll();
        const auto adopt=allocations;block(-1);
        require(allocations==adopt,"adopting a rack instrument line allocated in the callback");
        require(rack->channelAlignmentCapacity(0)==3072 && rack->channelAlignmentCapacity(1)==3072,"loaded rack instruments' lines grew to whole granules");
        require(rack->channelAlignmentCapacity(2)==-1,"an empty channel was given a line");
        // Fresh lines: the note played into the short line is gone; a new note comes out exactly 3,000 samples late.
        int heard=-1;
        for(int b=0;b<8&&heard<0;++b){const int at=block(b==0?0:-1);if(at>=0)heard=b*512+at;}
        require(heard==3000,"a rack instrument does not wait exactly as long as the slowest one");
        require(rack->alignmentShortfalls()==before+2,"the grown rack instrument line is long enough");
        // A new instrument on channel 0 gets a new, empty line: nothing the old one left in it plays.
        block(0);   // the old instrument's sound is in the line now
        rack->rackChannels[0].processor=std::make_unique<TestProcessor>(true,1,0);
        rack->prepareSlot(rack->rackChannels[0],R::channelBase,-1);
        bool silent=true;for(int b=0;b<8;++b)silent=silent&&block(-1)<0;
        require(silent,"a newly loaded rack instrument's line played what the old one left");
        // Latency gone and channel 1 emptied: a restore (shrink) fits the lines again.
        rack->rackChannels[1].processor->setLatencySamples(0);
        rack->destroy(rack->rackChannels[1],R::channelBase+1,-1);rack->rackChannels[1]={};
        require(rack->reserveAlignment(true)>=2,"a restore did not refit the rack instruments' lines");
        block(-1);rack->reclaimAlignment();
        require(rack->channelAlignmentCapacity(0)==0 && rack->channelAlignmentCapacity(1)==0,"the rack instruments' lines did not shrink");
        require(rack->alignmentBytes()<std::size_t(4096)*alien::maxSessionTracks/32,"shrunk rack instrument lines still hold audio");
        std::cout<<"PASS: Channel Rack instrument lines sized to latency and fresh per instrument\n";
    }
    runtime->racks[0].effects[0].bypass=true;runtime->begin(16,120,true,0);runtime->tracks[0].setSample(0,0,0.25f);runtime->effectsAndAlign(16);require(runtime->tracks[0].getSample(0,0)==0.25f,"FX bypass altered audio");
    alien::SessionProjectData project;juce::PluginDescription desc;desc.name="Missing instrument";desc.pluginFormatName="VST3";desc.fileOrIdentifier="/missing/original.vst3";desc.isInstrument=true;
    project.plugins[0].instrument={desc.createXml()->toString(),"YWJj",true};project.plugins[1].effects.push_back({desc.createXml()->toString(),{},false});
    juce::String error;alien::SessionProjectData parsed;require(alien::parseSessionProject(alien::serializeSessionProject(project),parsed,error) && parsed.plugins==project.plugins,"plugin identity/state/bypass roundtrip failed");
    auto hostRuntime=std::make_unique<alien::PluginRuntime>();alien::PluginHost host(*hostRuntime);auto states=project.plugins;const auto saved=states;
    require(host.restore(states,project.masterPlugins,48000).isNotEmpty(),"missing plugin did not report an error");host.snapshot(states,project.masterPlugins);
    require(states==saved && hostRuntime->hasInstrument(0),"missing plugin state lost or replaced by built-in synth");
    std::cout<<"PASS: MIDI offsets, FX/master, transport stop, PDC, bypass, allocation, state and missing plugins\n";
    // T1-04 D11: a track instrument is given at most trackEventsPerBlock MIDI events a block. The rest (notes,
    // controllers and pitch bend alike) are counted, the next block ends every note, and nothing reallocates.
    {
        using R=alien::PluginRuntime;
        auto flood=std::make_unique<R>();
        auto& track=flood->racks[0];track.instrumentAssigned=true;
        auto synth=std::make_unique<TestProcessor>(true);auto* heard=synth.get();track.instrument.processor=std::move(synth);
        flood->prepare(48000);
        flood->begin(512,120,true,0);flood->instruments(512);   // the panic every prepare sends
        const auto before=allocations;
        flood->begin(512,120,true,0);
        for(int i=0;i<R::trackEventsPerBlock;++i)flood->note(0,60,1.0f,true);
        require(flood->droppedTrackEvents()==0 && flood->midi[0].getNumEvents()==R::trackEventsPerBlock,"a full block of track MIDI is kept");
        flood->note(0,60,0.0f,false);flood->controller(0,1,64,0);flood->pitchWheel(0,1,8192);
        require(flood->droppedTrackEvents()==3 && flood->midi[0].getNumEvents()==R::trackEventsPerBlock,"events past the limit are counted, not kept");
        flood->instruments(512);
        require(heard->active,"the note plays, though its note-off was dropped");
        flood->begin(512,120,true,0);flood->instruments(512);
        require(!heard->active,"the next block ends it");
        flood->begin(512,120,true,0);flood->note(0,62,1.0f,true);
        require(flood->droppedTrackEvents()==3 && flood->midi[0].getNumEvents()==1,"each block starts with room again");
        require(allocations==before,"a flood of track MIDI does not allocate");
    }
    std::cout<<"PASS: track instrument MIDI is bounded per block, counted when dropped and never left held\n";
}
