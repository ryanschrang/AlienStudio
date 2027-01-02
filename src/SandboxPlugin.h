#pragma once
// Host-side out-of-process VST3 effect hosting (roadmap 8.2 part 2 / B7).
//
// Owns a Sandbox supervisor, loads one VST3 into AlienPluginWorker over the event rings, and
// exchanges audio blocks on the audio thread. Stock devices stay in-process. A VST3 instrument can run here
// too (part 3): its MIDI is sent in the same frame as each block, and only its main stereo output is used
// (no aux outputs). Editors and sidechain buses come later. Opt-in via PluginHost::sandboxEnabled.
//
// Crash recovery (part 5): the host keeps a recent copy of the plugin state (asked from the worker every
// few seconds and whenever the project saves). When the worker dies or stalls, service() restarts it and
// walks load (with that state) -> prepare -> ready without blocking the message thread. The audio
// thread hears silence meanwhile. A stalled worker is killed and replaced, which also drops any stale
// queued blocks. After too many restarts in a minute the slot is given up and reported as failed.
//
// Late workers (PLUG-01): all sandboxed plugins of one audio callback share one wait (CallbackDeadline.h). A plugin
// that keeps missing it is bypassed until it is prepared again, loaded again or its worker is replaced.
#include "AraSharedAudio.h"
#include "AraWire.h"
#include "CallbackDeadline.h"
#include "PluginRuntime.h"
#include "PluginState.h"
#include "SandboxProtocol.h"
#include "StockEffects.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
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
class SandboxedPlugin final : public juce::AudioProcessor, public CallbackDeadlineUser {
public:
    static constexpr std::int64_t offlineWaitMicros = 2'000'000;   // an export waits for the worker; live audio cannot

    // Largest MIDI payload one block carries to the worker (see ChannelConfig::midiBytes).
    static constexpr std::uint32_t midiBytesPerBlock = 16 * 1024;
    // The room an audio block needs beside its samples: the transport, and an instrument's MIDI.
    static constexpr std::uint32_t frameExtraBytes(bool isInstrument) noexcept {
        return static_cast<std::uint32_t>(sizeof(sandbox::proto::Transport)) + (isInstrument ? midiBytesPerBlock : 0u);
    }

    SandboxedPlugin(std::unique_ptr<sandbox::Sandbox> owned,
                    juce::PluginDescription descriptionToKeep,
                    juce::MemoryBlock initialState,
                    double preparedRate,
                    int preparedBlock,
                    int latencySamples,
                    float tailSeconds,
                    bool isInstrumentPlugin = false,
                    bool boundForAra = false)
        : juce::AudioProcessor(isInstrumentPlugin
                                   ? BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)
                                   : BusesProperties()
                                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
          instrument(isInstrumentPlugin),
          araBound(boundForAra),
          sandbox(std::move(owned)),
          description(std::move(descriptionToKeep)),
          cachedState(std::move(initialState)),
          sampleRate(preparedRate),
          blockSize(preparedBlock),
          latency(latencySamples),
          tail(tailSeconds) {
        scratch.resize(static_cast<std::size_t>(2) * static_cast<std::size_t>(std::max(preparedBlock, 512)));
        midiOut.resize(frameExtraBytes(instrument));   // allocated here, never on the audio thread
        setLatencySamples(latency);
        if (sandbox != nullptr) sandbox::proto::registerSandbox(sandbox.get());
    }

    ~SandboxedPlugin() override {
        if (sandbox != nullptr) sandbox::proto::unregisterSandbox(sandbox.get());
        sandbox.reset();
    }

    const juce::String getName() const override { return description.name; }
    bool acceptsMidi() const override { return instrument; }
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
            takeSnapshot(araBound ? 5'000'000 : 250'000);   // an ARA archive can take a while to write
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
        tryAgain();
        sampleRate = rate;
        blockSize = samplesPerBlock;
        if (!changed || sandbox == nullptr || failed.load(std::memory_order_acquire)) return;
        // Device rate/block changes: tell the worker (message thread; audio is detached for prepareSlot).
        if (!sandbox::proto::pushPrepare(*sandbox, rate, samplesPerBlock)) {
            failed.store(true, std::memory_order_release);
            return;
        }
        const HostRequest request(*this);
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
    void bindCallbackDeadline(CallbackDeadline* deadline) noexcept override { callbackDeadline = deadline; }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        if (failed.load(std::memory_order_acquire) || sandbox == nullptr || sandbox->hostPort() == nullptr) {
            midi.clear();
            buffer.clear();
            throw std::runtime_error("sandboxed plugin worker is unavailable");
        }
        // Audio-thread heartbeat: keeps this worker alive even if the message thread is blocked in a load.
        sandbox->hostPort()->beat();
        const bool live = !isNonRealtime();
        if (live && lateBypass.load(std::memory_order_acquire)) {   // an effect passes its input on
            midi.clear();
            if (instrument) buffer.clear();
            return;
        }
        // Outside a device callback (nothing started the shared deadline) a block has its own.
        CallbackDeadline own;
        auto* deadline = callbackDeadline != nullptr && callbackDeadline->running() ? callbackDeadline : &own;
        if (deadline == &own) own.begin(buffer.getNumSamples(), sampleRate);
        const int channels = std::min(2, buffer.getNumChannels());
        const int frames = buffer.getNumSamples();
        if (channels <= 0 || frames <= 0) return;
        float* outs[2]{buffer.getWritePointer(0), channels > 1 ? buffer.getWritePointer(1) : buffer.getWritePointer(0)};
        const float* ins[2]{buffer.getReadPointer(0), channels > 1 ? buffer.getReadPointer(1) : buffer.getReadPointer(0)};
        // HostPort::exchange expects non-overlapping in/out; copy input into scratch when they alias.
        float* scratchPtrs[2]{scratch.data(), scratch.data() + static_cast<std::size_t>(frames)};
        for (int c = 0; c < channels; ++c)
            std::memcpy(scratchPtrs[c], ins[c], sizeof(float) * static_cast<std::size_t>(frames));
        std::uint32_t midiBytes = 0;
        if (instrument) midiBytes = packMidi(midi, frames, sandbox->hostPort()->midiCapacity());
        const auto transport = readTransport();
        std::memcpy(midiOut.data(), &transport, sizeof transport);
        midi.clear();   // nothing is passed back: an instrument's MIDI output is not carried over yet
        const auto staleBefore = sandbox->hostPort()->stats().stale;
        const auto wait = live ? deadline->remaining(CallbackDeadline::nowMicros()) : offlineWaitMicros;
        const auto result = sandbox->hostPort()->exchange(scratchPtrs, channels, outs, channels, frames, wait,
                                                          midiOut.data(), static_cast<std::uint32_t>(sizeof transport) + midiBytes);
        if (instrument) settleMidi(result);
        if (live) judge(result, frames, *deadline, sandbox->hostPort()->stats().stale != staleBefore);
        for (int c = channels; c < buffer.getNumChannels(); ++c)
            buffer.clear(c, 0, frames);
    }

    // Message thread (~50 ms). Returns true when the slot has been given up and should be treated as faulted.
    bool service() {
        if (sandbox == nullptr || failed.load(std::memory_order_acquire)) return true;
        const auto now = sandbox::Sandbox::nowMillis();
        if (bypassedAsLate() && getLatencySamples() != 0) setLatencySamples(0);   // what bypasses it is not delayed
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
        // Writing an ARA archive holds up the worker's audio, so an ARA slot is asked far less often.
        if (now - lastSnapshotMillis >= (araBound ? 12 * snapshotIntervalMillis : snapshotIntervalMillis)) {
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
    // MIDI events that did not fit a block (dropped; their note-offs are carried to the next block).
    std::uint32_t droppedMidiEvents() const noexcept { return midiDropped.load(std::memory_order_relaxed); }

    bool isAra() const noexcept { return araBound; }
    const std::vector<std::uint8_t>& araDocument() const noexcept { return document; }   // as last given, encoded
    // The notes the ARA plug-in has for a region, edits included. The first call for a source waits for its analysis.
    std::vector<ara::Note> araNotes(std::uint32_t region, juce::String& error) {
        if (!araBound || recovery != Recovery::none || sandbox == nullptr || hasFailed()) { error = "No ARA plug-in is ready"; return {}; }
        const HostRequest request(*this);
        if (!sandbox::proto::push(*sandbox, sandbox::proto::Msg::araNotes, &region, sizeof region)) { error = "Could not reach the plug-in worker"; return {}; }
        const auto reply = sandbox::proto::waitReply(*sandbox, 30'000'000, true);
        if (!reply.ok) { error = juce::String(reply.error); return {}; }
        std::vector<ara::Note> notes(reply.state.size() / sizeof(ara::Note));
        if (!notes.empty()) std::memcpy(notes.data(), reply.state.data(), notes.size() * sizeof(ara::Note));
        return notes;
    }
    // The window belongs to the worker, where the plug-in is. `region` is the ARA region it should show (0: none).
    bool showEditor(std::uint32_t region, juce::String& error) {
        if (recovery != Recovery::none || sandbox == nullptr || hasFailed()) { error = "The plug-in is restarting or has failed"; return false; }
       #if JUCE_WINDOWS
        ::AllowSetForegroundWindow(ASFW_ANY);   // or the worker's window opens behind ours
       #endif
        const HostRequest request(*this);
        if (!sandbox::proto::push(*sandbox, sandbox::proto::Msg::showEditor, &region, sizeof region)) { error = "Could not reach the plug-in worker"; return false; }
        const auto reply = sandbox::proto::waitReply(*sandbox, 30'000'000);
        if (!reply.ok) error = juce::String(reply.error);
        return reply.ok;
    }
    // Message thread: what the plug-in is to render. The audio files it names must stay until this is replaced or the
    // plug-in is destroyed. Kept, so a replacement worker is told again.
    bool setAraDocument(const ara::DocumentMessage& message, juce::String& error) {
        if (!araBound) { error = "This slot is not bound for ARA"; return false; }
        auto next = ara::encodeDocument(message);
        if (recovery != Recovery::none) { document = std::move(next); return true; }   // the replacement is given it
        document.swap(next);
        const HostRequest request(*this);
        const bool sent = sandbox != nullptr && !hasFailed() && pushDocument();
        const auto reply = sent ? sandbox::proto::waitReply(*sandbox, 60'000'000) : sandbox::proto::Reply{};
        if (reply.ok) return true;
        document.swap(next);   // not taken: what the worker still has is the one before
        error = sent ? juce::String(reply.error) : juce::String("Could not send the ARA document to the worker");
        return false;
    }

    // Live blocks whose answer did not come in time, since the plugin was loaded. Any thread.
    std::uint64_t lateBlocks() const noexcept { return lateCount.load(std::memory_order_relaxed); }
    bool bypassedAsLate() const noexcept { return lateBypass.load(std::memory_order_acquire); }
    // Message thread: true once for each time the plugin was bypassed for being late.
    bool takeLateNotice() noexcept { return lateNotice.exchange(false, std::memory_order_acq_rel); }
    bool hasFailed() const noexcept { return failed.load(std::memory_order_acquire); }
    sandbox::Sandbox* supervisor() noexcept { return sandbox.get(); }

private:
    // Message thread, around a request the worker may stop its audio for (a save, an ARA edit): the blocks held up
    // meanwhile are not the plugin's fault. It outlasts the request, which may give up first, until the worker answers.
    struct HostRequest {
        explicit HostRequest(SandboxedPlugin& p) noexcept : plugin(p) {
            plugin.requests.fetch_add(1, std::memory_order_acq_rel);
            plugin.heldByRequest.store(true, std::memory_order_release);
        }
        ~HostRequest() { plugin.requests.fetch_sub(1, std::memory_order_acq_rel); }
        HostRequest(const HostRequest&) = delete;
        HostRequest& operator=(const HostRequest&) = delete;
        SandboxedPlugin& plugin;
    };

    // Message thread: a bypassed plugin is used again, with nothing held against it.
    void tryAgain() {
        forgive.store(true, std::memory_order_release);
        lateBypass.store(false, std::memory_order_release);
        if (getLatencySamples() != latency) setLatencySamples(latency);
    }

    // Audio thread, after a live exchange. `answered`: an answer to an earlier block came in meanwhile.
    void judge(sandbox::HostPort::Result result, int frames, CallbackDeadline& deadline, bool answered) noexcept {
        using Result = sandbox::HostPort::Result;
        if (forgive.exchange(false, std::memory_order_acq_rel)) meter.reset();
        const bool late = result == Result::timedOut || result == Result::queueFull;
        const bool held = heldByRequest.load(std::memory_order_acquire);
        if (held && (answered || result == Result::ok) && requests.load(std::memory_order_acquire) == 0)
            heldByRequest.store(false, std::memory_order_release);
        if (result == Result::ok) meter.onTime(CallbackDeadline::durationMicros(frames, sampleRate));
        if (!late) return;
        lateCount.fetch_add(1, std::memory_order_relaxed);
        if (!deadline.takeBlame() || held || !meter.late(deadline.period())) return;
        panicNext.store(true, std::memory_order_release);   // an instrument may be holding notes when it is used again
        lateNotice.store(true, std::memory_order_release);
        lateBypass.store(true, std::memory_order_release);
    }

    // A note-off or all-notes-off (three bytes) that must not be lost, or a stuck note follows.
    struct Release { std::array<std::uint8_t, 3> bytes{}; };
    struct ReleaseList {
        static constexpr int capacity = 128;
        std::array<Release, capacity> items{};
        int count{0};
        bool add(const std::uint8_t* b, int n) noexcept {
            if (n < 1 || n > 3 || count >= capacity) return false;
            Release r;
            for (int i = 0; i < n; ++i) r.bytes[static_cast<std::size_t>(i)] = b[i];
            items[static_cast<std::size_t>(count++)] = r;
            return true;
        }
    };
    static bool isRelease(const std::uint8_t* b, int n) noexcept {
        if (n < 1 || n > 3) return false;
        const auto kind = static_cast<std::uint8_t>(b[0] & 0xf0);
        if (kind == 0x80) return true;                                          // note off
        if (kind == 0x90) return n == 3 && b[2] == 0;                           // note on with velocity 0
        return kind == 0xb0 && n >= 2 && (b[1] == 120 || b[1] == 123);          // all sound off / all notes off
    }

    // Audio thread. Writes this block's MIDI into midiOut: a panic first if a replacement worker just started,
    // then note-offs carried over from a block that was not delivered, then the block's own events.
    std::uint32_t packMidi(const juce::MidiBuffer& midi, int frames, std::uint32_t capacityFromTransport) noexcept {
        constexpr auto ahead = static_cast<std::uint32_t>(sizeof(sandbox::proto::Transport));   // written before the MIDI
        const auto room = std::min<std::uint32_t>(static_cast<std::uint32_t>(midiOut.size()), capacityFromTransport);
        sandbox::proto::MidiWriter writer{midiOut.data() + ahead, room > ahead ? room - ahead : 0, 0};
        sentReleases.count = 0;
        unsentReleases.count = 0;
        if (panicNext.exchange(false, std::memory_order_acq_rel)) {
            for (std::uint8_t ch = 0; ch < 16; ++ch) {
                const std::uint8_t soundOff[3]{static_cast<std::uint8_t>(0xb0 | ch), 120, 0};
                const std::uint8_t notesOff[3]{static_cast<std::uint8_t>(0xb0 | ch), 123, 0};
                writer.add(0, soundOff, 3);
                writer.add(0, notesOff, 3);
            }
        }
        for (int i = 0; i < carry.count; ++i)
            if (!writer.add(0, carry.items[static_cast<std::size_t>(i)].bytes.data(), 3)) panicNext.store(true, std::memory_order_release);
        carry.count = 0;
        for (const auto meta : midi) {
            const int n = meta.numBytes;
            const bool release = isRelease(meta.data, n);
            const auto at = static_cast<std::uint32_t>(std::clamp(meta.samplePosition, 0, std::max(frames - 1, 0)));
            if (n > 0 && writer.add(at, meta.data, static_cast<std::uint32_t>(n))) {
                if (release && !sentReleases.add(meta.data, n)) panicNext.store(true, std::memory_order_release);
            } else {
                midiDropped.fetch_add(1, std::memory_order_relaxed);
                if (release && !unsentReleases.add(meta.data, n)) panicNext.store(true, std::memory_order_release);
            }
        }
        return writer.used;
    }

    // Audio thread. The host's playhead, as the worker gives it to the plug-in.
    sandbox::proto::Transport readTransport() const noexcept {
        using T = sandbox::proto::Transport;
        T t;
        auto* head = getPlayHead();
        if (head == nullptr) return t;
        const auto now = head->getPosition();
        if (!now.hasValue()) return t;
        t.flags = T::present | (now->getIsPlaying() ? T::playing : 0u) | (now->getIsRecording() ? T::recording : 0u)
                | (now->getIsLooping() ? T::looping : 0u);
        t.samples = now->getTimeInSamples().orFallback(0);
        if (const auto tempo = now->getBpm()) { t.flags |= T::hasTempo; t.tempo = *tempo; }
        if (const auto ppq = now->getPpqPosition()) { t.flags |= T::hasPpq; t.ppq = *ppq; }
        if (const auto bar = now->getPpqPositionOfLastBarStart()) { t.flags |= T::hasBarStart; t.barStart = *bar; }
        if (const auto signature = now->getTimeSignature()) { t.flags |= T::hasMeter; t.numerator = signature->numerator; t.denominator = signature->denominator; }
        if (const auto loop = now->getLoopPoints()) { t.flags |= T::hasLoop; t.loopStart = loop->ppqStart; t.loopEnd = loop->ppqEnd; }
        return t;
    }

    // Audio thread, after the exchange. A block the worker never received (queue full) takes its note-offs along
    // to the next block; a block that was sent keeps none, so nothing is released twice.
    void settleMidi(sandbox::HostPort::Result result) noexcept {
        using Result = sandbox::HostPort::Result;
        const bool notDelivered = result == Result::queueFull || result == Result::tooLarge;
        for (int i = 0; i < unsentReleases.count; ++i)
            if (!carry.add(unsentReleases.items[static_cast<std::size_t>(i)].bytes.data(), 3)) panicNext.store(true, std::memory_order_release);
        if (notDelivered)
            for (int i = 0; i < sentReleases.count; ++i)
                if (!carry.add(sentReleases.items[static_cast<std::size_t>(i)].bytes.data(), 3)) panicNext.store(true, std::memory_order_release);
        // While the worker is down every block ends here, so the first block that reaches its replacement opens with
        // all-sound-off and all-notes-off. (Not set when the replacement comes up: that could cut a note begun since.)
        if (result == Result::unavailable) panicNext.store(true, std::memory_order_release);
    }

    enum class Recovery { none, starting, loading, documenting, preparing, readying };
    static constexpr std::int64_t snapshotIntervalMillis = 5'000;
    static constexpr int maxRestartsPerWindow = 3;
    static constexpr std::int64_t restartWindowMillis = 60'000;

    bool pushDocument() {
        return sandbox::proto::push(*sandbox, sandbox::proto::Msg::araDocument, document.data(), static_cast<std::uint32_t>(document.size()));
    }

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
        const HostRequest request(*this);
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
                                          cachedState.toBase64Encoding().toStdString(), instrument, araBound)
                && !sandbox::proto::pushLoad(*sandbox, descriptionXml.toStdString(), loadedStateBase64.toStdString(), instrument, araBound))
                return giveUp();
            recovery = Recovery::loading;
            recoveryDeadline = now + 30'000;
            break;
        case Recovery::loading: {
            sandbox::proto::Reply reply;
            if (!sandbox::proto::tryReadReply(*sandbox, replyFrame, reply, false)) break;
            if (!reply.ok) return giveUp();
            if (!document.empty()) {
                if (!pushDocument()) return giveUp();
                recovery = Recovery::documenting;
                recoveryDeadline = now + 60'000;
                break;
            }
            if (!sandbox::proto::pushPrepare(*sandbox, sampleRate, blockSize)) return giveUp();
            recovery = Recovery::preparing;
            recoveryDeadline = now + 15'000;
            break;
        }
        case Recovery::documenting: {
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
                tryAgain();
            }
            break;
        case Recovery::none:
            break;
        }
        return false;
    }

    const bool instrument;
    const bool araBound;
    std::vector<std::uint8_t> document;   // the last ARA document, encoded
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
    std::vector<std::uint8_t> midiOut;                    // this block's transport, then an instrument's MIDI
    ReleaseList carry, sentReleases, unsentReleases;      // audio thread only
    std::atomic<bool> panicNext{false};                   // send all-sound-off / all-notes-off at the start of the next block
    std::atomic<std::uint32_t> midiDropped{0};
    std::atomic<bool> failed{false};
    CallbackDeadline* callbackDeadline{};                 // the runtime's, shared by every sandboxed plugin in it
    LatenessMeter meter;                                  // audio thread only
    std::atomic<std::uint64_t> lateCount{0};
    std::atomic<bool> lateBypass{false}, lateNotice{false}, forgive{false};
    std::atomic<int> requests{0};
    std::atomic<bool> heldByRequest{false};
};

// Starts AlienPluginWorker, loads a VST3 effect or instrument into it, and returns a SandboxedPlugin already
// prepared. Stock devices are refused (they stay on the in-process path). `instrument` must match the plugin.
inline std::unique_ptr<juce::AudioProcessor> instantiateSandboxedPlugin(
    const PluginState& state, bool instrument, double rate, const juce::File& workerExecutable, juce::String& error, bool forAra = false) {
    error.clear();
    if (!workerExecutable.existsAsFile()) { error = "Plugin worker not found: " + workerExecutable.getFullPathName(); return {}; }

    juce::PluginDescription description;
    auto xml = juce::parseXML(state.descriptionXml);
    if (!xml || !description.loadFromXml(*xml) || description.pluginFormatName != "VST3") {
        error = "Invalid VST3 description";
        return {};
    }
    if (stock::isStock(description)) { error = "Stock devices stay in-process"; return {}; }
    if (description.isInstrument != instrument) { error = "Choose an instrument for the instrument slot, or an effect for FX"; return {}; }

    const auto loadPayload = sandbox::proto::makeLoadPayload(
        state.descriptionXml.toStdString(), state.stateBase64.toStdString(), instrument, forAra);
    // One event frame must hold the whole load payload (description + state). Size the ring for it.
    const auto needEvents = static_cast<std::uint32_t>(sizeof(sandbox::proto::Envelope) + loadPayload.size() + 64);
    constexpr std::uint32_t minEvents = 256 * 1024;
    // An ARA document and archive cross the same ring, and an archive can run to megabytes.
    const std::uint32_t eventBytes = std::max(forAra ? 16u * 1024 * 1024 : minEvents, needEvents);

    sandbox::Sandbox::Settings settings;
    settings.channel.maxChannels = 2;
    settings.channel.maxFrames = static_cast<std::uint32_t>(PluginRuntime::blockSize);
    settings.channel.audioBlocks = 4;
    settings.channel.eventBytes = eventBytes;
    settings.channel.midiBytes = SandboxedPlugin::frameExtraBytes(instrument);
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
                                                    reply.info.latencySamples, reply.info.tailSeconds, instrument, forAra);
    plugin->setDescriptionXml(state.descriptionXml);
    plugin->setLoadedState(state.stateBase64);
    return plugin;
}

} // namespace alien
