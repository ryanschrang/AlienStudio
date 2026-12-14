#pragma once
// Host-side out-of-process VST3 effect hosting (roadmap 8.2 part 2 / B7).
//
// Owns a Sandbox supervisor, loads one VST3 into AlienPluginWorker over the event rings, and
// exchanges audio blocks on the audio thread. Stock devices and instruments stay in-process in
// this part (MIDI / editors / crash-restore come later). Opt-in via PluginHost::sandboxEnabled.
#include "PluginRuntime.h"
#include "PluginState.h"
#include "SandboxProtocol.h"
#include "StockEffects.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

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
                    double preparedRate,
                    int preparedBlock)
        : juce::AudioProcessor(BusesProperties()
                                   .withInput("Input", juce::AudioChannelSet::stereo(), true)
                                   .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          sandbox(std::move(owned)),
          description(std::move(descriptionToKeep)),
          sampleRate(preparedRate),
          blockSize(preparedBlock) {
        scratch.resize(static_cast<std::size_t>(2) * static_cast<std::size_t>(std::max(preparedBlock, 512)));
    }

    ~SandboxedPlugin() override { sandbox.reset(); }

    const juce::String getName() const override { return description.name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }

    void prepareToPlay(double rate, int samplesPerBlock) override {
        sampleRate = rate;
        blockSize = samplesPerBlock;
        const auto need = static_cast<std::size_t>(2) * static_cast<std::size_t>(std::max(samplesPerBlock, 1));
        if (scratch.size() < need) scratch.resize(need);
    }
    void releaseResources() override {}

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        midi.clear();
        if (failed.load(std::memory_order_acquire) || sandbox == nullptr || sandbox->hostPort() == nullptr) {
            buffer.clear();
            throw std::runtime_error("sandboxed plugin worker is unavailable");
        }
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
        if (result != sandbox::HostPort::Result::ok && result != sandbox::HostPort::Result::unavailable) {
            // Dropouts stay silent for this block; a dead worker is reported from service().
        }
        for (int c = channels; c < buffer.getNumChannels(); ++c)
            buffer.clear(c, 0, frames);
    }

    // Message thread (~50 ms). Returns true when the worker has failed and the slot should be treated as faulted.
    bool service() {
        if (sandbox == nullptr) return true;
        const auto health = sandbox->poll(sandbox::Sandbox::nowMillis(), false);   // no auto-restart until state restore exists
        if (health == sandbox::Health::dead || health == sandbox::Health::stalled) {
            failed.store(true, std::memory_order_release);
            return true;
        }
        return failed.load(std::memory_order_acquire);
    }

    bool hasFailed() const noexcept { return failed.load(std::memory_order_acquire); }
    sandbox::Sandbox* supervisor() noexcept { return sandbox.get(); }

private:
    std::unique_ptr<sandbox::Sandbox> sandbox;
    juce::PluginDescription description;
    double sampleRate{44100.0};
    int blockSize{512};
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

    sandbox::Sandbox::Settings settings;
    settings.channel.maxChannels = 2;
    settings.channel.maxFrames = static_cast<std::uint32_t>(PluginRuntime::blockSize);
    settings.channel.audioBlocks = 4;
    settings.channel.eventBytes = 64 * 1024;
    settings.watchdog.startMillis = 15000;
    settings.watchdog.stallMillis = 2000;
    settings.executable = workerExecutable.getFullPathName().toStdString();

    auto sandbox = std::make_unique<sandbox::Sandbox>();
    std::string transportError;
    if (!sandbox->start(settings, transportError)) {
        error = "Could not start the plugin worker (" + juce::String(transportError) + ")";
        return {};
    }

    // Wait until the process is up enough to accept a Load (heartbeat / starting).
    {
        const auto deadline = sandbox::nowMicros() + 10'000'000;
        while (sandbox::nowMicros() < deadline) {
            sandbox->poll(sandbox::Sandbox::nowMillis(), false);
            if (sandbox->workerAlive()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!sandbox->workerAlive()) {
            error = "Plugin worker did not start";
            return {};
        }
    }

    if (!sandbox::proto::pushLoad(*sandbox,
                                  state.descriptionXml.toStdString(),
                                  state.stateBase64.toStdString(),
                                  false)) {
        error = "Could not send the plugin description to the worker (event ring full)";
        return {};
    }
    auto reply = sandbox::proto::waitReply(*sandbox, 60'000'000);
    if (!reply.ok) { error = juce::String(reply.error); return {}; }

    if (!sandbox::proto::pushPrepare(*sandbox, rate, PluginRuntime::blockSize)) {
        error = "Could not send prepare to the worker";
        return {};
    }
    reply = sandbox::proto::waitReply(*sandbox, 30'000'000);
    if (!reply.ok) { error = juce::String(reply.error); return {}; }

    // Wait until the worker marks itself ready so HostPort becomes available.
    {
        const auto deadline = sandbox::nowMicros() + 5'000'000;
        while (sandbox::nowMicros() < deadline) {
            const auto health = sandbox->poll(sandbox::Sandbox::nowMillis(), false);
            if (health == sandbox::Health::healthy && sandbox->workerReady()) break;
            if (health == sandbox::Health::dead || health == sandbox::Health::stalled) {
                error = "Plugin worker died while becoming ready";
                return {};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!sandbox->workerReady()) {
            error = "Plugin worker never became ready";
            return {};
        }
    }

    auto plugin = std::make_unique<SandboxedPlugin>(std::move(sandbox), description, rate, PluginRuntime::blockSize);
    plugin->prepareToPlay(rate, PluginRuntime::blockSize);
    return plugin;
}

} // namespace alien
