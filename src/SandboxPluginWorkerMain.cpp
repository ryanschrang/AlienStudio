// AlienPluginWorker: loads one VST3 effect or instrument in a separate process and serves audio over SandboxTransport.
// Started by the host as: AlienPluginWorker <shared-memory-channel-name>
//
// Part of roadmap 8.2 / B7. Control messages (load / prepare) arrive on the event rings; audio blocks
// on the audio rings. getState answers with the plugin's current state so the host can restore a replacement
// worker after a crash. A VST3 instrument is hosted too: its MIDI arrives in the audio frame of each block, and
// only its main stereo output comes back. Editors are a later part.
#include "PluginHost.h"
#include "SandboxProtocol.h"
#include <cstdlib>
#include <iostream>
#include <vector>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace {

using namespace alien;
using namespace alien::sandbox;
using namespace alien::sandbox::proto;

void replyOk(Channel& channel, const void* payload = nullptr, std::uint32_t payloadBytes = 0) {
    std::vector<std::uint8_t> frame;
    encode(Msg::ok, payload, payloadBytes, frame);
    channel.workerToHostEvents().tryPush(frame.data(), static_cast<std::uint32_t>(frame.size()));
}

void replyError(Channel& channel, const juce::String& why) {
    const auto text = why.toStdString();
    std::vector<std::uint8_t> frame;
    encode(Msg::error, text.data(), static_cast<std::uint32_t>(text.size()), frame);
    channel.workerToHostEvents().tryPush(frame.data(), static_cast<std::uint32_t>(frame.size()));
}

bool handleEvents(Channel& channel, std::unique_ptr<juce::AudioProcessor>& plugin,
                  double& sampleRate, int& blockSize, bool& prepared, bool& instrumentLoaded, juce::AudioBuffer<float>& work) {
    std::vector<std::uint8_t> frame(channel.header().eventCapacity);
    std::uint32_t size = 0;
    while (channel.hostToWorkerEvents().tryPop(frame.data(), static_cast<std::uint32_t>(frame.size()), size)) {
        if (size == 0) continue;
        Msg type{};
        const std::uint8_t* payload = nullptr;
        std::uint32_t payloadBytes = 0;
        if (!decode(frame.data(), size, type, payload, payloadBytes)) continue;

        if (type == Msg::load) {
            std::string xml, stateB64;
            bool instrument = false;
            if (!parseLoadPayload(payload, payloadBytes, xml, stateB64, instrument)) {
                replyError(channel, "Malformed load message");
                continue;
            }
            PluginState state;
            state.descriptionXml = juce::String(xml);
            state.stateBase64 = juce::String(stateB64);
            juce::String error;
            fault::Fault fault;
            auto created = instantiatePlugin(state, instrument, sampleRate > 0.0 ? sampleRate : 44100.0, error, &createVst3Instance, &fault, false);
            if (!created) {
                replyError(channel, error.isNotEmpty() ? error : juce::String("Could not load the plugin"));
                continue;
            }
            plugin = std::move(created);
            instrumentLoaded = instrument;
            prepared = false;
            replyOk(channel);
        } else if (type == Msg::getState) {
            if (plugin == nullptr) {
                replyError(channel, "No plugin loaded");
                continue;
            }
            juce::MemoryBlock block;
            fault::Fault fault;
            if (!fault::guarded([&] { plugin->getStateInformation(block); }, fault)) {
                replyError(channel, "Plugin crashed while saving its state (" + juce::String(fault::describe(fault)) + ")");
                std::_Exit(4);   // like a crash while processing: the host sees a dead worker and restores a new one
            }
            const auto text = block.toBase64Encoding().toStdString();
            if (sizeof(Envelope) + text.size() > channel.header().eventCapacity) {
                replyError(channel, "State too large for the event ring");
                continue;
            }
            std::vector<std::uint8_t> out;
            encode(Msg::state, text.data(), static_cast<std::uint32_t>(text.size()), out);
            channel.workerToHostEvents().tryPush(out.data(), static_cast<std::uint32_t>(out.size()));
        } else if (type == Msg::prepare) {
            if (payloadBytes < sizeof(PreparePayload)) {
                replyError(channel, "Malformed prepare message");
                continue;
            }
            PreparePayload prep{};
            std::memcpy(&prep, payload, sizeof prep);
            if (plugin == nullptr) {
                replyError(channel, "No plugin loaded");
                continue;
            }
            sampleRate = prep.sampleRate > 0.0 ? prep.sampleRate : 44100.0;
            blockSize = prep.blockSize > 0 ? prep.blockSize : 512;
            work.setSize(std::max({2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()}), blockSize, false, false, true);
            work.clear();
            juce::MidiBuffer empty;
            fault::Fault fault;
            const bool ok = fault::guarded([&] {
                // JUCE expects releaseResources before a second prepare (device rate/block changes).
                if (prepared) plugin->releaseResources();
                plugin->setNonRealtime(false);
                plugin->prepareToPlay(sampleRate, blockSize);
            }, fault);
            if (!ok) {
                replyError(channel, "Plugin crashed while preparing (" + juce::String(fault::describe(fault)) + ")");
                plugin.reset();
                continue;
            }
            prepared = true;
            PrepareInfo info;
            info.latencySamples = plugin->getLatencySamples();
            info.tailSeconds = static_cast<float>(plugin->getTailLengthSeconds());
            replyOk(channel, &info, static_cast<std::uint32_t>(sizeof info));
        }
    }
    return plugin != nullptr && prepared;
}

int workerMain(const std::string& channelName) {
   #if JUCE_WINDOWS
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
   #endif
    juce::ScopedJuceInitialiser_GUI juceInit;

    std::string error;
    auto channel = Channel::open(channelName, error);
    if (!channel) {
        std::cerr << "AlienPluginWorker: " << error << '\n';
        return 2;
    }
    WorkerPort port(*channel);
    port.setState(WorkerState::starting);

    std::unique_ptr<juce::AudioProcessor> plugin;
    juce::AudioBuffer<float> work(2, 512);
    std::vector<float> planar(static_cast<std::size_t>(channel->header().maxChannels) * channel->header().maxFrames);
    double sampleRate = 44100.0;
    int blockSize = 512;
    bool prepared = false;
    bool instrumentLoaded = false;   // the host sends MIDI only to an instrument; a hosted VST3 may not report acceptsMidi() faithfully

    std::uint64_t lastHostBeat = port.hostBeat();
    std::int64_t lastHostChange = nowMicros();

    while (!port.shutdownRequested()) {
        port.beat();
        const std::uint64_t hb = port.hostBeat();
        if (hb != lastHostBeat) { lastHostBeat = hb; lastHostChange = nowMicros(); }
        else if (nowMicros() - lastHostChange > 10'000'000) return 3;   // 10s: host may block on another plugin load

        handleEvents(*channel, plugin, sampleRate, blockSize, prepared, instrumentLoaded, work);
        if (plugin != nullptr && prepared)
            port.setState(WorkerState::ready);
        else
            port.setState(WorkerState::starting);

        WorkerPort::Block block;
        if (!port.next(block)) {
            std::this_thread::yield();
            continue;
        }
        if (plugin == nullptr || !prepared) {
            // Not ready: answer with silence so the host deadline still completes.
            std::fill(planar.begin(), planar.begin() + static_cast<std::ptrdiff_t>(block.channels) * static_cast<std::ptrdiff_t>(block.frames), 0.0f);
            port.respond(block.sequence, block.channels, block.frames, planar.data());
            continue;
        }

        const int channels = static_cast<int>(block.channels);
        const int frames = static_cast<int>(block.frames);
        const int pluginIns = plugin->getTotalNumInputChannels();
        const int pluginOuts = plugin->getTotalNumOutputChannels();
        if (work.getNumSamples() < frames || work.getNumChannels() < std::max({2, channels, pluginIns, pluginOuts}))
            work.setSize(std::max({2, channels, pluginIns, pluginOuts}), frames, false, false, true);
        work.clear();
        // Host always sends stereo. Mirror PluginRuntime: mono-in hears L+R on both buffer channels
        // (mono-in/stereo-out plugins still receive a stereo buffer with the same average on L and R).
        if (pluginIns == 1 && channels >= 2) {
            auto* leftOut = work.getWritePointer(0);
            auto* rightOut = work.getWritePointer(1);
            const float* left = block.samples;
            const float* right = block.samples + static_cast<std::size_t>(frames);
            for (int i = 0; i < frames; ++i)
                leftOut[i] = rightOut[i] = 0.5f * (left[i] + right[i]);
        } else {
            for (int c = 0; c < std::min(channels, pluginIns > 0 ? pluginIns : channels); ++c)
                work.copyFrom(c, 0, block.samples + static_cast<std::size_t>(c) * static_cast<std::size_t>(frames), frames);
        }

        // This block's MIDI arrived in the same frame as its samples (an instrument's notes, controllers, pitch bend).
        // Positions are clamped into the block; an effect is handed none.
        juce::MidiBuffer midi;
        if (block.midiBytes > 0 && instrumentLoaded)
            forEachMidiEvent(block.midi, block.midiBytes, [&](std::uint32_t at, const std::uint8_t* bytes, std::uint32_t length) {
                midi.addEvent(bytes, static_cast<int>(length), static_cast<int>(std::min<std::uint32_t>(at, std::max<std::uint32_t>(block.frames, 1u) - 1u)));
            });
        fault::Fault fault;
        const bool ok = fault::guarded([&] { plugin->processBlock(work, midi); }, fault);
        if (!ok) {
            // Crash inside process: silence this block; the host watchdog will see us die if we abort.
            // Prefer answering then exiting so the host gets a clean "dead" rather than a hang.
            std::fill(planar.begin(), planar.begin() + static_cast<std::ptrdiff_t>(channels) * frames, 0.0f);
            port.respond(block.sequence, block.channels, block.frames, planar.data());
            return 4;
        }

        // Mono-out plugins: copy channel 0 to both host channels (same as PluginRuntime).
        if (pluginOuts == 1) {
            const float* src = work.getReadPointer(0);
            for (int c = 0; c < channels; ++c)
                std::memcpy(planar.data() + static_cast<std::size_t>(c) * static_cast<std::size_t>(frames),
                            src, sizeof(float) * static_cast<std::size_t>(frames));
        } else {
            for (int c = 0; c < channels; ++c) {
                const float* src = c < work.getNumChannels() ? work.getReadPointer(c) : nullptr;
                float* dst = planar.data() + static_cast<std::size_t>(c) * static_cast<std::size_t>(frames);
                if (src) std::memcpy(dst, src, sizeof(float) * static_cast<std::size_t>(frames));
                else std::memset(dst, 0, sizeof(float) * static_cast<std::size_t>(frames));
            }
        }
        port.respond(block.sequence, block.channels, block.frames, planar.data());
    }

    if (plugin) {
        fault::Fault fault;
        fault::guarded([&] { plugin->releaseResources(); }, fault);
        auto* raw = plugin.release();
        fault::guarded([&] { delete raw; }, fault);
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: AlienPluginWorker <channel-name>\n";
        return 1;
    }
    return workerMain(argv[1]);
}
