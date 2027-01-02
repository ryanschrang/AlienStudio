// AlienPluginWorker: loads one VST3 effect or instrument in a separate process and serves audio over SandboxTransport.
// Started by the host as: AlienPluginWorker <shared-memory-channel-name>
//
// Part of roadmap 8.2 / B7. Control messages (load / prepare) arrive on the event rings; audio blocks
// on the audio rings. getState answers with the plugin's current state so the host can restore a replacement
// worker after a crash. A VST3 instrument is hosted too: its MIDI arrives in the audio frame of each block, and
// only its main stereo output comes back. The plug-in window is opened here; audio runs on its own thread so that
// dragging the window or an open menu does not stop it.
#include "AraHost.h"
#include "AraSharedAudio.h"
#include "AraTailMirror.h"
#include "AraWire.h"
#include "PluginHost.h"
#include "SandboxProtocol.h"
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <thread>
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
namespace proto = alien::sandbox::proto;
namespace ara = alien::ara;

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

// The host's transport for the block being processed: every hosted plug-in reads it through this playhead.
struct HostHead final : juce::AudioPlayHead {
    Transport now;
    double rate{44100.0};
    juce::Optional<PositionInfo> getPosition() const override {
        if ((now.flags & Transport::present) == 0) return {};
        PositionInfo info;
        info.setTimeInSamples(now.samples);
        info.setTimeInSeconds(static_cast<double>(now.samples) / rate);
        info.setIsPlaying((now.flags & Transport::playing) != 0);
        info.setIsRecording((now.flags & Transport::recording) != 0);
        info.setIsLooping((now.flags & Transport::looping) != 0);
        if ((now.flags & Transport::hasTempo) != 0) info.setBpm(now.tempo);
        if ((now.flags & Transport::hasPpq) != 0) info.setPpqPosition(now.ppq);
        if ((now.flags & Transport::hasBarStart) != 0) info.setPpqPositionOfLastBarStart(now.barStart);
        if ((now.flags & Transport::hasMeter) != 0) info.setTimeSignature(TimeSignature{now.numerator, now.denominator});
        if ((now.flags & Transport::hasLoop) != 0) info.setLoopPoints(LoopPoints{now.loopStart, now.loopEnd});
        return info;
    }
};

// An ARA slot (PARITY-38 part 5): the document controller lives here, beside the one instance bound to it.
struct AraSlot {
    HostHead& head;   // outlives the plug-in and this slot
    bool bound{};
#if JUCE_PLUGINHOST_ARA
    std::map<std::uint64_t, std::shared_ptr<const juce::AudioBuffer<float>>> audio;
    std::vector<std::uint8_t> pending;   // saved ARA data waiting for the document it belongs to
    std::vector<ara::RegionLevel> levels;   // the clips' gain, fades and envelopes
    float gain{1.0f};
    // A second instance of the plug-in, made when the track first crossfades, renders the outgoing tails.
    juce::String description;
    std::unique_ptr<juce::AudioProcessor> tail;
    juce::AudioBuffer<float> tailWork;
    std::vector<ara::RegionLevel> tailLevels;
    ara::TailMirror mirror;   // the tail instance follows the insert's settings between the copies below
    std::unique_ptr<ara::Session> session;

    bool bind(juce::AudioProcessor& plugin, juce::String& error) {
        auto* instance = dynamic_cast<juce::AudioPluginInstance*>(&plugin);
        if (instance == nullptr) { error = "The plug-in cannot be bound for ARA"; return false; }
        session = ara::Session::create(*instance, "Alien Studio", [this](std::uint64_t key) {
            const auto found = audio.find(key);
            return found == audio.end() ? nullptr : found->second;
        }, error);
        if (session == nullptr || !session->bind(*instance, 0, error)) return false;
        plugin.setPlayHead(&head);
        return bound = true;
    }
    bool apply(const ara::DocumentMessage& message, juce::String& error) {
        for (const auto& file : message.files)
            if (audio.count(file.key) == 0) {
                auto samples = ara::openSharedAudio(juce::File(juce::String(juce::CharPointer_UTF8(file.path.c_str()))));
                if (samples == nullptr) { error = "Could not read the shared audio " + juce::String(file.path); return false; }
                audio[file.key] = std::move(samples);
            }
        session->apply(message.document);
        levels = message.levels;
        tailLevels = message.tailLevels;
        gain = message.gain;
        // A source that has left the document is let go, so the host can delete its file.
        std::erase_if(audio, [&](const auto& held) {
            return std::none_of(message.files.begin(), message.files.end(), [&](const ara::SourceFile& f) { return f.key == held.first; });
        });
        if (!pending.empty() && !message.document.regions.empty()) {
            if (!session->load({pending.data(), pending.size()})) { error = "The plug-in could not restore its ARA data"; return false; }
            pending.clear();
        }
        return true;
    }
    // With the audio stopped. A plug-in that will not run twice keeps its clips and loses only the tails.
    void updateTail(juce::AudioProcessor& plugin, double sampleRate, int blockSize) {
        if (tail == nullptr) {
            if (tailLevels.empty()) return;
            PluginState state;
            state.descriptionXml = description;
            juce::String error;
            fault::Fault fault;
            auto made = instantiatePlugin(state, false, sampleRate, error, &createVst3Instance, &fault, false);
            auto* instance = dynamic_cast<juce::AudioPluginInstance*>(made.get());
            if (instance == nullptr || !session->bind(*instance, 0, error, true)) {
                std::cerr << "AlienPluginWorker: no crossfade tails: " << error << '\n';
                return;
            }
            made->setPlayHead(&head);
            tail = std::move(made);
        }
        copySettings(plugin);
        mirror.attach(plugin, *tail);
        prepareTail(sampleRate, blockSize);
    }
    // The insert's own settings; the edits are in the shared document.
    void copySettings(juce::AudioProcessor& plugin) {
        juce::MemoryBlock settings;
        plugin.getStateInformation(settings);
        if (!settings.isEmpty()) tail->setStateInformation(settings.getData(), static_cast<int>(settings.getSize()));
    }
    // Message thread, with the audio stopped: a change the mirror could not pass on one parameter at a time.
    void syncTail(juce::AudioProcessor& plugin) {
        if (tail != nullptr && mirror.takeStale()) copySettings(plugin);
    }
    void prepareTail(double sampleRate, int blockSize) {
        if (tail == nullptr) return;
        tailWork.setSize(std::max({2, tail->getTotalNumInputChannels(), tail->getTotalNumOutputChannels()}), blockSize, false, false, true);
        tail->setNonRealtime(false);
        tail->prepareToPlay(sampleRate, blockSize);
    }
    void releaseTail() { if (tail != nullptr) tail->releaseResources(); }
    // Audio thread: adds the tails to `planar`, which holds `channels` runs of `frames`.
    void addTail(float* planar, int channels, int frames) {
        if (tail == nullptr || tailLevels.empty() || channels <= 0) return;
        if (tailWork.getNumSamples() < frames) tailWork.setSize(tailWork.getNumChannels(), frames, false, false, true);
        tailWork.clear();
        juce::MidiBuffer none;
        tail->processBlock(tailWork, none);
        if (tail->getTotalNumOutputChannels() == 1) tailWork.copyFrom(1, 0, tailWork, 0, 0, frames);
        ara::applyLevels(tailLevels, 0.0f, static_cast<double>(head.now.samples) / head.rate, 1.0 / head.rate,
                         tailWork.getWritePointer(0), channels > 1 ? tailWork.getWritePointer(1) : nullptr, frames);
        for (int c = 0; c < std::min(channels, 2); ++c)
            juce::FloatVectorOperations::add(planar + static_cast<std::size_t>(c) * static_cast<std::size_t>(frames), tailWork.getReadPointer(c), frames);
    }
    std::vector<std::uint8_t> archive() {
        if (!pending.empty()) return pending;
        if (session->document().sources.empty()) return {};
        const auto data = session->save();
        const auto* bytes = static_cast<const std::uint8_t*>(data.getData());
        return {bytes, bytes + data.getSize()};
    }
    void select(juce::AudioProcessor& plugin, std::uint32_t region) {
        if (bound && region != 0)
            if (auto* instance = dynamic_cast<juce::AudioPluginInstance*>(&plugin)) session->select(*instance, region);
    }
    // Before the instance it is bound to goes, which must be released by now.
    void reset() {
        mirror.detach();
        if (tail != nullptr) {
            tail->releaseResources();
            session->unbind(static_cast<juce::AudioPluginInstance&>(*tail));
            tail.reset();
        }
        session.reset(); audio.clear(); pending.clear(); levels.clear(); tailLevels.clear(); gain = 1.0f; bound = false;
    }
#else
    void select(juce::AudioProcessor&, std::uint32_t) {}
    void reset() {}
#endif
};

// Closing only hides it: the editor lives as long as the plug-in.
struct PluginWindow final : juce::DocumentWindow {
    explicit PluginWindow(const juce::String& name) : DocumentWindow(name, juce::Colours::black, DocumentWindow::closeButton) {}
    void closeButtonPressed() override { setVisible(false); }
};

bool showEditor(juce::AudioProcessor& plugin, std::unique_ptr<PluginWindow>& window, juce::String& error) {
    if (window == nullptr) {
        fault::Fault fault;
        if (!fault::guarded([&] {
                juce::AudioProcessorEditor* editor = plugin.createEditorAndMakeActive();
                if (editor == nullptr) editor = new juce::GenericAudioProcessorEditor(plugin);
                auto made = std::make_unique<PluginWindow>(plugin.getName());
                made->setUsingNativeTitleBar(true);
                made->setContentOwned(editor, true);
                made->setResizable(editor->isResizable(), false);
                made->centreWithSize(made->getWidth(), made->getHeight());
                window = std::move(made);
            }, fault)) {
            error = "The plug-in failed while opening its editor (" + juce::String(fault::describe(fault)) + ")";
            return false;
        }
    }
    window->setVisible(true);
    window->toFront(true);
    return true;
}

bool handleEvents(Channel& channel, std::unique_ptr<juce::AudioProcessor>& plugin,
                  double& sampleRate, int& blockSize, bool& prepared, bool& instrumentLoaded, juce::AudioBuffer<float>& work,
                  AraSlot& araSlot, std::unique_ptr<PluginWindow>& window) {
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
            bool instrument = false, forAra = false;
            if (!parseLoadPayload(payload, payloadBytes, xml, stateB64, instrument, &forAra)) {
                replyError(channel, "Malformed load message");
                continue;
            }
            PluginState state;
            state.descriptionXml = juce::String(xml);
            // The saved state may hold ARA data after the plug-in's own, which is set only once it is bound.
            ara::SlotState saved;
            juce::MemoryBlock bytes;
            if (!stateB64.empty() && bytes.fromBase64Encoding(juce::String(stateB64)))
                saved = ara::unpackSlotState(static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize());
            const juce::MemoryBlock own(saved.plugin.data(), saved.plugin.size());
            state.stateBase64 = forAra || own.isEmpty() ? juce::String() : own.toBase64Encoding();
            juce::String error;
            fault::Fault fault;
            auto created = instantiatePlugin(state, instrument, sampleRate > 0.0 ? sampleRate : 44100.0, error, &createVst3Instance, &fault, false);
            if (!created) {
                replyError(channel, error.isNotEmpty() ? error : juce::String("Could not load the plugin"));
                continue;
            }
            window.reset();   // before the processor it edits
            if (plugin != nullptr && prepared) plugin->releaseResources();
            araSlot.reset();
            plugin = std::move(created);
            plugin->setPlayHead(&araSlot.head);
            instrumentLoaded = instrument;
            prepared = false;
            if (forAra) {
               #if JUCE_PLUGINHOST_ARA
                bool ok = false;
                if (!fault::guarded([&] {
                        ok = araSlot.bind(*plugin, error);
                        if (ok && !own.isEmpty()) plugin->setStateInformation(own.getData(), static_cast<int>(own.getSize()));
                    }, fault)) {
                    replyError(channel, "Plugin crashed while joining the ARA document (" + juce::String(fault::describe(fault)) + ")");
                    std::_Exit(4);
                }
                if (!ok) { replyError(channel, error); araSlot.reset(); plugin.reset(); continue; }
                araSlot.description = state.descriptionXml;
                araSlot.pending = std::move(saved.archive);
               #else
                replyError(channel, "This build cannot host ARA");
                plugin.reset();
                continue;
               #endif
            }
            replyOk(channel);
        } else if (type == Msg::getState) {
            if (plugin == nullptr) {
                replyError(channel, "No plugin loaded");
                continue;
            }
            juce::MemoryBlock block;
            fault::Fault fault;
            if (!fault::guarded([&] {
                    plugin->getStateInformation(block);
                   #if JUCE_PLUGINHOST_ARA
                    if (araSlot.bound) {
                        const auto* own = static_cast<const std::uint8_t*>(block.getData());
                        const auto packed = ara::packSlotState({{own, own + block.getSize()}, araSlot.archive()});
                        block.replaceAll(packed.data(), packed.size());
                    }
                   #endif
                }, fault)) {
                replyError(channel, "Plugin crashed while saving its state (" + juce::String(fault::describe(fault)) + ")");
                std::_Exit(4);   // like a crash while processing: the host sees a dead worker and restores a new one
            }
            const auto text = block.toBase64Encoding().toStdString();
            if (sizeof(proto::Envelope) + text.size() > channel.header().eventCapacity) {
                replyError(channel, "State too large for the event ring");
                continue;
            }
            std::vector<std::uint8_t> out;
            encode(Msg::state, text.data(), static_cast<std::uint32_t>(text.size()), out);
            channel.workerToHostEvents().tryPush(out.data(), static_cast<std::uint32_t>(out.size()));
        } else if (type == Msg::araDocument) {
           #if JUCE_PLUGINHOST_ARA
            const auto message = ara::decodeDocument(payload, payloadBytes);
            if (plugin == nullptr || !araSlot.bound || !message) {
                replyError(channel, "No ARA plugin to give the document to");
                continue;
            }
            juce::String error;
            fault::Fault fault;
            bool ok = false;
            if (!fault::guarded([&] {
                    // A renderer's regions change only while it is not processing.
                    if (prepared) { plugin->releaseResources(); araSlot.releaseTail(); }
                    ok = araSlot.apply(*message, error);
                    if (prepared) {
                        plugin->prepareToPlay(sampleRate, blockSize);
                        araSlot.updateTail(*plugin, sampleRate, blockSize);
                    }
                }, fault)) {
                replyError(channel, "Plugin crashed while editing the ARA document (" + juce::String(fault::describe(fault)) + ")");
                std::_Exit(4);
            }
            if (ok) replyOk(channel); else replyError(channel, error);
           #else
            replyError(channel, "This build cannot host ARA");
           #endif
        } else if (type == Msg::araNotes) {
           #if JUCE_PLUGINHOST_ARA
            std::uint32_t region = 0;
            if (payloadBytes >= sizeof region) std::memcpy(&region, payload, sizeof region);
            if (!araSlot.bound) { replyError(channel, "No ARA plug-in loaded"); continue; }
            std::vector<ara::Note> notes;
            fault::Fault fault;
            if (!fault::guarded([&] { notes = araSlot.session->notes(region, 20000); }, fault)) {
                replyError(channel, "Plugin crashed while reading its notes (" + juce::String(fault::describe(fault)) + ")");
                std::_Exit(4);
            }
            std::vector<std::uint8_t> out;
            encode(Msg::state, notes.data(), static_cast<std::uint32_t>(notes.size() * sizeof(ara::Note)), out);
            if (!channel.workerToHostEvents().tryPush(out.data(), static_cast<std::uint32_t>(out.size())))
                replyError(channel, "Too many notes to return");
           #else
            replyError(channel, "This build cannot host ARA");
           #endif
        } else if (type == Msg::showEditor) {
            std::uint32_t region = 0;
            if (payloadBytes >= sizeof region) std::memcpy(&region, payload, sizeof region);
            juce::String error;
            if (plugin == nullptr) replyError(channel, "No plugin loaded");
            else if (!showEditor(*plugin, window, error)) replyError(channel, error);
            else {
                araSlot.select(*plugin, region);
                replyOk(channel);
            }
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
            araSlot.head.rate = sampleRate;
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
               #if JUCE_PLUGINHOST_ARA
                if (araSlot.bound) {
                    araSlot.releaseTail();
                    araSlot.updateTail(*plugin, sampleRate, blockSize);
                }
               #endif
            }, fault);
            if (!ok) {
                replyError(channel, "Plugin crashed while preparing (" + juce::String(fault::describe(fault)) + ")");
                std::_Exit(4);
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

    HostHead head;   // before the plug-in, which reads it for as long as it lives
    std::unique_ptr<juce::AudioProcessor> plugin;
    AraSlot araSlot{head};
    juce::AudioBuffer<float> work(2, 512);
    std::vector<float> planar(static_cast<std::size_t>(channel->header().maxChannels) * channel->header().maxFrames);
    double sampleRate = 44100.0;
    int blockSize = 512;
    bool prepared = false;
    bool instrumentLoaded = false;   // the host sends MIDI only to an instrument; a hosted VST3 may not report acceptsMidi() faithfully

    std::unique_ptr<PluginWindow> window;   // after the plug-in, so it goes first
    std::mutex pluginLock;                  // the plug-in's setup, between the message thread and the audio thread
    std::atomic<bool> quit{false};
    std::atomic<int> exitCode{0};

    std::thread audio([&] {
        std::uint64_t lastHostBeat = port.hostBeat();
        std::int64_t lastHostChange = nowMicros();
        while (!quit.load() && !port.shutdownRequested()) {
            port.beat();
            const std::uint64_t hb = port.hostBeat();
            if (hb != lastHostBeat) { lastHostBeat = hb; lastHostChange = nowMicros(); }
            else if (nowMicros() - lastHostChange > 10'000'000) { exitCode = 3; break; }   // 10s: host may block on another plugin load

            WorkerPort::Block block;
            if (!port.next(block)) {
                std::this_thread::yield();
                continue;
            }
            const std::lock_guard<std::mutex> lock(pluginLock);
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
            // The host's transport leads the block's extra bytes; an instrument's MIDI follows it.
            constexpr auto ahead = static_cast<std::uint32_t>(sizeof(Transport));
            araSlot.head.now = {};
            if (block.midiBytes >= ahead) std::memcpy(&araSlot.head.now, block.midi, sizeof(Transport));
            juce::MidiBuffer midi;
            if (block.midiBytes > ahead && instrumentLoaded)
                forEachMidiEvent(block.midi + ahead, block.midiBytes - ahead, [&](std::uint32_t at, const std::uint8_t* bytes, std::uint32_t length) {
                    midi.addEvent(bytes, static_cast<int>(length), static_cast<int>(std::min<std::uint32_t>(at, std::max<std::uint32_t>(block.frames, 1u) - 1u)));
                });
            fault::Fault fault;
            const bool ok = fault::guarded([&] { plugin->processBlock(work, midi); }, fault);
            if (!ok) {
                // Crash inside process: silence this block; the host watchdog will see us die if we abort.
                // Prefer answering then exiting so the host gets a clean "dead" rather than a hang.
                std::fill(planar.begin(), planar.begin() + static_cast<std::ptrdiff_t>(channels) * frames, 0.0f);
                port.respond(block.sequence, block.channels, block.frames, planar.data());
                std::_Exit(4);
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
           #if JUCE_PLUGINHOST_ARA
            if (araSlot.bound && channels > 0)
                ara::applyLevels(araSlot.levels, araSlot.gain, static_cast<double>(araSlot.head.now.samples) / araSlot.head.rate, 1.0 / araSlot.head.rate,
                                 planar.data(), channels > 1 ? planar.data() + frames : nullptr, frames);
            if (araSlot.bound && !fault::guarded([&] { araSlot.addTail(planar.data(), channels, frames); }, fault)) std::_Exit(4);
           #endif
            // An ARA renderer replaces its input with the regions it was given. What the host still plays itself (a warped
            // clip, monitoring) arrives as that input, so it is added back.
            if (araSlot.bound)
                for (int c = 0; c < channels; ++c)
                    juce::FloatVectorOperations::add(planar.data() + static_cast<std::size_t>(c) * static_cast<std::size_t>(frames),
                                                     block.samples + static_cast<std::size_t>(c) * static_cast<std::size_t>(frames), frames);
            port.respond(block.sequence, block.channels, block.frames, planar.data());
        }

    quit = true;
    });

    while (!quit.load() && !port.shutdownRequested()) {
        {
            const std::lock_guard<std::mutex> lock(pluginLock);
            handleEvents(*channel, plugin, sampleRate, blockSize, prepared, instrumentLoaded, work, araSlot, window);
           #if JUCE_PLUGINHOST_ARA
            if (plugin != nullptr && araSlot.bound) {
                fault::Fault fault;
                if (!fault::guarded([&] { araSlot.syncTail(*plugin); }, fault)) std::_Exit(4);
            }
           #endif
            port.setState(plugin != nullptr && prepared ? WorkerState::ready : WorkerState::starting);
        }
       #if JUCE_WINDOWS
        // Outside the lock: moving the window or holding a menu open loops in here.
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 1, QS_ALLINPUT);
        for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) { TranslateMessage(&message); DispatchMessageW(&message); }
       #else
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
       #endif
    }
    quit = true;
    audio.join();
    window.reset();

    if (plugin) {
        fault::Fault fault;
        fault::guarded([&] { plugin->releaseResources(); araSlot.reset(); }, fault);
        auto* raw = plugin.release();
        fault::guarded([&] { delete raw; }, fault);
    }
    return exitCode.load();
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: AlienPluginWorker <channel-name>\n";
        return 1;
    }
    return workerMain(argv[1]);
}
