// B7 / roadmap 8.2 part 2: a real VST3 (AlienTestPlugin) hosted out-of-process through
// SandboxTransport + AlienPluginWorker. Arguments from CTest: worker executable, VST3 bundle.
#include "PluginHost.h"
#include "SandboxPlugin.h"
#include "PluginScan.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <thread>

using namespace alien;

static int failures = 0;
static void check(bool ok, const juce::String& what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; ++failures; }
}

static juce::PluginDescription scanDescription(const juce::File& workerUnused, const juce::File& bundle) {
    juce::ignoreUnused(workerUnused);
    juce::AudioPluginFormatManager formats;
    addHostingFormats(formats);
    juce::OwnedArray<juce::PluginDescription> types;
    for (int i = 0; i < formats.getNumFormats(); ++i) {
        auto* format = formats.getFormat(i);
        if (format == nullptr || format->getName() != "VST3") continue;
        format->findAllTypesForFile(types, bundle.getFullPathName());
    }
    return types.isEmpty() ? juce::PluginDescription{} : *types.getFirst();
}

static PluginState stateFrom(const juce::PluginDescription& d) {
    PluginState state;
    if (auto xml = d.createXml()) state.descriptionXml = xml->toString();
    return state;
}

static void clearTestBehaviour() {
   #if JUCE_WINDOWS
    _putenv_s("ALIEN_TEST_PLUGIN", "");
   #else
    setenv("ALIEN_TEST_PLUGIN", "", 1);
   #endif
}

static void setTestBehaviour(const char* value) {
   #if JUCE_WINDOWS
    _putenv_s("ALIEN_TEST_PLUGIN", value);
   #else
    setenv("ALIEN_TEST_PLUGIN", value, 1);
   #endif
}

// Part 5: a worker that really crashes (the test plugin crashes from its 4th block, in every worker
// process) is replaced and given back the state it had, and audio flows again without the host stopping.
static void testCrashRestoresState(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;

    // Start with a non-default state (gain 0.5, tone 0.5, mix 1) so a restart that forgot it would sound different.
    juce::MemoryBlock saved;
    {
        juce::MemoryOutputStream out(saved, false);
        out.writeInt(0x41545031);
        out.writeFloat(0.5f); out.writeFloat(0.5f); out.writeFloat(1.0f);
    }
    auto initial = stateFrom(description);
    initial.stateBase64 = saved.toBase64Encoding();

    setTestBehaviour("crash-process=3");
    juce::String error;
    auto plugin = instantiateSandboxedPlugin(initial, false, 44100.0, worker, error);
    clearTestBehaviour();
    check(plugin != nullptr, "recovery test load: " + error);
    auto* sandboxed = plugin ? dynamic_cast<SandboxedPlugin*>(plugin.get()) : nullptr;
    if (sandboxed == nullptr) return;

    juce::AudioBuffer<float> buffer(2, PluginRuntime::blockSize);
    juce::MidiBuffer midi;
    const auto fill = [&] {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < PluginRuntime::blockSize; ++i) buffer.setSample(c, i, 0.2f);
    };
    for (int i = 0; i < 200 && !sandboxed->supervisor()->hostPort()->isAvailable(); ++i) {
        sandboxed->service();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    fill();
    plugin->processBlock(buffer, midi);
    const float before = buffer.getSample(0, 0);

    // Run until the plugin crashes and the replacement is serving again (the crash is the 4th block).
    const auto deadline = juce::Time::getMillisecondCounter() + 30000;
    while (sandboxed->restartCount() < 1 && !sandboxed->hasFailed() && juce::Time::getMillisecondCounter() < deadline) {
        fill();
        plugin->processBlock(buffer, midi);
        sandboxed->service();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(sandboxed->restartCount() >= 1, "crashed worker was replaced");
    check(!sandboxed->hasFailed(), "slot is not given up after one crash");
    for (int i = 0; i < 400 && !sandboxed->supervisor()->hostPort()->isAvailable(); ++i) {
        sandboxed->service();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(sandboxed->supervisor()->hostPort()->isAvailable(), "replacement worker serves audio");
    fill();
    plugin->processBlock(buffer, midi);
    check(std::fabs(buffer.getSample(0, 0) - before) < 1e-5f,
          "replacement worker has the plugin's state (got " + juce::String(buffer.getSample(0, 0)) + ", expected " + juce::String(before) + ")");
    juce::MemoryBlock now;
    plugin->getStateInformation(now);
    check(now.getSize() > 0, "state is available for saving after a restart");
    plugin.reset();
}

// Part 3: the test plugin as a synth (its bundle is built as an effect, so the description is marked as an
// instrument here, which is all the host looks at). Its notes must arrive sample-accurately and its note-offs must end them.
static PluginState instrumentState(const juce::PluginDescription& scanned) {
    auto description = scanned;
    description.isInstrument = true;
    return stateFrom(description);
}

static float peak(const juce::AudioBuffer<float>& buffer, int from, int to) {
    float result = 0.0f;
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        for (int i = from; i < to; ++i) result = std::max(result, std::fabs(buffer.getSample(c, i)));
    return result;
}

static bool waitAvailable(SandboxedPlugin& plugin) {
    for (int i = 0; i < 600 && !plugin.supervisor()->hostPort()->isAvailable(); ++i) {
        plugin.service();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return plugin.supervisor()->hostPort()->isAvailable();
}

static void testInstrumentMidi(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;

    setTestBehaviour("instrument");
    juce::String error;
    auto plugin = instantiateSandboxedPlugin(instrumentState(description), true, 44100.0, worker, error);
    clearTestBehaviour();
    check(plugin != nullptr, "sandboxed instrument load: " + error);
    auto* sandboxed = plugin ? dynamic_cast<SandboxedPlugin*>(plugin.get()) : nullptr;
    if (sandboxed == nullptr) return;
    check(plugin->acceptsMidi(), "a sandboxed instrument accepts MIDI");
    check(plugin->getTotalNumOutputChannels() == 2, "and has a stereo output");
    check(waitAvailable(*sandboxed), "instrument worker serves audio");

    const int n = PluginRuntime::blockSize;
    juce::AudioBuffer<float> buffer(2, n);
    juce::MidiBuffer midi;
    const auto run = [&] { plugin->processBlock(buffer, midi); };

    buffer.clear(); run();
    check(peak(buffer, 0, n) < 1.0e-6f, "an instrument with no notes is silent");

    // The note starts 200 samples into the block: nothing before it, sound after it.
    midi.clear(); midi.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100), 200);
    buffer.clear(); run();
    check(peak(buffer, 0, 200) < 1.0e-6f, "nothing sounds before the note's sample position");
    check(peak(buffer, 220, n) > 0.05f, "the note sounds from its position on");
    check(midi.isEmpty(), "the host's MIDI buffer is left empty (no MIDI is passed back)");

    midi.clear();
    for (int i = 0; i < 10; ++i) { buffer.clear(); run(); }
    check(peak(buffer, 0, n) > 0.2f, "the note holds while no note-off arrives");

    midi.addEvent(juce::MidiMessage::noteOff(1, 69), 0);
    for (int i = 0; i < 12; ++i) { buffer.clear(); run(); midi.clear(); }
    check(peak(buffer, 0, n) < 0.05f, "the note-off ends it");
    check(sandboxed->droppedMidiEvents() == 0, "no MIDI event was dropped");

    // Many events in one block (a controller sweep) all arrive; the instrument keeps running.
    midi.clear();
    for (int i = 0; i < 300; ++i) midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, i % 128), i);
    buffer.clear(); run();
    check(!sandboxed->hasFailed(), "a busy block does not fail the slot");
    plugin.reset();
}

// A worker that crashes while a note is held: the replacement never saw the note-on, so it must not be left
// with a stuck note, and the first block after the restart opens with all-notes-off.
static void testInstrumentCrashLeavesNoStuckNote(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;

    setTestBehaviour("instrument,crash-process=30");
    juce::String error;
    auto plugin = instantiateSandboxedPlugin(instrumentState(description), true, 44100.0, worker, error);
    clearTestBehaviour();
    check(plugin != nullptr, "instrument recovery test load: " + error);
    auto* sandboxed = plugin ? dynamic_cast<SandboxedPlugin*>(plugin.get()) : nullptr;
    if (sandboxed == nullptr) return;
    check(waitAvailable(*sandboxed), "instrument worker serves audio before the crash");

    const int n = PluginRuntime::blockSize;
    juce::AudioBuffer<float> buffer(2, n);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 0);
    const auto deadline = juce::Time::getMillisecondCounter() + 30000;
    while (sandboxed->restartCount() < 1 && !sandboxed->hasFailed() && juce::Time::getMillisecondCounter() < deadline) {
        buffer.clear();
        plugin->processBlock(buffer, midi);
        midi.clear();   // the note stays held: no note-off is ever sent
        sandboxed->service();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(sandboxed->restartCount() >= 1, "the crashed instrument worker was replaced");
    check(waitAvailable(*sandboxed), "the replacement instrument serves audio");
    float loudest = 0.0f;
    for (int i = 0; i < 4; ++i) { buffer.clear(); plugin->processBlock(buffer, midi); loudest = std::max(loudest, peak(buffer, 0, n)); }
    check(loudest < 1.0e-6f, "the replacement has no stuck note (peak " + juce::String(loudest) + ")");
    plugin.reset();
}

static void testLoadAndProcess(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    check(description.name == "Alien Test Plugin" && description.pluginFormatName == "VST3",
          "test plugin description: " + description.name + " / " + description.pluginFormatName);
    if (description.name.isEmpty()) return;

    juce::String error;
    auto plugin = instantiateSandboxedPlugin(stateFrom(description), false, 44100.0, worker, error);
    check(plugin != nullptr, "sandboxed load: " + error);
    if (plugin == nullptr) return;

    auto* sandboxed = dynamic_cast<SandboxedPlugin*>(plugin.get());
    check(sandboxed != nullptr, "factory returns SandboxedPlugin");
    if (sandboxed == nullptr) return;

    // Watchdog must see a healthy worker before audio is available.
    for (int i = 0; i < 200 && !sandboxed->supervisor()->hostPort()->isAvailable(); ++i) {
        sandboxed->service();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    check(sandboxed->supervisor()->hostPort()->isAvailable(), "worker HostPort available after load");

    // Default AlienTestPlugin applies tone=0.5 with mix=1 → output = input * 0.75 (see TestPluginCore).
    constexpr float pluginScale = 0.75f;
    juce::AudioBuffer<float> buffer(2, PluginRuntime::blockSize);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < PluginRuntime::blockSize; ++i)
            buffer.setSample(c, i, 0.25f * static_cast<float>((i % 16) + 1));
    const float in0 = buffer.getSample(0, 0);
    juce::MidiBuffer midi;
    plugin->processBlock(buffer, midi);
    check(std::fabs(buffer.getSample(0, 0) - in0 * pluginScale) < 1e-5f,
          "first sample processed in the worker (got " + juce::String(buffer.getSample(0, 0)) + ")");
    check(sandboxed->supervisor()->hostPort()->stats().exchanged >= 1,
          "HostPort recorded at least one successful exchange");
    check(!sandboxed->hasFailed(), "worker still healthy after processBlock");

    // A few more blocks + service polls (message-thread path).
    for (int n = 0; n < 20; ++n) {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < PluginRuntime::blockSize; ++i)
                buffer.setSample(c, i, 0.1f * static_cast<float>(c + 1));
        plugin->processBlock(buffer, midi);
        if ((n % 5) == 0) sandboxed->service();
        check(std::fabs(buffer.getSample(0, 0) - 0.1f * pluginScale) < 1e-5f
                  && std::fabs(buffer.getSample(1, 0) - 0.2f * pluginScale) < 1e-5f,
              "block " + juce::String(n) + " processed in the worker");
    }
    check(sandboxed->supervisor()->hostPort()->stats().exchanged >= 21,
          "exchanges accumulated across blocks");
    check(!sandboxed->hasFailed(), "worker healthy after several blocks");
    plugin.reset();
}

// PARITY-38 part 6: the window is opened by the worker, where the plug-in is.
static void testEditorWindow(const juce::File& worker, const juce::File& bundle) {
   #if JUCE_WINDOWS
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;
    for (const char* behaviour : {"", "throw-editor"}) {
        setTestBehaviour(behaviour);
        juce::String error;
        auto plugin = instantiateSandboxedPlugin(stateFrom(description), false, 44100.0, worker, error);
        clearTestBehaviour();
        auto* sandboxed = dynamic_cast<SandboxedPlugin*>(plugin.get());
        check(sandboxed != nullptr, "editor test load: " + error);
        if (sandboxed == nullptr) return;
        plugin->prepareToPlay(44100.0, PluginRuntime::blockSize);
        const bool throwing = juce::String(behaviour) == "throw-editor";
        check(sandboxed->showEditor(0, error) != throwing && error.isEmpty() != throwing,
              (throwing ? "an editor that throws is reported: " : "the worker opens the editor: ") + error);
        if (!throwing) check(sandboxed->showEditor(0, error), "and shows it again: " + error);
        juce::AudioBuffer<float> buffer(2, PluginRuntime::blockSize);
        juce::MidiBuffer midi;
        for (int i = 0; i < buffer.getNumSamples(); ++i) { buffer.setSample(0, i, 0.4f); buffer.setSample(1, i, 0.4f); }
        plugin->setNonRealtime(true);
        plugin->processBlock(buffer, midi);
        check(std::abs(buffer.getSample(0, 0) - 0.3f) < 1.0e-5f && !sandboxed->hasFailed(), "audio still runs with it open");
    }
   #else
    juce::ignoreUnused(worker, bundle);
   #endif
}

// ---- PLUG-01: one deadline for the whole audio callback ---------------------------------------------
static constexpr int smallBlock = 64;
static constexpr double smallRate = 48000.0;
static constexpr std::int64_t smallPeriod = 1333;   // 64 frames at 48 kHz, in microseconds

static void testDeadlineRules() {
    CallbackDeadline deadline;
    check(!deadline.running(), "no deadline before the first callback");
    deadline.begin(smallBlock, smallRate, 1'000'000);
    check(deadline.running() && deadline.period() == smallPeriod, "the period comes from the block size and the rate");
    const auto whole = deadline.remaining(1'000'000);
    check(whole > smallPeriod / 2 && whole < smallPeriod, "the wait leaves part of the period for everything else (" + juce::String(whole) + ")");
    check(deadline.remaining(1'000'400) == whole - 400, "what one plugin waited is gone for the next");
    check(deadline.remaining(1'002'000) == 0, "never negative");
    check(deadline.takeBlame() && !deadline.takeBlame(), "only the first late plugin of a callback is blamed");
    deadline.begin(512, smallRate, 2'000'000);
    check(deadline.takeBlame(), "the next callback starts clean");
    check(deadline.remaining(2'000'000) == 7'999 || deadline.remaining(2'000'000) == 8'000, "512 frames at 48 kHz keep the 8 ms they had");

    LatenessMeter meter;
    bool tripped = false;
    for (int i = 0; i < 100; ++i) tripped = meter.late(smallPeriod) || tripped;
    check(!tripped, "a short hiccup (133 ms) does not bypass");
    for (int i = 0; i < 400; ++i) tripped = meter.late(smallPeriod) || tripped;
    check(tripped, "being late for most of a second does");
    meter.reset(); tripped = false;
    for (int i = 0; i < 20000; ++i) { if (i % 10 == 0) tripped = meter.late(smallPeriod) || tripped; else meter.onTime(smallPeriod); }
    check(!tripped, "one late block in ten is only counted");
    for (int i = 0; i < 20000; ++i) { if (i % 2 == 0) tripped = meter.late(smallPeriod) || tripped; else meter.onTime(smallPeriod); }
    check(tripped, "every second block late is too many");
}

// A session's audio with sandboxed effects on the first tracks, driven as the engine drives it.
struct SmallCallbacks {
    std::unique_ptr<PluginRuntime> runtime = std::make_unique<PluginRuntime>();
    std::vector<SandboxedPlugin*> plugins;
    std::vector<std::int64_t> micros;

    SmallCallbacks() { runtime->prepare(smallRate); }
    bool add(const juce::File& worker, const PluginState& state, const char* behaviour) {
        setTestBehaviour(behaviour);
        juce::String error;
        auto made = instantiateSandboxedPlugin(state, false, smallRate, worker, error);
        clearTestBehaviour();
        auto* sandboxed = dynamic_cast<SandboxedPlugin*>(made.get());
        check(sandboxed != nullptr, "load with " + juce::String(behaviour) + ": " + error);
        if (sandboxed == nullptr) return false;
        const auto track = plugins.size();
        auto& rack = runtime->racks[track];
        rack.effects[0].processor = std::move(made);
        rack.effectCount = 1;
        runtime->prepareSlot(rack.effects[0], static_cast<int>(track), 0);
        plugins.push_back(sandboxed);
        check(waitAvailable(*sandboxed), "its worker serves audio");
        return true;
    }
    void run() {
        const auto start = sandbox::nowMicros();
        runtime->callbackDeadline.begin(smallBlock, smallRate);
        runtime->begin(smallBlock, 120.0, true, 0.0);
        runtime->useTracks(std::max<std::size_t>(1, plugins.size()));
        for (std::size_t t = 0; t < plugins.size(); ++t)
            for (int c = 0; c < 2; ++c) for (int i = 0; i < smallBlock; ++i) runtime->tracks[t].setSample(c, i, 0.4f);
        runtime->effectsAndAlign(smallBlock);
        micros.push_back(sandbox::nowMicros() - start);
    }
    float heard(std::size_t track) const { return runtime->tracks[track].getSample(0, smallBlock - 1); }
};

// Two workers that never answer again. Judged by the 90th percentile: any process can lose the CPU for a moment.
static void testStalledWorkersStayInsideTheCallback(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;
    SmallCallbacks audio;
    if (!audio.add(worker, stateFrom(description), "hang-process") || !audio.add(worker, stateFrom(description), "hang-process")) return;
    // The first blocks, while the rings still take them, are where the whole wait is spent.
    for (int i = 0; i < 4; ++i) audio.run();
    const auto first = *std::max_element(audio.micros.begin(), audio.micros.end());
    for (int i = 0; i < 1500; ++i) audio.run();
    auto sorted = audio.micros;
    std::sort(sorted.begin(), sorted.end());
    const auto typical = sorted[sorted.size() * 9 / 10];
    std::sort(audio.micros.begin(), audio.micros.begin() + 4);
    std::cout << "two stalled workers, 64 frames at 48 kHz: first blocks " << audio.micros[1] << " us (worst " << first
              << "), 90th percentile " << typical << " us, period " << smallPeriod << " us\n";
    check(audio.micros[1] < smallPeriod, "the callback waits less than its period while the workers stall (" + juce::String(audio.micros[1]) + " us)");
    check(typical < smallPeriod, "and stays inside it (" + juce::String(typical) + " us)");
    for (auto* plugin : audio.plugins) {
        check(plugin->lateBlocks() > 0, "late blocks are counted");
        check(plugin->bypassedAsLate(), "a plugin that never answers is bypassed");
    }
    check(std::abs(audio.heard(0) - 0.4f) < 1.0e-6f && std::abs(audio.heard(1) - 0.4f) < 1.0e-6f, "and its track plays on without it");

    // The watchdog still replaces the stalled worker, and the replacement gets a fresh try.
    auto& plugin = *audio.plugins[0];
    check(plugin.takeLateNotice() && !plugin.takeLateNotice(), "the user is told once");
    const auto until = juce::Time::getMillisecondCounter() + 30000;
    while (plugin.restartCount() < 1 && !plugin.hasFailed() && juce::Time::getMillisecondCounter() < until) {
        audio.run(); plugin.service();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(plugin.restartCount() == 1 && !plugin.bypassedAsLate(), "a replaced worker is used again");
}

// A worker that is alive but too slow is bypassed on its own; the plugin after it on the same deadline is not blamed.
static void testSlowWorkerIsBypassedAlone(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;
    SmallCallbacks audio;
    if (!audio.add(worker, stateFrom(description), "slow-process=20,latency=64") || !audio.add(worker, stateFrom(description), "")) return;
    auto& slow = *audio.plugins[0];
    auto& good = *audio.plugins[1];
    check(slow.getLatencySamples() == 64, "the slow plugin reports its latency while it runs");
    for (int i = 0; i < 1500 && !slow.bypassedAsLate(); ++i) audio.run();
    check(slow.bypassedAsLate(), "a worker that is always late is bypassed");
    check(!good.bypassedAsLate(), "the healthy plugin that ran out of time behind it is not");
    int heard = 0;
    for (int i = 0; i < 100; ++i) { audio.run(); if (std::abs(audio.heard(1) - 0.3f) < 1.0e-5f) ++heard; }
    check(heard > 50, "the healthy plugin is heard again (" + juce::String(heard) + " of 100 blocks)");
    slow.service();
    check(slow.getLatencySamples() == 0, "a bypassed plugin holds nobody back");
    slow.prepareToPlay(smallRate, PluginRuntime::blockSize);
    check(!slow.bypassedAsLate() && slow.getLatencySamples() == 64, "restarting the audio device gives it another try");

    // An export still waits as long as it takes. Like the real one it has its own instance: this one has live blocks queued.
    SmallCallbacks render;
    if (!render.add(worker, stateFrom(description), "slow-process=20")) return;
    render.plugins[0]->setNonRealtime(true);
    int rendered = 0;
    for (int block = 0; block < 5; ++block) { render.run(); if (std::abs(render.heard(0) - 0.3f) < 1.0e-5f) ++rendered; }
    check(rendered == 5 && render.plugins[0]->lateBlocks() == 0, "an offline render waits for the slow worker (" + juce::String(rendered) + " of 5 blocks)");
}

// Saving a plugin's state holds its audio up. That is the host's doing: the blocks count as late but do not bypass it.
static void testHostRequestIsNotBlamed(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;
    SmallCallbacks audio;
    if (!audio.add(worker, stateFrom(description), "slow-save=900")) return;
    auto& plugin = *audio.plugins[0];
    std::atomic<bool> stop{false};
    std::thread device([&] { while (!stop.load()) { audio.run(); std::this_thread::sleep_for(std::chrono::microseconds(500)); } });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const auto before = plugin.lateBlocks();
    juce::MemoryBlock state;
    plugin.getStateInformation(state);   // gives up after 250 ms; the worker is held for the whole 900
    std::this_thread::sleep_for(std::chrono::milliseconds(900));
    const auto during = plugin.lateBlocks();
    const bool blamed = plugin.bypassedAsLate();
    stop.store(true); device.join();
    check(during > before, "the held blocks are counted");
    check(!blamed, "but the plugin is not bypassed for them");
}

// The app's host says which plugin was bypassed, once, and the plugin's slot shows it.
static void testTheUserIsTold(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;
    auto runtime = std::make_unique<PluginRuntime>();
    PluginHost host(*runtime);
    host.sandboxWorker = worker;
    host.sandboxEnabled = true;
    int reports = 0;
    juce::String told;
    host.onProblem = [&](const juce::String& text) { ++reports; told = text; };
    std::vector<PluginRackState> racks(1);
    racks[0].effects.push_back(stateFrom(description));
    setTestBehaviour("slow-process=20");
    const auto errors = host.restore(racks, {}, ReturnRacks{}, smallRate);
    clearTestBehaviour();
    auto* plugin = dynamic_cast<SandboxedPlugin*>(runtime->racks[0].effects[0].processor.get());
    check(errors.isEmpty() && plugin != nullptr, "the host loads the slow plugin in a worker: " + errors);
    if (plugin == nullptr) return;
    check(waitAvailable(*plugin), "its worker serves audio");
    host.poll();
    check(reports == 0 && host.health(0, 0).isEmpty(), "nothing is said while it keeps up: " + told);
    for (int i = 0; i < 1500 && !plugin->bypassedAsLate(); ++i) {
        runtime->callbackDeadline.begin(smallBlock, smallRate);
        runtime->begin(smallBlock, 120.0, true, 0.0);
        runtime->useTracks(1);
        runtime->tracks[0].clear();
        runtime->effectsAndAlign(smallBlock);
    }
    host.poll(); host.poll();
    check(reports == 1 && told.contains(description.name) && told.contains("bypassed"), "the user is told once which plugin was bypassed: " + told);
    check(host.health(0, 0).contains("TOO SLOW"), "and its slot says so: " + host.health(0, 0));
}

static void testInstrumentMismatchRefused(const juce::File& worker) {
    PluginState state;
    state.descriptionXml = "<PLUGIN name=\"Fake\" format=\"VST3\" category=\"Synth\"/>";
    juce::String error;
    auto plugin = instantiateSandboxedPlugin(state, true, 44100.0, worker, error);
    check(plugin == nullptr && error.containsIgnoreCase("instrument"),
          "asking for an instrument with an effect's description is refused: " + error);
}

static void testMissingWorker() {
    juce::String error;
    PluginState state;
    state.descriptionXml = "<PLUGIN name=\"X\" format=\"VST3\"/>";
    auto plugin = instantiateSandboxedPlugin(state, false, 44100.0, juce::File("/no/such/AlienPluginWorker"), error);
    check(plugin == nullptr && error.containsIgnoreCase("not found"),
          "missing worker is reported: " + error);
}

// PLUG-01: a VST3 hears the host's transport (loop and recording included) the same in-process and sandboxed.
static void testTransportReachesThePlugin(const juce::File& worker, const juce::File& bundle) {
    clearTestBehaviour();
    const auto description = scanDescription(worker, bundle);
    if (description.name.isEmpty()) return;

    struct Head final : juce::AudioPlayHead {
        PositionInfo info;
        juce::Optional<PositionInfo> getPosition() const override { return info; }
    } head;
    head.info.setBpm(93.5);
    head.info.setPpqPosition(17.25);
    head.info.setTimeInSamples(531000);
    head.info.setTimeInSeconds(531000 / 48000.0);
    head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{7, 8});
    head.info.setPpqPositionOfLastBarStart(14.0);
    head.info.setIsPlaying(true);
    head.info.setIsRecording(true);
    head.info.setIsLooping(true);
    head.info.setLoopPoints(juce::AudioPlayHead::LoopPoints{8.0, 24.0});

    setTestBehaviour("report-transport");
    juce::String error;
    fault::Fault fault;
    auto sandboxedPlugin = instantiateSandboxedPlugin(stateFrom(description), false, 48000.0, worker, error);
    check(sandboxedPlugin != nullptr, "transport test sandboxed load: " + error);
    auto direct = instantiatePlugin(stateFrom(description), false, 48000.0, error, &createVst3Instance, &fault, false);
    check(direct != nullptr, "transport test in-process load: " + error);
    clearTestBehaviour();

    auto* sandboxed = dynamic_cast<SandboxedPlugin*>(sandboxedPlugin.get());
    if (sandboxed != nullptr) check(waitAvailable(*sandboxed), "transport worker serves audio");
    for (auto* plugin : {direct.get(), sandboxedPlugin.get()}) {
        if (plugin == nullptr) continue;
        const juce::String where = plugin == direct.get() ? "in-process: " : "sandboxed: ";
        plugin->setNonRealtime(true);
        plugin->prepareToPlay(48000.0, PluginRuntime::blockSize);
        plugin->setPlayHead(&head);
        juce::AudioBuffer<float> buffer(2, PluginRuntime::blockSize);
        juce::MidiBuffer midi;
        const auto told = [&] {
            std::array<float, 9> values{};
            for (int block = 0; block < 3; ++block) { buffer.clear(); plugin->processBlock(buffer, midi); }
            for (int i = 0; i < 9; ++i) values[static_cast<std::size_t>(i)] = buffer.getSample(0, i);
            return values;
        };
        head.info.setIsPlaying(true);
        head.info.setIsRecording(true);
        head.info.setIsLooping(true);
        auto got = told();
        check(got[0] == 15.0f, where + "playing, recording and looping arrive (flags " + juce::String(got[0]) + ")");
        check(got[1] == 93.5f && got[2] == 17.25f && got[3] == 531000.0f, where + "tempo and position arrive ("
              + juce::String(got[1]) + ", " + juce::String(got[2]) + ", " + juce::String(got[3]) + ")");
        check(got[4] == 8.0f && got[5] == 24.0f, where + "the loop range arrives (" + juce::String(got[4]) + " to " + juce::String(got[5]) + ")");
        check(got[6] == 7.0f && got[7] == 8.0f && got[8] == 14.0f, where + "the time signature and bar start arrive");
        head.info.setIsPlaying(false);
        head.info.setIsRecording(false);
        head.info.setIsLooping(false);
        got = told();
        check((static_cast<int>(got[0]) & 7) == 0, where + "a stopped transport is reported as stopped (flags " + juce::String(got[0]) + ")");
        plugin->setPlayHead(nullptr);
    }
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: SandboxPluginTests <AlienPluginWorker> <AlienTestPlugin.vst3>\n";
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::File worker(argv[1]), bundle(argv[2]);
    check(worker.existsAsFile(), "worker exists: " + worker.getFullPathName());
    check(bundle.exists(), "bundle exists: " + bundle.getFullPathName());
    if (!worker.existsAsFile() || !bundle.exists()) return 1;

    testDeadlineRules();
    testStalledWorkersStayInsideTheCallback(worker, bundle);
    testSlowWorkerIsBypassedAlone(worker, bundle);
    testHostRequestIsNotBlamed(worker, bundle);
    testTheUserIsTold(worker, bundle);
    testMissingWorker();
    testInstrumentMismatchRefused(worker);
    testLoadAndProcess(worker, bundle);
    testCrashRestoresState(worker, bundle);
    testInstrumentMidi(worker, bundle);
    testInstrumentCrashLeavesNoStuckNote(worker, bundle);
    testEditorWindow(worker, bundle);
    testTransportReachesThePlugin(worker, bundle);

    if (failures == 0) std::cout << "SandboxPluginTests: all passed\n";
    else std::cerr << "SandboxPluginTests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
