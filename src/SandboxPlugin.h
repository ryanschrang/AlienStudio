#pragma once
// Host-side out-of-process VST3 effect hosting (roadmap 8.2 part 2 / B7).
//
// Owns a Sandbox supervisor, loads one VST3 into AlienPluginWorker over the event rings, and
// exchanges audio blocks on the audio thread. Stock devices and instruments stay in-process in
// this part (MIDI / editors / sidechain buses come later). Opt-in via PluginHost::sandboxEnabled.
//
// Crash recovery (part 5): the host keeps a recent copy of the plugin state (asked from the worker every
// few seconds and whenever the project saves). When the worker dies or stalls, service() restarts it and
// walks load (with that state) -> prepare -> ready without blocking the message thread. The audio
// thread hears silence meanwhile. A stalled worker is killed and replaced, which also drops any stale
// queued blocks. After too many restarts in a minute the slot is given up and reported as failed.
#include "PluginRuntime.h"
#include "PluginState.h"
#include "SandboxProtocol.h"
#include "StockEffects.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace alien {

inline juce::File defaultSandboxWorkerExecutable() {
    auto exe = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
   #if JUCE_WINDOWS
    return exe.getSiblingFile("AlienPluginWorker.exe");
   #else
    return exe.getSiblingFile("AlienPluginWorker");
   #endif
}

// AudioProcessor that runs its plugin code in AlienPluginWorker. The message thread must call
// service() regularly (PluginHost::poll does) so the watchdog can mark a dead worker.
class SandboxedPlugin final : public juce::AudioProcessor {
public:
    static constexpr std::int64_t exchangeWaitMicros = 8'000;   // one block at 48 kHz / 512 is ~10.7 ms; stay under it

    SandboxedPlugin(std::unique_ptr<sandbox::Sandbox> owned,
                    juce::PluginDescription descriptionToKeep,
                    juce::MemoryBlock initialState,
                    double preparedRate,
                    int preparedBlock,
                    int latencySamples,
                    float tailSeconds)
        : juce::AudioProcessor(BusesProperties()
                                   .withInput("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          sandbox(std::move(owned)),
          description(std::move(descriptionToKeep)),
          cachedState(std::move(initialState)),
          sampleRate(preparedRate),
          blockSize(preparedBlock),
          latency(latencySamples),
          tail(tailSeconds) {
        scratch.resize(static_cast<std::size_t>(2) * static_cast<std::size_t>(std::max(preparedBlock, 512)));
        setLatencySamples(latency);
        if (sandbox != nullptr) sandbox::proto::registerSandbox(sandbox.get());
    }

    ~SandboxedPlugin() override {
        if (sandbox != nullptr) sandbox::proto::unregisterSandbox(sandbox.get());
        sandbox.reset();
    }

    const juce::String getName() const override { return description.name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tail; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    // Message thread: asks the worker for its current state (short wait) so a saved project holds the
    // live settings; any other thread, or a worker that is down or slow, gets the last copy we have.
    void getStateInformation(juce::MemoryBlock& dest) override {
        if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
            mm != nullptr && mm->isThisTheMessageThread() && recovery == Recovery::none && !hasFailed())
            takeSnapshot(250'000);
        dest = cachedState;
    }
    void setStateInformation(const void* data, int sizeInBytes) override {
        cachedState.replaceAll(data, static_cast<size_t>(std::max(0, sizeInBytes)));
    }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }

    void prepareToPlay(double rate, int samplesPerBlock) override {
        const auto need = static_cast<std::size_t>(2) * static_cast<std::size_t>(std::max(samplesPerBlock, 1));
        if (scratch.size() < need) scratch.resize(need);
        const bool changed = rate != sampleRate || samplesPerBlock != blockSize;
        sampleRate = rate;
        blockSize = samplesPerBlock;
        if (!changed || sandbox == nullptr || failed.load(std::memory_order_acquire)) return;
        // Device rate/block changes: tell the worker (message thread; audio is detached for prepareSlot).
        if (!sandbox::proto::pushPrepare(*sandbox, rate, samplesPerBlock)) {
            failed.store(true, std::memory_order_release);
            return;
        }
        auto reply = sandbox::proto::waitReply(*sandbox, 30'000'000);
        if (!reply.ok) {
            failed.store(true, std::memory_order_release);
            return;
        }
        latency = reply.info.latencySamples;
        tail = reply.info.tailSeconds;
        setLatencySamples(latency);
    }
    void releaseResources() override {}

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        midi.clear();
        if (failed.load(std::memory_order_acquire) || sandbox == nullptr || sandbox->hostPort() == nullptr) {
            buffer.clear();
            throw std::runtime_error("sandboxed plugin worker is unavailable");
        }
        // Audio-thread heartbeat: keeps this worker alive even if the message thread is blocked in a load.
        sandbox->hostPort()->beat();
        const int channels = std::min(2, buffer.getNumChannels());
        const int frames = buffer.getNumSamples();
        if (channels <= 0 || frames <= 0) return;
        float* outs[2]{buffer.getWritePointer(0), channels > 1 ? buffer.getWritePointer(1) : buffer.getWritePointer(0)};
        const float* ins[2]{buffer.getReadPointer(0), channels > 1 ? buffer.getReadPointer(1) : buffer.getReadPointer(0)};
        // HostPort::exchange expects non-overlapping in/out; copy input into scratch when they alias.
        float* scratchPtrs[2]{scratch.data(), scratch.data() + static_cast<std::size_t>(frames)};
        for (int c = 0; c < channels; ++c)
            std::memcpy(scratchPtrs[c], ins[c], sizeof(float) * static_cast<std::size_t>(frames));
        const auto result = sandbox->hostPort()->exchange(scratchPtrs, channels, outs, channels, frames, exchangeWaitMicros);
        juce::ignoreUnused(result);
        for (int c = channels; c < buffer.getNumChannels(); ++c)
            buffer.clear(c, 0, frames);
    }

    // Message thread (~50 ms). Returns true when the slot has been given up and should be treated as faulted.
    bool service() {
        if (sandbox == nullptr || failed.load(std::memory_order_acquire)) return true;
        const auto now = sandbox::Sandbox::nowMillis();
        if (recovery != Recovery::none) return advanceRecovery(now);

        const bool mayRestart = restartBudgetLeft(now);
        const auto health = sandbox->poll(now, mayRestart);
        if (health == sandbox::Health::dead || health == sandbox::Health::stalled) {
            if (!mayRestart || descriptionXml.isEmpty()) return giveUp();
            restartTimes.push_back(now);
            recovery = Recovery::starting;
            recoveryDeadline = now + 10'000;
            return false;
        }
        if (now - lastSnapshotMillis >= snapshotIntervalMillis) {
            lastSnapshotMillis = now;
            takeSnapshot(150'000);
        }
        return false;
    }

    // The project's description XML, needed to load the plugin into a replacement worker.
    void setDescriptionXml(const juce::String& xml) { descriptionXml = xml; }
    // The state the plugin was first loaded with; used if the latest copy no longer fits the event ring.
    void setLoadedState(const juce::String& base64) { loadedStateBase64 = base64; }
    int restartCount() const noexcept { return totalRestarts; }

    bool hasFailed() const noexcept { return failed.load(std::memory_order_acquire); }
    sandbox::Sandbox* supervisor() noexcept { return sandbox.get(); }

private:
    enum class Recovery { none, starting, loading, preparing, readying };
    static constexpr std::int64_t snapshotIntervalMillis = 5'000;
    static constexpr int maxRestartsPerWindow = 3;
    static constexpr std::int64_t restartWindowMillis = 60'000;

    bool giveUp() {
        recovery = Recovery::none;
        failed.store(true, std::memory_order_release);
        return true;
    }

    bool restartBudgetLeft(std::int64_t now) {
        restartTimes.erase(std::remove_if(restartTimes.begin(), restartTimes.end(),
                                          [&](std::int64_t t) { return now - t > restartWindowMillis; }),
                           restartTimes.end());
        return static_cast<int>(restartTimes.size()) < maxRestartsPerWindow;
    }

    // Message thread. Asks the worker for its state and keeps it when it arrives in time.
    bool takeSnapshot(std::int64_t waitMicros) {
        if (sandbox == nullptr || !sandbox::proto::pushGetState(*sandbox)) return false;
        const auto reply = sandbox::proto::waitReply(*sandbox, waitMicros, true);
        if (!reply.ok || !reply.hasState) return false;
        juce::MemoryBlock block;
        if (!block.fromBase64Encoding(juce::String(reply.state))) return false;
        cachedState = std::move(block);
        return true;
    }

    // One step of the non-blocking restore after a restart: load (with the saved state) -> prepare -> ready.
    bool advanceRecovery(std::int64_t now) {
        sandbox::proto::beatAllSandboxes();
        const auto health = sandbox->poll(now, false);
        if (health == sandbox::Health::dead || health == sandbox::Health::stalled) return giveUp();
        if (now > recoveryDeadline) return giveUp();

        switch (recovery) {
        case Recovery::starting:
            if (!sandbox->workerAlive()) return false;
            if (!sandbox::proto::pushLoad(*sandbox, descriptionXml.toStdString(),
                                          cachedState.toBase64Encoding().toStdString(), false)
                && !sandbox::proto::pushLoad(*sandbox, descriptionXml.toStdString(), loadedStateBase64.toStdString(), false))
                return giveUp();
            recovery = Recovery::loading;
            recoveryDeadline = now + 30'000;
            break;
        case Recovery::loading: {
            sandbox::proto::Reply reply;
            if (!sandbox::proto::tryReadReply(*sandbox, replyFrame, reply, false)) break;
            if (!reply.ok || !sandbox::proto::pushPrepare(*sandbox, sampleRate, blockSize)) return giveUp();
            recovery = Recovery::preparing;
            recoveryDeadline = now + 15'000;
            break;
        }
        case Recovery::preparing: {
            sandbox::proto::Reply reply;
            if (!sandbox::proto::tryReadReply(*sandbox, replyFrame, reply, false)) break;
            if (!reply.ok) return giveUp();
            latency = reply.info.latencySamples;
            tail = reply.info.tailSeconds;
            setLatencySamples(latency);
            recovery = Recovery::readying;
            recoveryDeadline = now + 5'000;
            break;
        }
        case Recovery::readying:
            if (health == sandbox::Health::healthy && sandbox->workerReady()) {
                recovery = Recovery::none;
                ++totalRestarts;
                lastSnapshotMillis = now;
            }
            break;
        case Recovery::none:
            break;
        }
        return false;
    }

    std::unique_ptr<sandbox::Sandbox> sandbox;
    juce::PluginDescription description;
    juce::String descriptionXml, loadedStateBase64;
    juce::MemoryBlock cachedState;
    Recovery recovery{Recovery::none};
    std::int64_t recoveryDeadline{0}, lastSnapshotMillis{0};
    std::vector<std::int64_t> restartTimes;
    std::vector<std::uint8_t> replyFrame;
    int totalRestarts{0};
    double sampleRate{44100.0};
    int blockSize{512};
    int latency{0};
    float tail{0.0f};
    std::vector<float> scratch;
    std::atomic<bool> failed{false};
};

// Starts AlienPluginWorker, loads a VST3 effect into it, and returns a SandboxedPlugin already prepared.
// Instruments and stock devices are refused (they stay on the in-process path).
inline std::unique_ptr<juce::AudioProcessor> instantiateSandboxedPlugin(
    const PluginState& state, bool instrument, double rate, const juce::File& workerExecutable, juce::String& error) {
    error.clear();
    if (instrument) { error = "Out-of-process hosting in this build is for effects only (instruments stay in-process until MIDI is on the event ring)"; return {}; }
    if (!workerExecutable.existsAsFile()) { error = "Plugin worker not found: " + workerExecutable.getFullPathName(); return {}; }

    juce::PluginDescription description;
    auto xml = juce::parseXML(state.descriptionXml);
    if (!xml || !description.loadFromXml(*xml) || description.pluginFormatName != "VST3") {
        error = "Invalid VST3 description";
        return {};
    }
    if (stock::isStock(description)) { error = "Stock devices stay in-process"; return {}; }
    if (description.isInstrument) { error = "Choose an effect for out-of-process hosting"; return {}; }

    const auto loadPayload = sandbox::proto::makeLoadPayload(
        state.descriptionXml.toStdString(), state.stateBase64.toStdString(), false);
    // One event frame must hold the whole load payload (description + state). Size the ring for it.
    const auto needEvents = static_cast<std::uint32_t>(sizeof(sandbox::proto::Envelope) + loadPayload.size() + 64);
    constexpr std::uint32_t minEvents = 256 * 1024;
    const std::uint32_t eventBytes = std::max(minEvents, needEvents);

    sandbox::Sandbox::Settings settings;
    settings.channel.maxChannels = 2;
    settings.channel.maxFrames = static_cast<std::uint32_t>(PluginRuntime::blockSize);
    settings.channel.audioBlocks = 4;
    settings.channel.eventBytes = eventBytes;
    settings.watchdog.startMillis = 15000;
    settings.watchdog.stallMillis = 2000;
    settings.executable = workerExecutable.getFullPathName().toStdString();

    auto sandbox = std::make_unique<sandbox::Sandbox>();
    std::string transportError;
    if (!sandbox->start(settings, transportError)) {
        error = "Could not start the plugin worker (" + juce::String(transportError) + ")";
        return {};
    }
    sandbox::proto::registerSandbox(sandbox.get());

    // Wait until the process is up enough to accept a Load (heartbeat / starting).
    {
        const auto deadline = sandbox::nowMicros() + 10'000'000;
        while (sandbox::nowMicros() < deadline) {
            sandbox::proto::beatAllSandboxes();
            sandbox->poll(sandbox::Sandbox::nowMillis(), false);
            if (sandbox->workerAlive()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!sandbox->workerAlive()) {
            sandbox::proto::unregisterSandbox(sandbox.get());
            error = "Plugin worker did not start";
            return {};
        }
    }

    {
        std::vector<std::uint8_t> frame;
        sandbox::proto::encode(sandbox::proto::Msg::load, loadPayload.data(),
                               static_cast<std::uint32_t>(loadPayload.size()), frame);
        if (!sandbox->tryPushHostEvent(frame.data(), static_cast<std::uint32_t>(frame.size()))) {
            sandbox::proto::unregisterSandbox(sandbox.get());
            error = "Could not send the plugin description to the worker (event ring too small for this plugin's state)";
            return {};
        }
    }
    auto reply = sandbox::proto::waitReply(*sandbox, 60'000'000);
    if (!reply.ok) {
        sandbox::proto::unregisterSandbox(sandbox.get());
        error = juce::String(reply.error);
        return {};
    }

    if (!sandbox::proto::pushPrepare(*sandbox, rate, PluginRuntime::blockSize)) {
        sandbox::proto::unregisterSandbox(sandbox.get());
        error = "Could not send prepare to the worker";
        return {};
    }
    reply = sandbox::proto::waitReply(*sandbox, 30'000'000);
    if (!reply.ok) {
        sandbox::proto::unregisterSandbox(sandbox.get());
        error = juce::String(reply.error);
        return {};
    }

    // Wait until the worker marks itself ready so HostPort becomes available.
    {
        const auto deadline = sandbox::nowMicros() + 5'000'000;
        while (sandbox::nowMicros() < deadline) {
            sandbox::proto::beatAllSandboxes();
            const auto health = sandbox->poll(sandbox::Sandbox::nowMillis(), false);
            if (health == sandbox::Health::healthy && sandbox->workerReady()) break;
            if (health == sandbox::Health::dead || health == sandbox::Health::stalled) {
                sandbox::proto::unregisterSandbox(sandbox.get());
                error = "Plugin worker died while becoming ready";
                return {};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!sandbox->workerReady()) {
            sandbox::proto::unregisterSandbox(sandbox.get());
            error = "Plugin worker never became ready";
            return {};
        }
    }

    juce::MemoryBlock initialState;
    if (state.stateBase64.isNotEmpty())
        initialState.fromBase64Encoding(state.stateBase64);

    // Constructor registers again (harmless duplicate check) and takes ownership of the sandbox pointer.
    sandbox::proto::unregisterSandbox(sandbox.get());
    auto plugin = std::make_unique<SandboxedPlugin>(std::move(sandbox), description, std::move(initialState),
                                                    rate, PluginRuntime::blockSize,
                                                    reply.info.latencySamples, reply.info.tailSeconds);
    plugin->setDescriptionXml(state.descriptionXml);
    plugin->setLoadedState(state.stateBase64);
    return plugin;
}

} // namespace alien
