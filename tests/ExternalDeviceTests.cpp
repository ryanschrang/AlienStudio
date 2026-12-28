// External hardware devices: the engine's view of the audio interface, and the devices that use it.
#include "AudioDeviceSettings.h"
#include "HardwareIO.h"
#include "PianoRollProcessing.h"
#include "PluginHost.h"
#include "RealtimeBounce.h"
#include "RackSounds.h"
#include "StockEffectEditors.h"
#include "ToneEngine.h"
#include "WavExport.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <limits>
#include <memory>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

// Count heap allocations made on the calling thread so the audio path can be proven allocation-free.
static thread_local std::size_t allocations{};
void* operator new(std::size_t n) { ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace alien;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}

static void hardwareViewRefusesMainOutputs() {
    std::array<std::array<float, 16>, 4> buffers{};
    float* outs[]{buffers[0].data(), buffers[1].data(), buffers[2].data(), buffers[3].data()};
    const float* ins[]{buffers[0].data(), buffers[1].data(), buffers[2].data(), buffers[3].data()};
    HardwareIO io;
    io.inputs = ins; io.inputCount = 4; io.outputs = outs; io.outputCount = 4; io.offset = 5;
    check(io.send(0) == nullptr && io.send(1) == nullptr, "outputs 1 and 2 cannot be sends");
    check(io.send(-1) == nullptr && io.send(4) == nullptr && io.send(99) == nullptr, "an absent output is null");
    check(io.send(2) == outs[2] + 5, "a send is offset into the device buffer");
    check(io.input(0) == ins[0] + 5 && io.input(3) == ins[3] + 5, "every input is available, offset");
    check(io.input(-1) == nullptr && io.input(4) == nullptr, "an absent input is null");
}

static void mixStaysOnOutputsOneAndTwo() {
    ToneEngine engine;
    engine.prepare(48000);
    for (auto& step : engine.steps) step.store(false);
    engine.steps[0].store(true);
    engine.patternMode.store(0);
    engine.playing.store(true);
    std::array<std::array<float, 1024>, 4> buffers{};
    for (auto& b : buffers) b.fill(0.5f);
    float* outs[]{buffers[0].data(), buffers[1].data(), buffers[2].data(), buffers[3].data()};
    engine.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 4, 1024, {});
    double main = 0, extra = 0;
    for (std::size_t i = 0; i < 1024; ++i) {
        main += std::abs(buffers[0][i]) + std::abs(buffers[1][i]);
        extra += std::abs(buffers[2][i]) + std::abs(buffers[3][i]);
    }
    check(main > 1.0, "the mix plays on outputs 1 and 2");
    check(extra == 0.0, "outputs 3 and up are silent without a hardware device");
}

// Four inputs and four outputs, with outputs 3-4 wired back into inputs 1-2 after `delay` samples.
struct Loopback {
    static constexpr int channels = 4, block = 512;
    explicit Loopback(int delaySamples) : delay(delaySamples), line(2, std::vector<float>(static_cast<std::size_t>(delaySamples), 0.0f)) {
        for (std::size_t c = 0; c < 4; ++c) { in[c].assign(block, 0.0f); out[c].assign(block, 0.0f); ins[c] = in[c].data(); outs[c] = out[c].data(); }
        io.inputs = ins; io.outputs = outs; io.inputCount = channels; io.outputCount = channels; io.deviceBlock = block;
    }
    void begin(int n) {
        io.newBlock();
        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) {
            for (std::size_t c = 0; c < 2; ++c) in[c][i] = line[c][(position + i) % static_cast<std::size_t>(delay)] + hum;
            out[0][i] = out[1][i] = mainLevel; out[2][i] = out[3][i] = 0.0f;
        }
    }
    void end(int n) {
        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) {
            for (std::size_t c = 0; c < 2; ++c) line[c][(position + i) % static_cast<std::size_t>(delay)] = out[c + 2][i];
            for (std::size_t c = 0; c < 4; ++c) sent[c].push_back(out[c][i]);
        }
        position = (position + static_cast<std::size_t>(n)) % static_cast<std::size_t>(delay);
    }
    int delay;
    float hum{}, mainLevel{0.25f};
    std::size_t position{};
    std::vector<std::vector<float>> line;
    std::array<std::vector<float>, 4> in, out, sent;
    const float* ins[4]{};
    float* outs[4]{};
    HardwareIO io;
};

static std::unique_ptr<stock::ExternalEffect> external(Loopback& loop, int send = 2, int ret = 0) {
    auto e = std::make_unique<stock::ExternalEffect>();
    e->bindHardware(&loop.io);
    e->setRateAndBufferSizeDetails(48000, Loopback::block);
    e->prepareToPlay(48000, Loopback::block);
    e->setSendPort({send, true});
    e->setReturnPort({ret, true});
    return e;
}
static void setParam(stock::Effect& e, const char* id, double value) {
    auto* p = e.parameters.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(value)));
}
static void process(Loopback& loop, std::vector<stock::ExternalEffect*> effects, std::vector<float>& l, std::vector<float>& r) {
    juce::MidiBuffer midi;
    for (std::size_t pos = 0; pos < l.size(); pos += Loopback::block) {
        const int n = static_cast<int>(std::min<std::size_t>(Loopback::block, l.size() - pos));
        loop.begin(n);
        float* ptrs[]{l.data() + pos, r.data() + pos};
        juce::AudioBuffer<float> view(ptrs, 2, n);
        juce::AudioBuffer<float> original; original.makeCopyOf(view);
        for (std::size_t i = 0; i < effects.size(); ++i) {   // side by side: each hears the same input
            if (i > 0) { view.makeCopyOf(original, true); }
            effects[i]->processBlock(view, midi);
        }
        loop.end(n);
    }
}
static double loudest(const std::vector<float>& x) { double p = 0; for (float v : x) p = std::max(p, static_cast<double>(std::abs(v))); return p; }
static std::vector<float> impulse(int length) { std::vector<float> x(static_cast<std::size_t>(length), 0.0f); x[0] = 1.0f; return x; }
static bool onlyImpulseAt(const std::vector<float>& x, std::size_t at) {
    for (std::size_t i = 0; i < x.size(); ++i) if (std::abs(x[i] - (i == at ? 1.0f : 0.0f)) > 1.0e-6f) return false;
    return true;
}

static void sendLandsOnChosenChannelsOnly() {
    {
        Loopback loop(1000); auto e = external(loop);
        std::vector<float> l(600, 0.5f), r(600, -0.25f);
        process(loop, {e.get()}, l, r);
        check(loop.sent[2][10] == 0.5f && loop.sent[3][10] == -0.25f, "a stereo send writes outputs 3 and 4");
        check(loop.sent[0][10] == 0.25f && loop.sent[1][10] == 0.25f, "the send leaves outputs 1 and 2 alone");
        e->setSendPort({2, false});
        l.assign(600, 0.5f); r.assign(600, -0.25f);
        process(loop, {e.get()}, l, r);
        check(loop.sent[2][610] == 0.125f && loop.sent[3][610] == 0.0f, "a mono send puts the average on one channel");
    }
    {
        Loopback loop(1000); auto e = external(loop, 0);
        std::vector<float> l(600, 0.5f), r(600, 0.5f);
        process(loop, {e.get()}, l, r);
        check(loop.sent[0][10] == 0.25f && loop.sent[2][10] == 0.0f && loop.sent[3][10] == 0.0f, "a send on outputs 1-2 writes nothing");
        check(e->problem() == "Outputs 1 and 2 carry the mix", "and says why");
    }
}

static void returnReplacesSignalAtFullMix() {
    Loopback loop(1000); auto e = external(loop);
    e->setMeasured(1000, 48000, Loopback::block);
    check(e->getLatencySamples() == 1000, "the measurement is reported as latency");
    auto l = impulse(2048), r = impulse(2048);
    process(loop, {e.get()}, l, r);
    check(onlyImpulseAt(l, 1000) && onlyImpulseAt(r, 1000), "the return replaces the chain's signal");
    check(e->problem().isEmpty(), "both channels exist");
    e->setReturnPort({0, false});
    std::vector<float> a = impulse(2048), b(2048, 0.0f);
    process(loop, {e.get()}, a, b);
    check(onlyImpulseAt(a, 1000) && onlyImpulseAt(b, 1000), "a mono return feeds both sides");
}

static void dryIsAlignedWithReturn() {
    Loopback loop(1000); auto e = external(loop);
    e->setMeasured(1000, 48000, Loopback::block);
    setParam(*e, stock::external::mix, 0.5);
    auto l = impulse(2048), r = impulse(2048);
    process(loop, {e.get()}, l, r);
    check(onlyImpulseAt(l, 1000) && onlyImpulseAt(r, 1000), "dry and return land on the same sample");
}

static void latencyIsClamped() {
    Loopback loop(1000); auto e = external(loop);
    e->setMeasured(200000, 48000, Loopback::block);
    check(e->getLatencySamples() == PluginRuntime::maxDelay, "a huge saved latency is clamped");
    e->setMeasured(0, 48000, Loopback::block);
    setParam(*e, stock::external::offset, -100);
    e->refreshLatency();
    check(e->getLatencySamples() == 0, "latency never goes negative");
    setParam(*e, stock::external::offset, 10);
    check(e->refreshLatency() && e->getLatencySamples() == 480, "the offset adds to the latency");
}

static void missingChannelsAreSilentAndNamed() {
    Loopback loop(1000); auto e = external(loop, 6, 6);
    check(e->problem() == "Output 7 is not available", "an absent send is named");
    std::vector<float> l(1200, 0.5f), r(1200, 0.5f);
    process(loop, {e.get()}, l, r);
    check(loudest(l) == 0.0 && loudest(r) == 0.0, "the track is silent without its channels");
    e->setSendPort({2, true});
    check(e->problem() == "Input 7 is not available", "an absent return is named");
    e->setReturnPort({3, true});
    check(e->problem() == "Input 5 is not available", "a pair that runs off the end names the missing channel");
}

static void hostileAudioStaysFinite() {
    const float bad[]{std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1.0e9f};
    for (const float value : bad) {
        Loopback loop(1000); auto e = external(loop);
        setParam(*e, stock::external::mix, 0.5);
        loop.hum = value;
        std::vector<float> l(1200, value), r(1200, value);
        process(loop, {e.get()}, l, r);
        bool finite = true;
        for (std::size_t i = 0; i < l.size(); ++i)
            finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]) && std::isfinite(loop.sent[2][i]) && std::abs(loop.sent[2][i]) <= 1.0f;
        check(finite, "output stays finite and the send stays within full scale");
    }
}

static void sharedSendSumsAndIsReported() {
    Loopback loop(1000); auto a = external(loop), b = external(loop);
    a->setSendPort({2, false}); b->setSendPort({2, false});
    std::vector<float> l(1200, 0.4f), r(1200, 0.4f);
    process(loop, {a.get(), b.get()}, l, r);
    check(std::abs(loop.sent[2][10] - 0.8f) < 1.0e-6f, "two devices on one send sum");
    check(a->problem() == "Shared with another device" && b->problem() == "Shared with another device", "both say they share it");
    l.assign(1200, 0.8f); r.assign(1200, 0.8f);
    process(loop, {a.get(), b.get()}, l, r);
    check(loop.sent[2][1210] == 1.0f, "the sum is clipped at full scale");
    l.assign(1200, 0.4f); r.assign(1200, 0.4f);
    process(loop, {a.get()}, l, r);
    check(a->problem().isEmpty(), "alone on the channel, nothing is shared");
}

static void stateRoundTrip() {
    Loopback loop(1000); auto e = external(loop);
    e->setReturnPort({1, false});
    e->setMeasured(700, 48000, 256);
    setParam(*e, stock::external::sendGain, -6);
    setParam(*e, stock::external::returnGain, 3);
    setParam(*e, stock::external::mix, 0.25);
    juce::MemoryBlock state; e->getStateInformation(state);
    auto copy = std::make_unique<stock::ExternalEffect>();
    copy->bindHardware(&loop.io);
    copy->prepareToPlay(48000, 512);
    copy->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    check(copy->sendPort().first == 2 && copy->sendPort().stereo, "send port saved");
    check(copy->returnPort().first == 1 && !copy->returnPort().stereo, "return port saved");
    check(copy->getLatencySamples() == 700 && copy->measurementStale(), "measurement saved, with the buffer it was taken at");
    check(std::abs(*copy->parameters.getRawParameterValue(stock::external::sendGain) + 6.0f) < 0.01f
          && std::abs(*copy->parameters.getRawParameterValue(stock::external::mix) - 0.25f) < 0.01f, "parameters saved");
    copy->prepareToPlay(96000, 512);
    check(copy->measuredSamples() == 1400, "the measurement follows the sample rate");
}

// Runs silence through a pinging effect until it finishes; returns the loudest sample it put out.
static double runPing(Loopback& loop, stock::ExternalEffect& e) {
    double heard = 0;
    for (int block = 0; block < 600; ++block) {
        std::vector<float> l(Loopback::block, 0.5f), r(Loopback::block, 0.5f);
        process(loop, {&e}, l, r);
        const auto state = e.pingState();
        if (state != stock::PingState::listening && state != stock::PingState::measuring) break;
        heard = std::max({heard, loudest(l), loudest(r)});
    }
    return heard;
}

static void pingFindsKnownDelay() {
    for (const int delay : {513, 1000, 4097}) {
        Loopback loop(delay); auto e = external(loop);
        e->startPing();
        check(e->pingState() == stock::PingState::listening && e->status() == "Measuring...", "a started ping says it is measuring");
        check(runPing(loop, *e) == 0.0, "the device is silent while it pings");
        check(e->pingState() == stock::PingState::done, "the click came back");
        check(e->collectPing(), "collecting the result changes the latency");
        check(e->measuredSamples() == delay && e->getLatencySamples() == delay, "the round trip is exact: " + std::to_string(delay));
        check(e->status() == "Latency: " + juce::String(delay) + " samples (" + juce::String(delay / 48.0, 1) + " ms)", "and is shown");
        loop.io.deviceBlock = 256;
        check(e->status() == "Measured at a different setting, ping again", "a new device buffer makes it stale");
    }
    Loopback loop(1000); auto e = external(loop);
    loop.hum = 0.004f;
    e->startPing(); runPing(loop, *e); e->collectPing();
    check(e->measuredSamples() == 1000, "a little hum does not disturb the measurement");
}

static void pingTimesOutOnSilence() {
    Loopback loop(1000); auto e = external(loop, 2, 2);   // inputs 3-4 hear nothing
    e->setMeasured(700, 48000, Loopback::block);
    e->startPing(); runPing(loop, *e); e->collectPing();
    check(e->pingState() == stock::PingState::noSignal && e->status() == "No signal came back", "silence times out");
    check(e->measuredSamples() == 700, "the old measurement is kept");
}

static void pingRefusesNoise() {
    for (const float noise : {0.3f, std::numeric_limits<float>::infinity()}) {
        Loopback loop(1000); auto e = external(loop);
        e->setMeasured(700, 48000, Loopback::block);
        loop.hum = noise;
        e->startPing(); runPing(loop, *e); e->collectPing();
        check(e->pingState() == stock::PingState::tooNoisy && e->status() == "Too much noise on the return", "noise is refused");
        check(e->measuredSamples() == 700, "the old measurement survives the noise");
    }
}

static void restartEndsPing() {
    Loopback loop(4097); auto e = external(loop);
    e->setMeasured(700, 48000, Loopback::block);
    for (const int blocksFirst : {0, 1, 9}) {
        e->startPing();
        for (int b = 0; b < blocksFirst; ++b) { std::vector<float> l(512, 0.0f), r(512, 0.0f); process(loop, {e.get()}, l, r); }
        e->prepareToPlay(48000, Loopback::block);
        check(e->pingState() == stock::PingState::noSignal, "a device restart ends the ping");
        e->collectPing();
        check(e->measuredSamples() == 700, "the old measurement survives a restart");
    }
}

static void pingAllocatesNothing() {
    Loopback loop(1000); auto e = external(loop);
    juce::AudioBuffer<float> buffer(2, Loopback::block);
    juce::MidiBuffer midi;
    e->startPing();
    std::size_t made = 0;
    for (int block = 0; block < 64; ++block) {
        buffer.clear();
        loop.begin(Loopback::block);
        const auto before = allocations;
        e->processBlock(buffer, midi);
        made += allocations - before;
        loop.end(Loopback::block);
    }
    check(made == 0 && e->pingState() == stock::PingState::done, "pinging allocates nothing on the audio thread");
}

static void alignmentAfterPing() {
    Loopback loop(1000);
    auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
    std::vector<PluginRackState> racks(2); PluginRackState master;
    PluginState state{stock::describe(stock::catalog[18]).createXml()->toString(), {}, false};
    racks[0].effects = {state};
    check(host.restore(racks, master, 48000).isEmpty(), "the device restores in a rack");
    auto* e = dynamic_cast<stock::ExternalEffect*>(runtime->racks[0].effects[0].processor.get());
    check(e != nullptr, "and is an External Audio Effect");
    if (e == nullptr) return;
    e->setSendPort({2, true}); e->setReturnPort({0, true});
    auto& hardware = runtime->hardware;
    hardware.inputs = loop.ins; hardware.outputs = loop.outs;
    hardware.inputCount = Loopback::channels; hardware.outputCount = Loopback::channels; hardware.deviceBlock = Loopback::block;
    std::array<std::vector<float>, 2> heard;
    const auto block = [&](bool click) {
        loop.begin(Loopback::block);
        hardware.newBlock();
        runtime->begin(Loopback::block, 120, true, 0);
        for (int t = 0; t < 2; ++t) {
            runtime->tracks[static_cast<std::size_t>(t)].clear();
            if (click) for (int c = 0; c < 2; ++c) runtime->tracks[static_cast<std::size_t>(t)].setSample(c, 0, 0.5f);
        }
        runtime->effectsAndAlign(Loopback::block);
        for (int t = 0; t < 2; ++t) for (int i = 0; i < Loopback::block; ++i)
            heard[static_cast<std::size_t>(t)].push_back(runtime->tracks[static_cast<std::size_t>(t)].getSample(0, i));
        loop.end(Loopback::block);
    };
    e->startPing();
    for (int b = 0; b < 64; ++b) block(false);
    host.poll();
    check(e->getLatencySamples() == 1000, "the host's poll applies the measurement");
    for (int b = 0; b < 4; ++b) block(false);
    for (auto& h : heard) h.clear();
    block(true);
    for (int b = 0; b < 5; ++b) block(false);
    for (std::size_t t = 0; t < 2; ++t) {
        bool aligned = true;
        for (std::size_t i = 0; i < heard[t].size(); ++i) aligned = aligned && std::abs(heard[t][i] - (i == 1000 ? 0.5f : 0.0f)) < 1.0e-6f;
        check(aligned, "track " + std::to_string(t + 1) + " lines up with the hardware return");
    }
}

// A project whose song plays one rack pattern, for exports.
struct ExportSong {
    std::unique_ptr<SessionProjectData> project = std::make_unique<SessionProjectData>();
    std::unique_ptr<ArrangementPlayback> song = std::make_unique<ArrangementPlayback>();
    WavExportOptions options;
    ExportSong() {
        check(project->channelRack.setStepOn(0, 0, 0, true), "program a kick");
        song->timeline.setLengthBars(1);
        timeline::Region region; region.row = timeline::rackRowBase; region.source = 0; region.start = 0; region.length = timeline::ticksPerBar;
        check(song->timeline.place(region), "place the pattern");
        project->timeline = song->timeline;
        for (int c = 0; c < project->channelRack.channelCount; ++c) {
            const auto& info = project->channelRack.info[static_cast<std::size_t>(c)];
            if (info.isBuiltin()) options.rackClips[static_cast<std::size_t>(c)] = rack::builtinClip(info.builtinId()).get();
        }
    }
    bool exports(const juce::File& file, juce::String& error, ToneEngine* engine = nullptr) {
        std::atomic<bool> never{false}; DrumSamplePointers drums{};
        return exportArrangementWav(file, *project, *song, drums, never, error, engine, options);
    }
};
static PluginState externalState(bool bypass = false) {
    return PluginState{stock::describe(stock::catalog[18]).createXml()->toString(), {}, bypass};
}
static juce::String refusal(const char* chain) {
    return juce::String(chain) + " has an External Audio Effect, which only runs on the audio device. Bypass it to render.";
}

static void exportRefusesActiveExternalEffect() {
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-external", ".wav");
    check(file.replaceWithText("keep me"), "an existing file");
    for (int where = 0; where < 5; ++where) {
        ExportSong s; juce::String error;
        const char* chain = "";
        if (where == 0) { s.project->plugins[0].effects = {externalState()}; chain = "Track 1"; }
        if (where == 1) { s.project->trackNames[1] = "Vocals"; s.project->plugins[1].effects = {externalState()}; chain = "Vocals"; }
        if (where == 2) { s.project->masterPlugins.effects = {externalState()}; chain = "Master"; }
        if (where == 3) { s.project->returnPlugins[0].effects = {externalState()}; chain = "Return A"; }
        if (where == 4) {
            s.project->buses[0].used = true; s.project->buses[0].name = "Drums";
            s.project->busPlugins[0].effects = {externalState()}; chain = "Drums";
        }
        check(!s.exports(file, error), std::string("export refuses a device on ") + chain);
        check(error == refusal(chain), "and names it: " + error.toStdString());
        check(file.loadFileAsString() == "keep me", "the existing file is unchanged");
    }
    file.deleteFile();
}

static void bypassedExternalEffectExports() {
    ExportSong s; juce::String error;
    s.project->plugins[0].effects = {externalState(true)};
    check(externalDeviceBlockingRender(*s.project, -1).isEmpty(), "a bypassed device blocks nothing");
    auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000);
    PluginHost host(*engine->plugins);
    check(host.restore(s.project->plugins, s.project->masterPlugins, s.project->returnPlugins, 48000).isEmpty(), "restore");
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-external", ".wav");
    check(s.exports(file, error, engine.get()) && file.getSize() > 1000, "and the song exports: " + error.toStdString());
    file.deleteFile();
}

static void renderChecksFollowWhatIsRendered() {
    auto project = std::make_unique<SessionProjectData>();
    project->plugins[0].effects = {externalState()};
    check(externalDeviceBlockingRender(*project, 1).isEmpty(), "freezing another track still works");
    check(externalDeviceBlockingRender(*project, 0) == refusal("Track 1"), "freezing this track does not");
    project->plugins[0] = {};
    project->masterPlugins.effects = {externalState()};
    check(externalDeviceBlockingRender(*project, -1, true).isEmpty(), "stems are taken before the Master, so it does not matter");
    check(externalDeviceBlockingRender(*project, 0).isEmpty(), "nor for a freeze");
    project->masterPlugins = {};
    InstrumentLayer layer; layer.effects = {externalState()};
    project->plugins[0].layers = {layer};
    check(externalDeviceBlockingRender(*project, -1) == refusal("Track 1"), "a device in a layer's FX counts too");
    check(sessionProjectFormatVersion >= 70, "projects with the device are format 70 or later");
}


// ---- Real-time export (hardware bounce) ----
static std::vector<std::vector<float>> readFloats(const juce::File& file) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> in(wav.createReaderFor(file.createInputStream().release(), true));
    std::vector<std::vector<float>> out;
    if (!in) return out;
    juce::AudioBuffer<float> buffer(static_cast<int>(in->numChannels), static_cast<int>(in->lengthInSamples));
    in->read(&buffer, 0, buffer.getNumSamples(), 0, true, true);
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        out.emplace_back(buffer.getReadPointer(c), buffer.getReadPointer(c) + buffer.getNumSamples());
    return out;
}

// The part of the app that plays the song for a real-time export: a live engine set up as the offline render sets its
// own, and a fake device thread that calls its callback in time, the way a sound card would.
struct LiveBounce {
    ExportSong s;
    std::unique_ptr<ToneEngine> engine = std::make_unique<ToneEngine>();
    RealtimeBounce bounce{48000.0};
    std::atomic<bool> stopDevice{false}, play{false};
    std::thread device;
    int blockFrames = 512, idleBlocks = 5, pauseMs = 1;
    explicit LiveBounce(bool metronome = false) {
        engine->prepare(48000);
        check(engine->setActiveTracks(s.project->trackCount()), "tracks");
        check(engine->prepareRackChannels(s.project->channelRack.channelCount), "rack channels");
        engine->bpm.store(s.project->bpm);
        engine->patternMode.store(2);
        for (std::size_t t = 0; t < static_cast<std::size_t>(s.project->trackCount()); ++t) engine->tracks[t].set(s.project->trackSettings[t]);
        auto live = std::make_shared<ArrangementPlayback>(*s.song);
        live->timeline.loopEnabled = false; live->timeline.tempo = s.project->bpm;
        check(engine->arrangementMailbox.publish(std::shared_ptr<const ArrangementPlayback>(live)), "publish the song");
        for (std::size_t c = 0; c < s.options.rackClips.size(); ++c) engine->rackSamples[c].store(s.options.rackClips[c]);
        engine->rackMailbox.publish(s.project->channelRack.snapshot());
        engine->masterControls.gain.store(s.project->masterGain);
        engine->recording.metronome.store(metronome);
        engine->timelineSeek.store(0);
        engine->bounce.store(&bounce.queue);
    }
    void startDevice() {
        device = std::thread([this] {
            juce::AudioBuffer<float> out(2, blockFrames);
            float* pointers[]{out.getWritePointer(0), out.getWritePointer(1)};
            for (int block = 0; !stopDevice.load(); ++block) {
                if (block == idleBlocks) engine->playing.store(true);
                out.clear();
                engine->audioDeviceIOCallbackWithContext(nullptr, 0, pointers, 2, blockFrames, {});
                std::this_thread::sleep_for(std::chrono::milliseconds(pauseMs));
            }
        });
    }
    void endDevice() { stopDevice.store(true); if (device.joinable()) device.join(); engine->bounce.store(nullptr); }
    ~LiveBounce() { endDevice(); }
};

static void realtimeExportMatchesOffline() {
    const auto offline = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-offline", ".wav");
    const auto realtime = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-realtime", ".wav");
    juce::String error;
    {
        ExportSong s;
        s.options.file.dither = false;
        check(s.exports(offline, error), "offline render: " + error.toStdString());
    }
    for (const bool metronome : {false, true}) {
        realtime.deleteFile();
        LiveBounce live(metronome);
        live.s.options.file.dither = false;
        live.s.options.realtime = &live.bounce;
        live.startDevice();
        error.clear();
        const bool ok = live.s.exports(realtime, error, live.engine.get());
        live.endDevice();
        check(ok, "real-time export: " + error.toStdString() + " (queued " + std::to_string(live.bounce.queue.frames.load())
            + ", playing " + std::to_string(live.engine->playing.load()) + ", position " + std::to_string(live.engine->timelinePosition.load()) + ")");
        if (!ok) continue;
        const auto a = readFloats(offline), b = readFloats(realtime);
        check(a.size() == 2 && b.size() == 2, "both files are stereo");
        if (a.size() != 2 || b.size() != 2) continue;
        check(a[0].size() == b[0].size(), std::string("same length: ") + std::to_string(a[0].size()) + " vs " + std::to_string(b[0].size()));
        bool same = a[0].size() == b[0].size(), sound = false;
        for (std::size_t c = 0; c < 2 && same; ++c)
            for (std::size_t i = 0; i < a[c].size(); ++i) { same = same && a[c][i] == b[c][i]; sound = sound || a[c][i] != 0.0f; }
        check(same, std::string("sample for sample the offline render") + (metronome ? " (click on in the app, not in the file)" : ""));
        check(sound, "and it is not silence");
    }
    offline.deleteFile(); realtime.deleteFile();
}

static void realtimeExportCancelsAndKeepsTheFile() {
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-realtime", ".wav");
    check(file.replaceWithText("keep me"), "an existing file");
    LiveBounce live;
    live.s.options.realtime = &live.bounce;
    live.pauseMs = 5;
    std::atomic<bool> cancel{false};
    live.startDevice();
    std::thread stopper([&] { std::this_thread::sleep_for(std::chrono::milliseconds(300)); cancel.store(true); });
    juce::String error; DrumSamplePointers drums{};
    const bool ok = exportArrangementWav(file, *live.s.project, *live.s.song, drums, cancel, error, live.engine.get(), live.s.options);
    stopper.join(); live.endDevice();
    check(!ok && error == "Export cancelled; existing file unchanged.", "cancelling ends the export: " + error.toStdString());
    check(file.loadFileAsString() == "keep me", "the existing file is unchanged");
    file.deleteFile();
}

static void realtimeExportRefusesWrongRate() {
    LiveBounce live;
    live.s.options.realtime = &live.bounce;
    live.s.options.file.sampleRate = 44100;
    juce::String error;
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-realtime", ".wav");
    check(!live.s.exports(file, error, live.engine.get()) && error.contains("48000"), "the file is written at the device's rate: " + error.toStdString());
    check(!file.exists(), "and nothing is written");
}

static void realtimeExportWithHardwareIsAllowed() {
    LiveBounce live;
    live.s.project->plugins[0].effects = {externalState()};
    live.s.options.realtime = &live.bounce;
    live.s.options.file.sampleRate = 44100;   // fails on the rate, which is checked after the device refusal would have been
    juce::String error;
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-realtime", ".wav");
    check(!live.s.exports(file, error, live.engine.get()) && !error.contains("only runs on the audio device"), "a hardware device does not stop a real-time export");
    file.deleteFile();
}

static void realtimeSourceReportsLostAudio() {
    std::atomic<bool> never{false};
    juce::AudioBuffer<float> got(2, 256);
    float* out[]{got.getWritePointer(0), got.getWritePointer(1)};
    std::vector<float> ramp(2000); for (std::size_t i = 0; i < ramp.size(); ++i) ramp[i] = static_cast<float>(i) * 1.0e-4f;
    const float* in[]{ramp.data(), ramp.data()};
    juce::String why;
    {   // delivers what the queue accepted, in order, then says it overran
        RealtimeBounce rb(48000.0, 1024);
        rb.queue.append(in, 2, 2000);
        bool inOrder = true;
        for (int block = 0; block < 4; ++block) {
            inOrder = inOrder && rb.pull(out, 256, never, "cancelled", why)
                && got.getSample(0, 255) == ramp[static_cast<std::size_t>(block * 256 + 255)];
        }
        check(inOrder, "the frames the queue accepted arrive in order");
        check(!rb.pull(out, 256, never, "cancelled", why) && why.contains("fell behind"), "then an overrun is reported: " + why.toStdString());
    }
    {   // the device stopped
        RealtimeBounce rb(48000.0, 1024);
        rb.queue.append(in, 2, 100); rb.queue.done.store(true);
        check(!rb.pull(out, 256, never, "cancelled", why) && why.contains("stopped or changed"), "a stopped device is reported: " + why.toStdString());
    }
    {   // a dropout counted by the device
        RealtimeBounce rb(48000.0, 1024);
        std::atomic<std::int64_t> count{0}; rb.dropouts = [&] { return count.load(); }; rb.begin(); count.store(1);
        check(!rb.pull(out, 256, never, "cancelled", why) && why.contains("dropped audio"), "a dropout is reported: " + why.toStdString());
    }
    {   // nothing arrives
        RealtimeBounce rb(48000.0, 1024); rb.stallLimit = std::chrono::milliseconds(30);
        check(!rb.pull(out, 256, never, "cancelled", why) && why.contains("No audio arrived"), "a stalled device is reported: " + why.toStdString());
    }
    {   // cancelling ends the wait
        RealtimeBounce rb(48000.0, 1024); std::atomic<bool> stop{true};
        check(!rb.pull(out, 256, stop, "cancelled", why) && why == "cancelled", "cancel ends the wait");
    }
}

static void bounceTapSkipsIdleAndDirectOutputs() {
    ToneEngine engine; engine.prepare(48000);
    RecordingQueue queue(48000.0, 2);
    engine.bounce.store(&queue);
    juce::AudioBuffer<float> out(2, 512);
    float* pointers[]{out.getWritePointer(0), out.getWritePointer(1)};
    engine.audioDeviceIOCallbackWithContext(nullptr, 0, pointers, 2, 512, {});
    check(queue.empty(), "an idle engine gives the export nothing");
    engine.playing.store(true);
    engine.audioDeviceIOCallbackWithContext(nullptr, 0, pointers, 2, 512, {});
    check(queue.frames.load() == 512, "a playing engine gives every frame");
    engine.bounce.store(nullptr);
}

static juce::StringArray items(const juce::ComboBox& box) {
    juce::StringArray out;
    for (int i = 0; i < box.getNumItems(); ++i) out.add(box.getItemText(i));
    return out;
}
static std::unique_ptr<stock::ExternalEditor> editorFor(stock::ExternalEffect& e) {
    return std::unique_ptr<stock::ExternalEditor>(dynamic_cast<stock::ExternalEditor*>(e.createEditorAndMakeActive()));
}

static void editorListsNoMainOutputsAsSends() {
    Loopback loop(1000); auto e = external(loop);
    auto editor = editorFor(*e);
    check(editor != nullptr, "the device has its own window");
    if (!editor) return;
    check(items(editor->sendMenu()) == juce::StringArray{"None", "3-4", "3", "4"}, "sends start at output 3");
    check(items(editor->returnMenu()) == juce::StringArray{"None", "1-2", "3-4", "1", "2", "3", "4"}, "returns start at input 1");
    check(editor->sendMenu().getText() == "3-4" && editor->returnMenu().getText() == "1-2", "the chosen channels are shown");
    editor->sendMenu().setSelectedItemIndex(3, juce::sendNotificationSync);
    check(e->sendPort().first == 3 && !e->sendPort().stereo, "choosing a send sets it");
    editor->returnMenu().setSelectedItemIndex(0, juce::sendNotificationSync);
    check(e->returnPort().first < 0, "None clears the return");
    loop.io.outputCount = 6;
    editor->refreshFromParameters();
    check(items(editor->sendMenu()).contains("5-6") && editor->sendMenu().getText() == "4", "the lists follow the device");
}

static void editorKeepsAbsentChannel() {
    Loopback loop(1000); auto e = external(loop, 6, 0);
    auto editor = editorFor(*e);
    if (!editor) { check(false, "window"); return; }
    check(editor->sendMenu().getText() == "7-8 (unavailable)", "an absent channel stays chosen: " + editor->sendMenu().getText().toStdString());
    check(editor->statusLine() == "Output 7 is not available", "and the window says why");
    check(e->sendPort().first == 6, "showing it does not change it");
}

static void editorPingDisabledWithoutPorts() {
    Loopback loop(1000); auto e = external(loop, -1, -1);
    auto editor = editorFor(*e);
    if (!editor) { check(false, "window"); return; }
    check(!editor->pingButton().isEnabled(), "no Ping without channels");
    e->setSendPort({2, true}); e->setReturnPort({0, true});
    editor->refreshFromParameters();
    check(editor->pingButton().isEnabled(), "Ping with both channels");
    editor->pingButton().onClick();
    editor->refreshFromParameters();
    check(e->pingState() == stock::PingState::listening, "Ping starts a ping");
    check(!editor->pingButton().isEnabled() && editor->statusLine() == "Measuring...", "and waits for it");
}

static void editorShowsMeasuredLatency() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    {
        Loopback loop(1000); auto e = external(loop);
        e->setMeasured(480, 48000, Loopback::block);
        auto editor = editorFor(*e);
        if (editor) {
            check(editor->statusLine() == "Latency: 480 samples (10.0 ms)", "the latency is shown");
            const auto bounds = editor->getLocalBounds();
            check(editor->getWidth() == 640 && bounds.contains(editor->sendMenu().getBounds())
                  && bounds.contains(editor->returnMenu().getBounds()) && bounds.contains(editor->pingButton().getBounds())
                  && !editor->sendMenu().getBounds().intersects(editor->returnMenu().getBounds())
                  && !editor->returnMenu().getBounds().intersects(editor->pingButton().getBounds()), "the controls are laid out inside the window");
            if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
                const auto file = juce::File(directory).getChildFile("external-ports.png");
                file.getParentDirectory().createDirectory(); file.deleteFile();
                juce::FileOutputStream out(file);
                juce::PNGImageFormat().writeImageToStream(editor->createComponentSnapshot(bounds, true, 1.0f), out);
            }
        } else check(false, "window");
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void deviceStartupPolicy() {
    struct Manager {
        struct Attempt { int input, output; const juce::XmlElement* saved; bool useDefaultOnFailure; };
        std::vector<Attempt> attempts;
        juce::String firstError, fallbackError;
        bool hasDevice{true}, fallbackHasDevice{true};
        juce::String initialise(int in, int out, const juce::XmlElement* saved, bool useDefaultOnFailure) {
            attempts.push_back({in, out, saved, useDefaultOnFailure});
            return attempts.size() == 1 ? firstError : fallbackError;
        }
        const Manager* getCurrentAudioDevice() const {
            const bool open = attempts.size() == 1 ? hasDevice : fallbackHasDevice;
            return open ? this : nullptr;
        }
    };
    Manager fresh;
    check(initialiseStartupAudio(fresh, nullptr).isEmpty() && fresh.attempts.size() == 1
          && fresh.attempts[0].input == 2 && fresh.attempts[0].output == 2,
          "fresh startup requests default stereo input and output");
    Manager rejected;
    rejected.firstError = "Input denied";
    check(initialiseStartupAudio(rejected, nullptr).isEmpty() && rejected.attempts.size() == 2
          && rejected.attempts[1].input == 0 && rejected.attempts[1].output == 2,
          "failed duplex opening retries output-only without showing the input error");
    Manager noDevice;
    noDevice.hasDevice = false;
    check(initialiseStartupAudio(noDevice, nullptr).isEmpty() && noDevice.attempts.size() == 2
          && noDevice.attempts[1].input == 0, "a successful return with no open device also retries");
    Manager noOutput;
    noOutput.firstError = "Input unavailable";
    noOutput.fallbackHasDevice = false;
    check(initialiseStartupAudio(noOutput, nullptr).isNotEmpty(), "no open output surfaces a startup error");
    Manager outputError;
    outputError.firstError = "Input unavailable";
    outputError.fallbackError = "Output denied";
    check(initialiseStartupAudio(outputError, nullptr) == "Output denied", "keep the output error after both attempts fail");

    juce::XmlElement saved("DEVICESETUP");
    saved.setAttribute("audioOutputDeviceName", "Interface output");
    saved.setAttribute("audioDeviceOutChans", "1100");
    Manager outOnly;
    check(initialiseStartupAudio(outOnly, &saved).isEmpty() && outOnly.attempts.size() == 1
          && outOnly.attempts[0].input == 0 && outOnly.attempts[0].saved == &saved,
          "restore saved output routing with the input device disabled");
    saved.setAttribute("audioInputDeviceName", "Interface input");
    saved.setAttribute("audioDeviceInChans", "100");
    Manager chosen;
    check(initialiseStartupAudio(chosen, &saved).isEmpty() && chosen.attempts.size() == 1
          && chosen.attempts[0].input == 2 && chosen.attempts[0].saved == &saved
          && chosen.attempts[0].useDefaultOnFailure,
          "restore the original input mask and request stereo if JUCE needs to use defaults");
}


static void deviceSettingsRoundTrip() {
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-device-settings", "");
    const auto file = folder.getChildFile("AudioDevice.xml");
    check(loadAudioDeviceSettings(file) == nullptr, "no file, no settings");
    juce::XmlElement setup("DEVICESETUP");
    setup.setAttribute("audioDeviceRate", 48000.0);
    setup.setAttribute("audioDeviceInChans", "11");
    check(saveAudioDeviceSettings(file, &setup), "settings are saved, creating the folder");
    const auto loaded = loadAudioDeviceSettings(file);
    check(loaded != nullptr && loaded->isEquivalentTo(&setup, false), "and read back unchanged");
    check(!saveAudioDeviceSettings(file, nullptr) && loadAudioDeviceSettings(file) != nullptr, "no state keeps the file");
    for (const char* damaged : {"", "not xml <<<", "<OTHER/>"}) {
        check(file.replaceWithText(damaged), "write a damaged file");
        check(loadAudioDeviceSettings(file) == nullptr, std::string("a damaged file is ignored: ") + damaged);
    }
    folder.deleteRecursively();
    check(audioDeviceSettingsFile().getFileName() == "AudioDevice.xml"
          && audioDeviceSettingsFile().getParentDirectory().getFileName() == "Alien Studio", "settings live beside the app's other files");
}

static void pingIgnoresAudioStillInFlight() {
    const auto feed = [](Loopback& loop, stock::ExternalEffect& e, std::vector<float> l) {
        auto r = l;
        process(loop, {&e}, l, r);
    };
    const auto pingExactly = [](Loopback& loop, stock::ExternalEffect& e, const char* what) {
        runPing(loop, e);
        e.collectPing();
        check(e.pingState() == stock::PingState::done && e.measuredSamples() == loop.delay,
              std::string(what) + ": measured " + std::to_string(e.measuredSamples()));
    };
    {
        Loopback loop(5000); auto e = external(loop);
        feed(loop, *e, std::vector<float>(20480, 0.8f));
        e->startPing();
        pingExactly(loop, *e, "ping while the chain was playing");
    }
    {
        Loopback loop(5000); auto e = external(loop);
        std::vector<float> hit(Loopback::block, 0.0f); hit[500] = 1.0f;
        feed(loop, *e, hit);
        e->startPing();
        pingExactly(loop, *e, "a hit sent just before the ping is not mistaken for the click");
    }
    const auto untilMeasuring = [&](Loopback& loop, stock::ExternalEffect& e) {
        e.startPing();
        for (int b = 0; b < 200 && e.pingState() != stock::PingState::measuring; ++b)
            feed(loop, e, std::vector<float>(Loopback::block, 0.0f));
    };
    {
        Loopback loop(5000); auto e = external(loop);
        untilMeasuring(loop, *e);
        loop.hum = std::numeric_limits<float>::quiet_NaN();
        feed(loop, *e, std::vector<float>(Loopback::block, 0.0f));
        loop.hum = 0.0f;
        pingExactly(loop, *e, "a glitch while waiting is not the click");
    }
    {
        Loopback loop(5000); auto e = external(loop);
        e->setMeasured(700, 48000, Loopback::block);
        untilMeasuring(loop, *e);
        loop.hum = 0.5f;
        feed(loop, *e, std::vector<float>(Loopback::block, 0.0f));
        e->collectPing();
        check(e->pingState() == stock::PingState::tooNoisy && e->measuredSamples() == 700,
              "an arrival sooner than the device buffer cannot be the click");
    }
}

static void analysisRendersWithoutMasterDevice() {
    ExportSong s; juce::String error;
    s.project->masterPlugins.effects = {externalState()};
    s.options.masterEffects = false;   // the mastering assistant listens before Master FX
    auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000);
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-external", ".wav");
    check(s.exports(file, error, engine.get()), "a render without Master FX ignores a Master device: " + error.toStdString());
    file.deleteFile();
}

static PluginState instrumentState(bool bypass = false) {
    return PluginState{stock::describeInstrument(stock::instrumentCatalog[0]).createXml()->toString(), {}, bypass};
}

static void stockInstrumentSlots() {
    {
        auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
        std::vector<PluginRackState> racks(2); PluginRackState master;
        racks[0].instrument = instrumentState();
        check(host.restore(racks, master, 48000).isEmpty(), "the External Instrument restores in the instrument slot");
        check(dynamic_cast<stock::ExternalInstrument*>(runtime->racks[0].instrument.processor.get()) != nullptr,
              "and is an External Instrument");
        check(runtime->hasInstrument(0), "so the track counts as having an instrument");
    }
    {
        auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
        std::vector<PluginRackState> racks(2); PluginRackState master;
        racks[0].effects = {instrumentState()};
        const auto errors = host.restore(racks, master, 48000);
        check(errors.isNotEmpty() && runtime->racks[0].effects[0].processor == nullptr, "an FX slot refuses it: " + errors.toStdString());
    }
    {
        auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
        std::vector<PluginRackState> racks(2); PluginRackState master;
        InstrumentLayer layer; layer.instrument = instrumentState();
        racks[0].layers = {layer};
        const auto errors = host.restore(racks, master, 48000);
        check(errors.contains("layer") && runtime->racks[0].layers[0].processor == nullptr, "a layer refuses it: " + errors.toStdString());
    }
    {
        auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
        const auto errors = host.restoreRackChannels({instrumentState()}, 48000);
        check(errors.contains("Channel Rack"), "a Channel Rack channel refuses it: " + errors.toStdString());
    }
    {
        auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
        std::vector<PluginRackState> racks(2); PluginRackState master;
        racks[0].instrument = externalState();   // a stock effect in the instrument slot stays refused
        check(host.restore(racks, master, 48000).isNotEmpty(), "an effect is still refused in the instrument slot");
    }
}

static std::unique_ptr<stock::ExternalInstrument> instrumentDevice(Loopback& loop, int ret = 0, bool stereo = true) {
    auto d = std::make_unique<stock::ExternalInstrument>();
    d->bindHardware(&loop.io);
    d->setRateAndBufferSizeDetails(48000, Loopback::block);
    d->prepareToPlay(48000, Loopback::block);
    d->setReturnPort({ret, stereo});
    return d;
}
// One block through an instrument with a constant level on the return (the loopback's hum).
static std::array<float, 2> instrumentHears(stock::ExternalInstrument& d, Loopback& loop) {
    juce::AudioBuffer<float> buffer(2, Loopback::block); juce::MidiBuffer midi;
    buffer.clear();
    loop.begin(Loopback::block);
    d.processBlock(buffer, midi);
    loop.end(Loopback::block);
    return {buffer.getSample(0, 100), buffer.getSample(1, 100)};
}

static void instrumentReturnRules() {
    {
        Loopback loop(1000); loop.hum = 0.3f; auto d = instrumentDevice(loop);
        const auto heard = instrumentHears(*d, loop);
        check(std::abs(heard[0] - 0.3f) < 1e-6f && std::abs(heard[1] - 0.3f) < 1e-6f, "a stereo return plays at unity");
        setParam(*d, stock::external::returnGain, 6.0);
        const auto louder = instrumentHears(*d, loop);
        check(std::abs(louder[0] - 0.3f * 1.99526f) < 1e-3f, "return gain applies");
    }
    {
        Loopback loop(1000); loop.hum = 0.3f; auto d = instrumentDevice(loop, 0, false);
        const auto heard = instrumentHears(*d, loop);
        check(std::abs(heard[0] - 0.3f) < 1e-6f && std::abs(heard[1] - 0.3f) < 1e-6f, "a mono return plays on both sides");
    }
    {
        Loopback loop(1000); loop.hum = std::numeric_limits<float>::quiet_NaN(); auto d = instrumentDevice(loop);
        const auto heard = instrumentHears(*d, loop);
        check(heard[0] == 0.0f && heard[1] == 0.0f, "a non-finite return is silence");
    }
    {
        Loopback loop(1000); loop.hum = 0.3f; auto d = instrumentDevice(loop, 6);
        const auto heard = instrumentHears(*d, loop);
        check(heard[0] == 0.0f && heard[1] == 0.0f, "a return channel the device lacks is silence");
        check(d->problem().contains("Input 7"), "and the device says which: " + d->problem().toStdString());
    }
    {
        Loopback loop(1000); loop.hum = 0.3f; auto d = instrumentDevice(loop, -1);
        const auto heard = instrumentHears(*d, loop);
        check(heard[0] == 0.0f && heard[1] == 0.0f, "no return chosen is silence");
    }
}

static void instrumentLinesUpWithDirectTrack() {
    Loopback loop(1000);
    auto runtime = std::make_unique<PluginRuntime>(); runtime->prepare(48000); PluginHost host(*runtime);
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].instrument = instrumentState();
    check(host.restore(racks, master, 48000).isEmpty(), "the instrument restores");
    auto* d = dynamic_cast<stock::ExternalInstrument*>(runtime->racks[0].instrument.processor.get());
    check(d != nullptr, "and is an External Instrument");
    if (d == nullptr) return;
    d->setReturnPort({0, true});
    auto& hardware = runtime->hardware;
    hardware.inputs = loop.ins; hardware.outputs = loop.outs;
    hardware.inputCount = Loopback::channels; hardware.outputCount = Loopback::channels; hardware.deviceBlock = Loopback::block;
    std::array<std::vector<float>, 2> heard;
    const auto block = [&](bool click) {
        loop.begin(Loopback::block);
        hardware.newBlock();
        runtime->begin(Loopback::block, 120, true, 0);
        runtime->tracks[1].clear();
        if (click) {
            for (int c = 0; c < 2; ++c) runtime->tracks[1].setSample(c, 0, 0.5f);   // the software track plays a click
            loop.out[2][0] = loop.out[3][0] = 0.5f;                                 // and the hardware synth plays one
        }
        runtime->instruments(Loopback::block);
        runtime->effectsAndAlign(Loopback::block);
        for (int t = 0; t < 2; ++t) for (int i = 0; i < Loopback::block; ++i)
            heard[static_cast<std::size_t>(t)].push_back(runtime->tracks[static_cast<std::size_t>(t)].getSample(0, i));
        loop.end(Loopback::block);
    };
    const auto clickAt = [&](std::size_t t, std::size_t at) {
        for (std::size_t i = 0; i < heard[t].size(); ++i) if (std::abs(heard[t][i] - (i == at ? 0.5f : 0.0f)) > 1e-6f) return false;
        return true;
    };
    block(true);
    for (int b = 0; b < 5; ++b) block(false);
    check(clickAt(0, 1000) && clickAt(1, 0), "the return arrives late, and the software track is not held back, before a measurement");
    d->setMeasured(1000, 48000, Loopback::block);
    host.poll();
    check(d->getLatencySamples() == 1000, "the measurement becomes the instrument's latency");
    for (int b = 0; b < 4; ++b) block(false);
    for (auto& h : heard) h.clear();
    block(true);
    for (int b = 0; b < 5; ++b) block(false);
    check(clickAt(0, 1000) && clickAt(1, 1000), "after a measurement the software track waits and both clicks line up");
}

static double renderMix(ToneEngine& e, int samples) {
    std::array<std::array<float, 256>, 4> buffers{};
    float* outs[]{buffers[0].data(), buffers[1].data(), buffers[2].data(), buffers[3].data()};
    double energy = 0;
    while (samples > 0) {
        const int n = std::min(samples, 256);
        e.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 4, n, {});
        for (int i = 0; i < n; ++i) energy += std::abs(buffers[0][static_cast<std::size_t>(i)]) + std::abs(buffers[1][static_cast<std::size_t>(i)]);
        samples -= n;
    }
    return energy;
}

static void instrumentSilencesTheInternalSynth() {
    auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000);
    PluginHost host(*engine->plugins);
    PianoRollPattern pattern;
    check(pattern.add(60, 0, pattern.loopSteps, 0.8f) != 0, "a held note");
    engine->pianoRollNotes[0].publish(pattern);
    engine->patternMode.store(1);
    engine->playing.store(true);
    check(renderMix(*engine, 4800) > 0.001, "the internal synth plays the note without the device");
    engine->playing.store(false); renderMix(*engine, 512);
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].instrument = instrumentState();
    check(host.restore(racks, master, 48000).isEmpty(), "the device restores on the playing engine");
    engine->playing.store(true);
    check(renderMix(*engine, 4800) == 0.0, "with the device in the instrument slot the internal synth is silent");
    engine->playing.store(false); renderMix(*engine, 512);
    racks[0].instrument = {};
    check(host.restore(racks, master, 48000).isEmpty(), "the device can be removed");
    engine->playing.store(true);
    check(renderMix(*engine, 4800) > 0.001, "removing the device brings the internal synth back");
}

// A stand-in for the track's MIDI output: records what a device sends, and has the "synth" answer a note-on on the return.
struct MidiProbe {
    struct Event { int note; float velocity; bool on; int offset; };
    std::vector<Event> events;
    HardwareIO::MidiPort::State state{HardwareIO::MidiPort::State::open};
    Loopback* loop{};
    bool respond{true};
    static HardwareIO::MidiPort::State stateOf(void* context, int) noexcept { return static_cast<MidiProbe*>(context)->state; }
    static void noteOf(void* context, int, int note, float velocity, bool on, int offset) noexcept {
        auto& probe = *static_cast<MidiProbe*>(context);
        probe.events.push_back({note, velocity, on, offset});
        if (on && probe.respond && probe.loop != nullptr) probe.loop->out[2][static_cast<std::size_t>(offset)] = probe.loop->out[3][static_cast<std::size_t>(offset)] = 0.25f;
    }
    void attach(Loopback& l) { loop = &l; l.io.midi = {&stateOf, &noteOf, this}; }
};

static void runInstrument(Loopback& loop, stock::ExternalInstrument& d, int blocks) {
    for (int b = 0; b < blocks; ++b) instrumentHears(d, loop);
}

static void instrumentPing() {
    for (const int delay : {1000, 4097}) {
        Loopback loop(delay); MidiProbe probe; probe.attach(loop);
        auto d = instrumentDevice(loop); d->bindTrack(0);
        d->startPing();
        runInstrument(loop, *d, 64);
        d->collectPing();
        const auto name = "delay " + std::to_string(delay) + ": ";
        check(d->pingState() == stock::PingState::done && d->measuredSamples() == delay, name + "the ping measures the round trip to the sample, got " + std::to_string(d->measuredSamples()));
        check(probe.events.size() == 2 && probe.events[0].on && !probe.events[1].on, name + "one note-on then one note-off");
        if (probe.events.size() == 2)
            check(probe.events[0].note == 60 && std::lround(probe.events[0].velocity * 127.0f) == 100 && probe.events[1].note == 60, name + "C3 at velocity 100");
    }
    {   // nothing comes back: the ping gives up, keeps the old value and still ends the note
        Loopback loop(1000); MidiProbe probe; probe.attach(loop); probe.respond = false;
        auto d = instrumentDevice(loop); d->bindTrack(0);
        d->setMeasured(700, 48000, Loopback::block);
        d->startPing();
        runInstrument(loop, *d, 260);
        check(d->pingState() == stock::PingState::noSignal && d->measuredSamples() == 700, "silence: no signal, old latency kept");
        check(probe.events.size() == 2 && !probe.events[1].on, "silence: the note is ended");
    }
    {   // no MIDI output set on the track
        Loopback loop(1000); MidiProbe probe; probe.attach(loop); probe.state = HardwareIO::MidiPort::State::none;
        auto d = instrumentDevice(loop); d->bindTrack(0);
        check(d->status().contains("No MIDI output"), "no output: the device says so: " + d->status().toStdString());
        d->startPing(); runInstrument(loop, *d, 5);
        check(d->pingState() == stock::PingState::idle && probe.events.empty(), "no output: the ping is refused, sends nothing and leaves no failed result");
    }
    {
        Loopback loop(1000); MidiProbe probe; probe.attach(loop); probe.state = HardwareIO::MidiPort::State::missing;
        auto d = instrumentDevice(loop); d->bindTrack(0);
        check(d->status().contains("MIDI port not available"), "a port that is gone: " + d->status().toStdString());
    }
    {   // the audio device restarts while the note is held
        Loopback loop(1000); MidiProbe probe; probe.attach(loop);
        auto d = instrumentDevice(loop); d->bindTrack(0);
        d->startPing();
        for (int b = 0; b < 120 && probe.events.empty(); ++b) runInstrument(loop, *d, 1);
        check(probe.events.size() == 1 && probe.events[0].on, "the note is sounding");
        d->prepareToPlay(48000, Loopback::block);
        check(d->pingState() == stock::PingState::noSignal, "a restart ends the ping as failed");
        runInstrument(loop, *d, 1);
        check(probe.events.size() == 2 && !probe.events[1].on, "and the next block ends the note");
    }
}

static void playedNoteReachesThePortOnce() {
    auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000);
    PluginHost host(*engine->plugins);
    std::vector<PluginRackState> racks(2); PluginRackState master;
    racks[0].instrument = instrumentState();
    check(host.restore(racks, master, 48000).isEmpty(), "the device restores");
    auto* d = dynamic_cast<stock::ExternalInstrument*>(engine->plugins->racks[0].instrument.processor.get());
    if (d == nullptr) { check(false, "the device is there"); return; }
    check(d->problem().contains("No MIDI output"), "with no output set the device says so: " + d->problem().toStdString());
    engine->tracks[0].setMidiOutput({"dev", "Synth", 3});
    engine->midiOutputs[0].setEnabled(true);
    check(d->problem() == "Choose a return input", "with an open output only the missing return is left: " + d->problem().toStdString());
    PianoRollPattern pattern;
    check(pattern.add(60, 0, pattern.loopSteps, 0.8f) != 0, "a held note");
    engine->pianoRollNotes[0].publish(pattern);
    engine->patternMode.store(1); engine->playing.store(true);
    renderMix(*engine, 2400);
    int noteOns = 0; MidiOutputPipe::Event event;
    while (engine->midiOutputs[0].popCompleted(event)) if (event.bytes[0] == 0x92 && event.bytes[1] == 60 && event.bytes[2] > 0) ++noteOns;
    check(noteOns == 1, "the played note reaches the port exactly once: " + std::to_string(noteOns));
    engine->midiOutputs[0].setEnabled(false);
    check(d->problem().contains("MIDI port not available"), "a closed port is reported");
}

static std::unique_ptr<stock::ExternalInstrumentEditor> instrumentEditorFor(stock::ExternalInstrument& d) {
    return std::unique_ptr<stock::ExternalInstrumentEditor>(dynamic_cast<stock::ExternalInstrumentEditor*>(d.createEditorAndMakeActive()));
}

static void instrumentWindow() {
    Loopback loop(1000); MidiProbe probe; probe.attach(loop);
    auto d = instrumentDevice(loop, -1); d->bindTrack(0);
    stock::ExternalInstrument::midiLabel = [](int track) { return track == 0 ? juce::String("Synth, channel 3") : juce::String(); };
    auto editor = instrumentEditorFor(*d);
    check(editor != nullptr, "the instrument has its own window");
    if (!editor) { stock::ExternalInstrument::midiLabel = nullptr; return; }
    check(items(editor->returnMenu()) == juce::StringArray{"None", "1-2", "3-4", "1", "2", "3", "4"}, "returns start at input 1");
    check(!editor->pingButton().isEnabled(), "no Ping without a return");
    editor->returnMenu().setSelectedItemIndex(1, juce::sendNotificationSync);
    check(d->returnPort().first == 0 && d->returnPort().stereo, "choosing a return sets it");
    editor->refreshFromParameters();
    check(editor->pingButton().isEnabled(), "Ping with a return");
    check(editor->midiLine() == "MIDI out: Synth, channel 3", "the window shows the track's MIDI output: " + editor->midiLine().toStdString());
    probe.state = HardwareIO::MidiPort::State::none;
    editor->refreshFromParameters();
    check(editor->statusLine() == "No MIDI output set on this track", "and says when there is none: " + editor->statusLine().toStdString());
    probe.state = HardwareIO::MidiPort::State::open;
    editor->pingButton().onClick();
    editor->refreshFromParameters();
    check(!editor->pingButton().isEnabled() && editor->statusLine() == "Measuring...", "Ping starts and waits");
    stock::ExternalInstrument::midiLabel = nullptr;
}

static void exportRefusesAnInstrument() {
    ExportSong s;
    s.project->plugins[1].instrument = instrumentState();
    s.project->trackNames[1] = "Hardware synth";
    check(externalDeviceBlockingRender(*s.project, -1) == "Hardware synth has an External Instrument, which only runs on the audio device. Bypass it to render.",
          "an active instrument stops the export and is named: " + externalDeviceBlockingRender(*s.project, -1).toStdString());
    juce::String error;
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-external", ".wav");
    check(!s.exports(file, error) && error.contains("External Instrument"), "the export refuses: " + error.toStdString());
    check(externalDeviceBlockingRender(*s.project, 1).isNotEmpty() && externalDeviceBlockingRender(*s.project, 0).isEmpty(),
          "a freeze refuses only for the track that holds it");
    s.options.stems = true;
    check(!s.exports(file, error) && error.contains("External Instrument"), "stems refuse too");
    s.project->plugins[1].instrument.bypass = true;
    check(externalDeviceBlockingRender(*s.project, -1).isEmpty(), "a bypassed instrument does not stop an export");
    s.project->plugins[1].instrument.bypass = false;
    s.project->trackSettings[1].freezeScene = 0;
    check(externalDeviceBlockingRender(*s.project, -1).isEmpty(), "a frozen track's chain is not rendered");
    file.deleteFile();
}

struct FakeTransport : juce::AudioPlayHead {
    bool playing{};
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setIsPlaying(playing); return p; }
};

static void pingRefusedWhilePlaying() {
    {   // the track's own notes would be taken for the return
        Loopback loop(1000); MidiProbe probe; probe.attach(loop); FakeTransport transport; transport.playing = true;
        auto d = instrumentDevice(loop); d->bindTrack(0); d->setPlayHead(&transport);
        d->startPing(); runInstrument(loop, *d, 5);
        check(d->pingState() == stock::PingState::transportBusy && probe.events.empty(), "no ping while the song plays, and no note is sent");
        check(d->status() == "Stop playback to measure", "and the device says so: " + d->status().toStdString());
    }
    {   // playback starts while the note is held
        Loopback loop(1000); MidiProbe probe; probe.attach(loop); FakeTransport transport;
        auto d = instrumentDevice(loop); d->bindTrack(0); d->setPlayHead(&transport);
        d->startPing();
        for (int b = 0; b < 120 && probe.events.empty(); ++b) runInstrument(loop, *d, 1);
        check(probe.events.size() == 1 && probe.events[0].on, "the note is sounding");
        transport.playing = true;
        runInstrument(loop, *d, 1);
        check(d->pingState() == stock::PingState::transportBusy, "starting playback ends the ping");
        check(probe.events.size() == 2 && !probe.events[1].on, "and ends the note");
        transport.playing = false;
        d->startPing();
        runInstrument(loop, *d, 64);
        d->collectPing();
        check(d->pingState() == stock::PingState::done && d->measuredSamples() == 1000, "a ping after stopping works");
    }
}

static void instrumentSaysWhyItIsSilent() {
    Loopback loop(1000);
    auto d = instrumentDevice(loop, -1);
    check(d->problem() == "Choose a return input", "a new instrument says it has no return: " + d->problem().toStdString());
    d->setReturnPort({0, true});
    check(d->problem().isEmpty(), "and stops once one is chosen");
}

static void instrumentStateRoundTrips() {
    Loopback loop(1000);
    auto a = instrumentDevice(loop, 2, false);
    a->setMeasured(777, 48000, Loopback::block);
    setParam(*a, stock::external::offset, 5.0);
    juce::MemoryBlock bytes; a->getStateInformation(bytes);
    auto b = std::make_unique<stock::ExternalInstrument>();
    b->setRateAndBufferSizeDetails(48000, Loopback::block); b->prepareToPlay(48000, Loopback::block);
    b->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    check(b->returnPort().first == 2 && !b->returnPort().stereo && b->measuredSamples() == 777, "the return and the measurement are saved");
    check(b->getLatencySamples() == 777 + 240, "and so is the offset, in the latency: " + std::to_string(b->getLatencySamples()));
}

static void fieldStationFaces() {
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    ui::stationFaces = true;
    const auto shoot = [](juce::Component& editor, const char* name) {
        if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {
            const auto image = editor.createComponentSnapshot(editor.getLocalBounds());
            juce::File file(juce::File(directory).getChildFile(juce::String(name) + "-graphite.png"));
            file.deleteFile();
            juce::FileOutputStream out(file);
            juce::PNGImageFormat().writeImageToStream(image, out);
        }
    };
    {
        Loopback loop(1000); auto e = external(loop, -1, -1);
        std::unique_ptr<juce::AudioProcessorEditor> made(e->createEditorAndMakeActive());
        auto* face = dynamic_cast<stock::UmbilicalEditor*>(made.get());
        check(face != nullptr, "the External Audio Effect opens as Umbilical");
        if (face != nullptr) {
            check(!face->pingButton().isEnabled(), "no Ping without channels");
            face->sendMenu().setSelectedItemIndex(1, juce::sendNotificationSync);
            face->returnMenu().setSelectedItemIndex(1, juce::sendNotificationSync);
            check(e->sendPort().first == 2 && e->returnPort().first == 0, "its menus choose the channels");
            check(face->pingButton().isEnabled(), "Ping with both channels");
            face->pingButton().onClick();
            face->tick();
            check(face->statusLine() == "Measuring...", "Ping starts a measurement");
            const auto bounds = face->getLocalBounds();
            check(bounds.contains(face->sendMenu().getBounds()) && bounds.contains(face->pingButton().getBounds())
                  && !face->sendMenu().getBounds().intersects(face->returnMenu().getBounds())
                  && !face->returnMenu().getBounds().intersects(face->pingButton().getBounds()), "the controls fit");
            shoot(*face, "umbilical");
        }
    }
    {
        Loopback loop(1000); auto d = instrumentDevice(loop);
        std::unique_ptr<juce::AudioProcessorEditor> made(d->createEditorAndMakeActive());
        auto* face = dynamic_cast<stock::RemoteCraftEditor*>(made.get());
        check(face != nullptr, "the External Instrument opens as Remote Craft");
        if (face != nullptr) {
            face->returnMenu().setSelectedItemIndex(0, juce::sendNotificationSync);
            check(d->returnPort().first < 0 && !face->pingButton().isEnabled(), "None clears the return and Ping waits");
            face->returnMenu().setSelectedItemIndex(1, juce::sendNotificationSync);
            check(face->pingButton().isEnabled(), "Ping with a return channel");
            shoot(*face, "remote-craft");
        }
    }
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    hardwareViewRefusesMainOutputs();
    mixStaysOnOutputsOneAndTwo();
    sendLandsOnChosenChannelsOnly();
    returnReplacesSignalAtFullMix();
    dryIsAlignedWithReturn();
    latencyIsClamped();
    missingChannelsAreSilentAndNamed();
    hostileAudioStaysFinite();
    sharedSendSumsAndIsReported();
    stateRoundTrip();
    pingFindsKnownDelay();
    pingTimesOutOnSilence();
    pingRefusesNoise();
    restartEndsPing();
    pingAllocatesNothing();
    alignmentAfterPing();
    exportRefusesActiveExternalEffect();
    bypassedExternalEffectExports();
    renderChecksFollowWhatIsRendered();
    editorListsNoMainOutputsAsSends();
    editorKeepsAbsentChannel();
    editorPingDisabledWithoutPorts();
    fieldStationFaces();
        editorShowsMeasuredLatency();
    deviceStartupPolicy();
    deviceSettingsRoundTrip();
    stockInstrumentSlots();
    instrumentReturnRules();
    instrumentLinesUpWithDirectTrack();
    instrumentSilencesTheInternalSynth();
    instrumentPing();
    playedNoteReachesThePortOnce();
    instrumentWindow();
    exportRefusesAnInstrument();
    pingRefusedWhilePlaying();
    instrumentSaysWhyItIsSilent();
    instrumentStateRoundTrips();
    pingIgnoresAudioStillInFlight();
    analysisRendersWithoutMasterDevice();
    realtimeExportMatchesOffline();
    realtimeExportCancelsAndKeepsTheFile();
    realtimeExportRefusesWrongRate();
    realtimeExportWithHardwareIsAllowed();
    realtimeSourceReportsLostAudio();
    bounceTapSkipsIdleAndDirectOutputs();
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("External device tests passed.");
    return 0;
}
