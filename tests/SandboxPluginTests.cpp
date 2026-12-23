// B7 / roadmap 8.2 part 2: a real VST3 (AlienTestPlugin) hosted out-of-process through
// SandboxTransport + AlienPluginWorker. Arguments from CTest: worker executable, VST3 bundle.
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

    testMissingWorker();
    testInstrumentMismatchRefused(worker);
    testLoadAndProcess(worker, bundle);
    testCrashRestoresState(worker, bundle);
    testInstrumentMidi(worker, bundle);
    testInstrumentCrashLeavesNoStuckNote(worker, bundle);
    testEditorWindow(worker, bundle);

    if (failures == 0) std::cout << "SandboxPluginTests: all passed\n";
    else std::cerr << "SandboxPluginTests: " << failures << " failure(s)\n";
    return failures == 0 ? 0 : 1;
}
