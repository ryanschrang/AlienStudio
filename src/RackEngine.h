#pragma once
// Audio-thread half of the Channel Rack: a sample-accurate step clock with
// swing, and a shared pool of sample/synth voices with pitch, pan, velocity, probability,
// gate, nudge, ratchets, choke groups, mute and solo. Real-time safe: no allocation, locks, or I/O,
// and nothing here touches the message thread's data except the immutable
// Snapshot and the immutable decoded samples it is given.
#include "RackModel.h"
#include "SessionAudioClip.h"
#include "SessionCapacity.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace alien::rack {

// Counts sixteenth-note grid lines, one call per sample. Every second line
// (odd grid index) is delayed by `swing` x half a step, so 0 is straight and 1
// puts the off-beat three quarters of the way to the next beat. Intervals are
// fractional, so tempo is exact over any length of time.
class RackClock {
public:
    void reset() noexcept { untilGrid = 0.0; grid = 0; delayCount = 0; delayedGrid = 0; }
    // Returns the absolute grid index (0, 1, 2, ...) of the step that starts on
    // this sample, or -1. The first call after reset() starts step 0.
    std::int64_t next(double sampleRate, double bpm, double swing) noexcept {
        std::int64_t fire = -1;
        if (delayCount > 0 && --delayCount == 0) fire = delayedGrid;
        if (untilGrid <= 0.0) {
            // A tempo that is not a number (std::clamp passes NaN straight through) would make
            // the interval NaN and freeze the clock for good, so it plays at 120 instead.
            const double tempo = std::isfinite(bpm) ? std::clamp(bpm, 1.0, 1000.0) : 120.0;
            const double interval = sampleRate * 60.0 / (tempo * 4.0);
            const std::int64_t index = grid++;
            const std::int64_t delay = (index & 1) != 0 && std::isfinite(swing)
                ? static_cast<std::int64_t>(std::llround(std::clamp(swing, 0.0, 1.0) * 0.5 * interval)) : 0;
            if (delay <= 0) fire = index;
            else { delayCount = delay; delayedGrid = index; }
            untilGrid += interval;
        }
        untilGrid -= 1.0;
        return fire;
    }
private:
    double untilGrid{};
    std::int64_t grid{}, delayCount{}, delayedGrid{};
};

class RackPlayer {
public:
    static constexpr int voiceCount = 64;
    static constexpr std::uint64_t noLaunchRequest = std::numeric_limits<std::uint64_t>::max();
    // One transport slot for the Rack menu, one per Session track, and four Song lanes.
    // Voices (64) and pending hits remain a single shared pool (pending room is reserved per channel).
    static constexpr int launchSlots = maxSessionTracks + 1;
    static constexpr int timelineSlots = 4;
    using LaunchSources = std::array<std::uint64_t, launchSlots>;
    static LaunchSources noRequests() noexcept { LaunchSources r; r.fill(noLaunchRequest); return r; }
    struct LaunchTick { int sample{}; std::int64_t grid{}; };
    // Hits waiting for their nudge or ratchet time: at most every channel's ratchets of two
    // overlapping steps (a step nudged a whole step late meets the next one's hits).
    // T1-04 D8: the queue is reserved a channel at a time (reserveChannels), so it holds
    // pendingPerChannel hits for each channel reserved, up to maxPending.
    static constexpr int pendingPerChannel = maxRatchet * 2 + static_cast<int>(PianoRollPattern::maxNotes);
    static constexpr int maxPending = maxChannels * pendingPerChannel;
    static constexpr int masterBus = maxSessionTracks;  // buses 0..maxSessionTracks-1 are Session tracks
    static constexpr int busCount = maxSessionTracks + 1;
    using SampleTable = std::array<std::atomic<const SessionAudioClip*>, maxChannels>;
    // A channel played by a plugin instrument (T1-09) makes no sound here: its hits become notes for the plugin,
    // with the same timing, gates, ratchets, choke groups, mute and solo as any other channel. The owner reads
    // them after each block (midiNotes), plays them into the plugins, and clears them. velocity 0 is a note-off.
    // T1-04 D9: a block's list keeps room for the note-off of every plugin note playing, so a note-off is never
    // lost: a plugin hit that would leave no room for its own note-off is not played, and is counted (droppedHits).
    // MIDI-08 part 7: a note with MPE expression plays on a MIDI channel of its own (midiChannel 2..16; plain notes
    // stay on 1). Its note-on carries the start of its curve (bend 0..16383 over +/-48 semitones, pressure and slide
    // 0..127); while it plays, entries with note -1 carry whichever of the three changed (-1: unchanged).
    struct MidiNote { int channel{}, sample{}, note{}; float velocity{}; int midiChannel{1}, bend{-1}, pressure{-1}, slide{-1}; };
    struct MidiExpression { int bend{8192}, pressure{}, slide{64}; };
    static MidiExpression midiExpression(NoteExpression::Value value) noexcept {
        auto finite = [](double x) { return std::isfinite(x) ? x : 0.0; };
        return {std::clamp(static_cast<int>(std::lround(8192.0 + finite(value.bendSemitones) / 48.0 * 8192.0)), 0, 16383),
                std::clamp(static_cast<int>(std::lround(finite(value.pressure) * 127.0)), 0, 127),
                std::clamp(static_cast<int>(std::lround(64.0 + finite(value.slide) * 63.0)), 0, 127)};
    }
    static constexpr int pluginExpressionInterval = 128;   // samples between a plug-in note's expression updates
    static constexpr int maxMidiNotes = 1024;
    static_assert(voiceCount * 2 <= maxMidiNotes, "every plugin voice's note-off, and as many new notes, fit in a block");
    const MidiNote* midiNotes() const noexcept { return midiStorage->data(); }
    int midiNoteCount() const noexcept { return midiCount; }
    void clearMidiNotes() noexcept { midiCount = 0; midiSample = 0; }
    // A plugin channel's fader and pan as they glide (the same values the rack's own voices follow).
    float channelGain(int channel) const noexcept { return channel >= 0 && channel < maxChannels ? gain[static_cast<std::size_t>(channel)] : 0.0f; }
    float channelPan(int channel) const noexcept { return channel >= 0 && channel < maxChannels ? pan[static_cast<std::size_t>(channel)] : 0.0f; }

    // `channels`: how many channels' worth of the pending-hit queue to reserve now (T1-04 D8).
    explicit RackPlayer(int channels = maxChannels) { reserveChannels(channels); adoptPending(); }
    RackPlayer(const RackPlayer&) = delete;
    RackPlayer& operator=(const RackPlayer&) = delete;
    ~RackPlayer() { for (auto& chunk : pendingChunks) delete chunk.load(std::memory_order_relaxed); }

    // Control thread (one at a time): makes the pending-hit queue room for the first `channels`
    // channels, before a snapshot with that many channels is published. Keeps what it has made and
    // never frees it while the player lives. False if memory ran out; the queue then has room for
    // reservedChannels() channels, and the callback counts any hit it has no room for (droppedHits).
    bool reserveChannels(int channels) noexcept {
        const int want = std::clamp(channels, 0, maxChannels);
        int made = reservedPending.load(std::memory_order_relaxed);
        bool complete = true;
        try {
            for (; made < want; ++made) pendingChunks[static_cast<std::size_t>(made)].store(new PendingChunk{}, std::memory_order_relaxed);
        } catch (const std::exception&) { complete = false; }
        if (made > reservedPending.load(std::memory_order_relaxed)) reservedPending.store(made, std::memory_order_release);
        return complete;
    }
    int reservedChannels() const noexcept { return reservedPending.load(std::memory_order_acquire); }
    // Audio thread: hits the player had no room for since it was made: a full pending queue, or a plugin note
    // that would have left a block's note list without room for a note-off (D9).
    std::uint64_t droppedHits() const noexcept { return dropped.load(std::memory_order_relaxed); }
    // Bytes the pending queue takes for each channel reserved (diagnostics).
    static constexpr std::size_t pendingBytesPerChannel() noexcept { return sizeof(PendingChunk); }

    // MIDI-09: built-in synth channels take their notes' pitches from `table` (see SynthEngine::setTuning).
    // Sampled channels (MIDI-09 part 2) move by the tuning's interval from the sample's root key.
    void setTuning(const TuningTable* table) noexcept { tuning = table; for (auto& synth : *synthStorage) synth.setTuning(table); }
    // How much faster than its root a sample plays for the key `semitones` above `root`: the tuning's interval between
    // the two keys, so the root key itself (a slice, a zone's root, an unpitched step on middle C) never changes.
    double pitchRatio(int root, int semitones) const noexcept {
        if (semitones == 0) return 1.0;
        const int key = root + semitones;
        if (tuning == nullptr || root < 0 || root > 127 || key < 0 || key > 127) return std::exp2(semitones / 12.0);
        // MIDI-09 part 3: 0 for a key the keyboard mapping leaves silent; a silent root keeps 12-tone intervals.
        const double to = tuning->frequency(key), from = tuning->frequency(root);
        if (!(to > 0.0)) return 0.0;
        return from > 0.0 ? to / from : std::exp2(semitones / 12.0);
    }
    void prepare(double rate) noexcept {
        sampleRate = std::isfinite(rate) && rate > 0.0 ? rate : 44100.0;
        smoothing = 1.0f - static_cast<float>(std::exp(-static_cast<double>(controlInterval) / (0.005 * sampleRate)));
        releaseCoefficient = static_cast<float>(std::exp(-1.0 / (0.004 * sampleRate)));
        for (auto& v : voices) v = Voice{};
        for (auto& synth : *synthStorage) synth.prepare(sampleRate);
        gain.fill(1.0f); pan.fill(0.0f); wasAudible.fill(true);
        clock.reset(); wasRunning = false; lastStep = -1; controlCountdown = 0; pendingCount = 0; now = 0;
        launchRunning = false; launches = {}; instanceRandom.fill(seed);
        performSwingPending = false;
        pluginHeld = 0;
        clearMidiNotes();
    }
    // Fades every sound out over a few milliseconds, drops hits not yet played and rewinds the clock.
    void stop() noexcept {
        releaseAll(); clock.reset(); wasRunning = false; lastStep = -1; pendingCount = 0;
        launchRunning = false; launches = {}; instanceRandom.fill(seed);
        performSwingPending = false;
    }

    std::uint64_t playingClip(int slot = 0) const noexcept { return validSlot(slot) ? launches[static_cast<std::size_t>(slot)].clip : 0; }
    std::uint64_t waitingClip(int slot = 0) const noexcept { return validSlot(slot) && launches[static_cast<std::size_t>(slot)].queued ? launches[static_cast<std::size_t>(slot)].request : noLaunchRequest; }

    // Each Session row owns a launch slot; the Rack menu keeps slot zero. Selection
    // seeds only slot zero at transport start. Requests replace only their slot.
    // A global stop (request == 0) also clears all Session slots on the boundary.
    void processLaunched(const Snapshot& snap, const SampleTable& clips, bool running, double bpm, int activeTracks,
                         int samples, float* const* left, float* const* right, std::uint64_t request,
                         int quantization, bool startSelected, const LaunchTick* ticks = nullptr, int tickCount = 0,
                         std::uint64_t sceneRequest = noLaunchRequest, int sceneSample = -1,
                         const LaunchSources* requests = nullptr, const LaunchSources* sceneSources = nullptr) noexcept {
        if (!running) {
            launchRunning = false; launches = {}; performSwingPending = false;
        } else {
            if (!launchRunning) {
                launches = {};
                launches[0].clip = startSelected && snap.pattern(snap.selectedPattern) != nullptr
                    ? snap.clips[static_cast<std::size_t>(snap.selectedPattern)] : 0;
            }
            for (int slot = 0; slot < launchSlots; ++slot) {
                auto& state = launches[static_cast<std::size_t>(slot)];
                const auto incoming = slot == 0 ? request : requests ? (*requests)[static_cast<std::size_t>(slot)] : noLaunchRequest;
                if (incoming != noLaunchRequest && (incoming == 0 || snap.indexOfClip(incoming) >= 0)) {
                    state.request = incoming; state.queued = true;
                }
                if (state.clip != 0 && snap.indexOfClip(state.clip) < 0) { releaseInstance(slot); state.clip = 0; }
                if (state.queued && state.request != 0 && snap.indexOfClip(state.request) < 0) state.queued = false;
            }
            if (request == 0) for (auto& state : launches) { state.request = 0; state.queued = true; }
        }
        launchRunning = running;
        stepSamples = stepLength(bpm);
        const int quantum = quantization == 4 ? 4 : 16;
        int nextTick = 0;
        render(snap, clips, running, activeTracks, samples, left, right, [&](int sample) {
            std::int64_t grid = -1;
            if (ticks != nullptr) {
                if (nextTick < tickCount && ticks[nextTick].sample == sample) grid = ticks[nextTick++].grid;
                if (grid >= 0 && (grid & 1) != 0 && std::isfinite(snap.swing)) {
                    const auto delay = static_cast<std::int64_t>(std::llround(std::clamp(static_cast<double>(snap.swing), 0.0, 1.0) * 0.5 * stepSamples));
                    if (delay > 0) { performSwingGrid = grid; performSwingDue = now + delay; performSwingPending = true; grid = -1; }
                }
                if (performSwingPending && now >= performSwingDue) { grid = performSwingGrid; performSwingPending = false; }
            } else grid = clock.next(sampleRate, bpm, snap.swing);
            if (grid < 0) return;
            lastStep = -1;
            for (int slot = 0; slot < launchSlots; ++slot) {
                auto& state = launches[static_cast<std::size_t>(slot)];
                const auto scene = sceneSources ? (*sceneSources)[static_cast<std::size_t>(slot)] : slot == 0 ? sceneRequest : noLaunchRequest;
                if (sample == sceneSample && scene != noLaunchRequest && (scene == 0 || snap.indexOfClip(scene) >= 0)) {
                    releaseInstance(slot); state.clip = scene; state.queued = false; state.grid = grid;
                }
                if (state.queued && grid % quantum == 0) {
                    releaseInstance(slot); state.clip = state.request; state.queued = false; state.grid = grid;
                }
                const int index = snap.indexOfClip(state.clip);
                if (const auto* p = snap.pattern(index))
                    triggerStep(snap, clips, *p, static_cast<int>((grid - state.grid) % p->length), index,
                                std::numeric_limits<std::int64_t>::max(), 0, slot, (grid - state.grid) / p->length);
            }
        });
    }

    // Plays one channel now, as when its name is clicked. Mute, solo and
    // probability do not apply: a preview always sounds.
    void audition(const Snapshot& snap, int channel, float velocity, const SessionAudioClip* clip, int pitch = 0, bool held = false) noexcept {
        if (channel < 0 || channel >= snap.channelCount || !std::isfinite(velocity)) return;
        const auto& settings = snap.channels[static_cast<std::size_t>(channel)];
        const int note = stepPitchBaseNote + std::clamp(pitch, -stepPitchBaseNote, 127 - stepPitchBaseNote);
        if (velocity <= 0) {
            for (auto& v : voices) if (v.active && v.preview && v.channel == channel && v.note == note) {
                if (v.plugin || v.granular || v.resynth) releaseVoice(v);
                else if (v.synthPreset >= 0) synthFor(v).noteOff(v.note);
            }
            return;
        }
        if (clip == nullptr && !settings.isInstrument()) return;
        int semitones = note - stepPitchBaseNote, root = stepPitchBaseNote;
        if (clip != nullptr && clip->keyZones && !settings.resynthesis.on) { clip = zoneFor(*clip, semitones, root); if (clip == nullptr) return; }
        auto* voice = start(settings, channel, clip, std::clamp(velocity, 0.0f, 1.0f), 0.0f, semitones, true, -1, root);
        // Clicking a channel name must not leave a sustaining instrument held.
        if (voice != nullptr && (voice->synthPreset >= 0 || voice->plugin || voice->granular || voice->resynth) && !held) voice->gateLeft = static_cast<std::int64_t>(sampleRate * 0.5) + 1;
    }

    // Renders `samples` samples and ADDS them to the per-bus output pointers.
    // While `running`, the selected pattern loops on the built-in step clock.
    void process(const Snapshot& snap, const SampleTable& clips, bool running, double bpm, int activeTracks,
                 int samples, float* const* left, float* const* right) noexcept {
        stepSamples = stepLength(bpm);
        render(snap, clips, running, activeTracks, samples, left, right, [&](int) {
            const auto grid = clock.next(sampleRate, bpm, snap.swing);
            if (grid >= 0) trigger(snap, clips, grid);
        });
    }

    // One step of one pattern, due on a given sample of the block. The arrangement
    // timeline decides when each step is due (it knows where every pattern region
    // begins, ends and loops), so no clock runs here.
    struct TimelineHit { int sample{}, pattern{}, step{}; std::int64_t remainingSamples{std::numeric_limits<std::int64_t>::max()}; std::int64_t elapsedSamples{};
        int instance{-1}; bool reset{}; double samplesPerStep{};
        std::int64_t pass{};   // PROD-04: which pass of the pattern this step is in, from the region's content start
    };
    // `hits` must be in ascending order of sample. `bpm` sets how far nudges and ratchets reach.
    void processTimeline(const Snapshot& snap, const SampleTable& clips, bool running, const TimelineHit* hits, int hitCount,
                         double bpm, int activeTracks, int samples, float* const* left, float* const* right) noexcept {
        int next = 0;
        stepSamples = stepLength(bpm);
        render(snap, clips, running, activeTracks, samples, left, right, [&](int i) {
            for (; next < hitCount && hits[next].sample <= i; ++next) {
                const auto& hit = hits[next];
                if (hit.reset && hit.instance >= 0) releaseInstance(hit.instance);
                if (hit.samplesPerStep > 0) stepSamples = hit.samplesPerStep;
                const Pattern* p = snap.pattern(hit.pattern);
                if (p != nullptr) triggerStep(snap, clips, *p, std::clamp(hit.step, 0, p->length - 1), hit.pattern, hit.remainingSamples, hit.elapsedSamples, hit.instance, hit.pass);
            }
        });
    }

    // Diagnostics only: fixed heap pools allocated at construction, excluding the shallow
    // RackPlayer object, the pending queue (pendingBytesPerChannel per reserved channel) and
    // externally owned content/samples.
    static constexpr std::size_t fixedStorageBytes() noexcept {
        return sizeof(std::array<Voice, voiceCount>)
            + sizeof(std::array<SynthEngine, voiceCount>) + sizeof(std::array<MidiNote, maxMidiNotes>);
    }

    // The step (within the pattern) that started most recently, or -1 when stopped.
    int currentStep() const noexcept { return lastStep; }
    int activeVoices() const noexcept {
        int n = 0; for (const auto& v : voices) n += v.active ? 1 : 0; return n;
    }
    bool busy() const noexcept { for (const auto& v : voices) if (v.active) return true; return false; }
    // Nudged or ratcheted hits that are due later.
    int pendingHits() const noexcept { return pendingCount; }

    static int busFor(int output, int activeTracks) noexcept {
        return output >= 0 && output < activeTracks && output < maxSessionTracks ? output : masterBus;
    }

private:
    struct LaunchState { std::uint64_t clip{}, request{}; std::int64_t grid{}; bool queued{}; };
    std::array<LaunchState, launchSlots> launches{};
    bool launchRunning{};
    static bool validSlot(int slot) noexcept { return slot >= 0 && slot < launchSlots; }
    bool performSwingPending{};
    std::int64_t performSwingGrid{}, performSwingDue{};
    void releaseInstance(int instance) noexcept {
        for (auto& v : voices) if (!v.preview && v.instance == instance) releaseVoice(v);
        int kept = 0;
        for (int i = 0; i < pendingCount; ++i)
            if (pendingAt(i).instance != instance) pendingAt(kept++) = pendingAt(i);
        pendingCount = kept;
        for (int i = pendingCount / 2 - 1; i >= 0; --i) siftDown(i);
        nextDue = pendingCount > 0 ? pendingAt(0).due : std::numeric_limits<std::int64_t>::max();
    }
    // Shared block loop. `onSample(i)` runs before sample i while `running` and
    // starts whatever is due then.
    template <class OnSample>
    void render(const Snapshot& snap, const SampleTable& clips, bool running, int activeTracks, int samples,
                float* const* left, float* const* right, OnSample&& onSample) noexcept {
        tracksInUse = std::clamp(activeTracks, 1, maxSessionTracks);
        adoptPending();
        if (running && !wasRunning) { clock.reset(); random = seed; instanceRandom.fill(seed); lastStep = -1; pendingCount = 0; }
        if (!running && wasRunning) { releaseAll(); lastStep = -1; pendingCount = 0; }
        wasRunning = running;
        syncChannels(snap);
        if (!running && !busy()) {
            // Nothing is sounding: skip the per-sample work, but leave every
            // fader and pan exactly where it should be for the next hit.
            for (int c = 0; c < snap.channelCount; ++c) {
                const auto i = static_cast<std::size_t>(c);
                gain[i] = snap.channels[i].volume / defaultChannelVolume; pan[i] = snap.channels[i].pan;
            }
            return;
        }
        for (int i = 0; i < samples; ++i) {
            midiSample = i;
            if (controlCountdown-- <= 0) { controlCountdown = controlInterval - 1; updateControl(snap); }
            if (running) onSample(i);
            if (pendingCount > 0 && now >= nextDue) firePending(snap, clips);
            renderSample(i, left, right);
            ++now;
        }
    }

    // The length of one straight sixteenth, in samples (the clock's tempo rule).
    double stepLength(double bpm) const noexcept {
        const double tempo = std::isfinite(bpm) ? std::clamp(bpm, 1.0, 1000.0) : 120.0;
        return sampleRate * 60.0 / (tempo * 4.0);
    }

    static constexpr int controlInterval = 16;
    static constexpr std::uint32_t seed = 0x9E3779B9u;
    struct Voice {
        const SessionAudioClip* clip{};
        double position{}, rate{};
        float velocity{}, stepPan{}, gl{}, gr{}, dl{}, dr{}, release{1.0f};
        std::uint64_t age{};
        std::int64_t gateLeft{-1};   // samples until the gate releases the voice; -1: plays to the end
        int channel{-1}, bus{masterBus}, pattern{-1}, synthPreset{-1}, note{stepPitchBaseNote};
        std::uint64_t sequence{};
        std::uint64_t patternClip{};
        int instance{-1};
        std::uint8_t choke{};
        bool active{false}, releasing{false}, preview{false}, plugin{false};
        // MIDI-08 part 6: a built-in synth note's MPE expression, how far into the note it is and how long the note is.
        bool expressive{false};
        NoteExpression expression{};
        std::int64_t expressionAge{}, expressionLength{1};
        int midiChannel{1};          // MIDI-08 part 7: a plug-in note's MIDI channel, and the expression it last sent
        MidiExpression sent{};
        // MIDI-08 part 8: a sampled note's expression: its unbent rate, the level its pressure gives it, and the
        // low-pass its slide closes (coefficient 1: open; the filter's state follows the sound while open).
        double baseRate{};
        float pressureGain{1.0f}, slideCoefficient{1.0f}, slideL{}, slideR{};
        // Granular playback (T2-01): grains in flight, read from around `grainCentre` (source frames).
        struct Grain { double position{}; int age{}, length{}; bool on{}; };
        static constexpr int maxGrains = 12;
        std::array<Grain, maxGrains> grains{};
        bool granular{false};
        double grainCentre{}, grainSpray{}, grainLastStart{};
        int grainLength{}, grainEvery{1}, untilGrain{};
        float grainGain{1.0f};
        // Resynthesis (T2-01): a sine per partial, each a unit phasor turned by its own step every sample.
        static constexpr int maxPartials = Resynthesis::maxPartials;
        static_assert(maxPartials <= 32, "partialMuted holds one bit per partial");
        bool resynth{false};
        int partialCount{}, partialTick{};
        float partialRamp{};
        std::array<float, maxPartials> partialLevel{}, phaseX{}, phaseY{}, turnX{}, turnY{};
        // MIDI-08 part 8: each partial's harmonic number, the fundamental (Hz) and bend they were turned for, and the
        // partials a bend has pushed to 0.45 of the output rate or above (left out until it comes back down).
        std::array<std::uint8_t, maxPartials> partialHarmonic{};
        std::uint32_t partialMuted{};
        double partialFundamental{}, partialBend{1.0};
    };

    // MIDI-08 part 7: a MIDI channel (2..16) no note of rack channel `index` is playing on, or 1 when all are taken.
    int freePluginChannel(int index) const noexcept {
        std::uint32_t used = 0;
        for (const auto& v : voices) if (v.active && v.plugin && v.channel == index) used |= 1u << v.midiChannel;
        for (int ch = 2; ch <= 16; ++ch) if ((used & (1u << ch)) == 0) return ch;
        return 1;
    }
    SynthEngine& synthFor(const Voice& voice) noexcept { return (*synthStorage)[static_cast<std::size_t>(&voice - voices.data())]; }
    void emitNote(int channel, int note, float velocity, int midiChannel = 1, int bend = -1, int pressure = -1, int slide = -1) noexcept {
        if (midiCount >= maxMidiNotes) return;
        (*midiStorage)[static_cast<std::size_t>(midiCount++)] = {channel, midiSample, note, velocity, midiChannel, bend, pressure, slide};
    }
    void releaseVoice(Voice& v) noexcept {
        if (!v.active) return;
        // A plugin plays its own release: the note ends now and the voice is free.
        if (v.plugin) { emitNote(v.channel, v.note, 0.0f, v.midiChannel); v.active = false; --pluginHeld; return; }
        v.releasing = true;
        if (v.synthPreset >= 0) synthFor(v).noteOff(v.note);
    }
    void releaseAll() noexcept { for (auto& v : voices) releaseVoice(v); }

    // Voices of a channel that has just been muted (or removed) are released.
    void syncChannels(const Snapshot& snap) noexcept {
        // Visit the voice pool once per block, rather than once per channel.
        for (auto& voice : voices) {
            if (!voice.active) continue;
            if (voice.channel < 0 || voice.channel >= snap.channelCount) { releaseVoice(voice); continue; }
            const auto c = static_cast<std::size_t>(voice.channel);
            const bool audible = snap.audible(voice.channel);
            if ((!voice.preview && wasAudible[c] && !audible)
                || voice.synthPreset != snap.channels[c].instrumentPreset || voice.plugin != snap.channels[c].plugin) releaseVoice(voice);
            if (voice.sequence != 0) {
                const auto* pattern = snap.pattern(voice.patternClip != 0 ? snap.indexOfClip(voice.patternClip) : voice.pattern);
                if (!pattern || pattern->noteRevisions[c] != voice.sequence) releaseVoice(voice);
            }
        }
        for (int channel = 0; channel < maxChannels; ++channel)
            wasAudible[static_cast<std::size_t>(channel)] = snap.audible(channel);
    }

    // Channel faders and pans glide, and every voice's gains follow, every 16 samples.
    void updateControl(const Snapshot& snap) noexcept {
        for (int c = 0; c < snap.channelCount; ++c) {
            const auto i = static_cast<std::size_t>(c);
            gain[i] += (snap.channels[i].volume / defaultChannelVolume - gain[i]) * smoothing;
            pan[i] += (snap.channels[i].pan - pan[i]) * smoothing;
        }
        for (auto& v : voices) {
            if (!v.active) continue;
            const auto c = static_cast<std::size_t>(std::clamp(v.channel, 0, maxChannels - 1));
            if (v.synthPreset >= 0) v.bus = busFor(snap.channels[c].output, tracksInUse);
            const float position = std::clamp(pan[c] + v.stepPan, -1.0f, 1.0f);
            const float angle = (position + 1.0f) * 0.78539816339744830962f; // 0 .. pi/2
            const float amplitude = v.velocity * gain[c] * v.pressureGain;
            // Gains glide to their new values across the next 16 samples, so a
            // fader or pan move never steps.
            v.dl = (std::cos(angle) * amplitude - v.gl) * (1.0f / controlInterval);
            v.dr = (std::sin(angle) * amplitude - v.gr) * (1.0f / controlInterval);
        }
    }

    void trigger(const Snapshot& snap, const SampleTable& clips, std::int64_t grid) noexcept {
        const Pattern* p = snap.selected();
        if (p == nullptr) return;
        triggerStep(snap, clips, *p, static_cast<int>(grid % p->length), snap.selectedPattern,
                    std::numeric_limits<std::int64_t>::max(), 0, -1, grid / p->length);
    }

    // A hit waiting for its time. The sample and mute/solo are looked up again when it plays.
    struct Pending {
        std::int64_t due{}, gate{-1};
        float velocity{}, pan{};
        int channel{}, pitch{};
        int pattern{-1}, noteIndex{-1};   // MIDI-08 part 6: which note of the channel's notes (-1: a step hit)
        std::uint64_t sequence{};
        std::uint64_t patternClip{};
        int instance{-1};
        std::uint64_t order{};
    };
    static bool later(const Pending& a, const Pending& b) noexcept {
        return a.due == b.due ? a.order > b.order : a.due > b.due;
    }

    void triggerStep(const Snapshot& snap, const SampleTable& clips, const Pattern& pattern, int step, int patternIndex,
                     std::int64_t remainingSamples = std::numeric_limits<std::int64_t>::max(), std::int64_t elapsedSamples = 0, int instance = -1, std::int64_t pass = 0) noexcept {
        const Pattern* p = &pattern;
        lastStep = step;
        for (int c = 0; c < snap.channelCount; ++c) {
            const auto& sequence = p->notes[static_cast<std::size_t>(c)];
            if (sequence) {
                if (!snap.audible(c)) continue;
                const auto token = p->noteRevisions[static_cast<std::size_t>(c)];
                for (std::size_t n = 0; n < sequence->notes.size(); ++n) {
                    const auto& note = sequence->notes[n];
                    if (note.startStep < step || note.startStep >= step + 1) continue;
                    if (note.probability < 1.0f && static_cast<double>(nextRandom(instance)) / 4294967296.0 >= note.probability) continue;
                    const auto delay = std::llround((note.startStep - step) * stepSamples) - elapsedSamples;
                    if (delay < 0) continue; // No chase: only note-ons still ahead of the seek/trim point.
                    if (delay >= remainingSamples) continue;
                    const auto gate = std::min(std::max<std::int64_t>(1, std::llround(note.lengthSteps * stepSamples)), remainingSamples - delay) + 1;
                    if (delay == 0) play(snap, clips, c, note.velocity, 0, note.pitch - stepPitchBaseNote, gate, patternIndex, token, instance,
                                         &note.expression, noteSamples(note));
                    else schedule({now + delay, gate, note.velocity, 0, c, note.pitch - stepPitchBaseNote, patternIndex, static_cast<int>(n), token,
                                   snap.clips[static_cast<std::size_t>(patternIndex)], instance});
                }
                continue;
            }
            // PROD-04: a shorter row loops inside the pattern (and starts again with it); a row at another rate plays
            // `up` of its steps every `down` pattern steps, each `rowSamples` long.
            if (elapsedSamples > 0 || !snap.audible(c)) continue;
            const int rate = p->rowRate(c), up = rowRateUp[static_cast<std::size_t>(rate)], down = rowRateDown[static_cast<std::size_t>(rate)];
            if (step % down != 0) continue;
            const int own = std::max(1, p->rowLength(c));
            const double rowSamples = stepSamples * static_cast<double>(down) / static_cast<double>(up);
            for (int sub = 0; sub < up; ++sub) {
            const double rowStart = rowSamples * sub;
            const Step& s = p->steps[static_cast<std::size_t>(c)][static_cast<std::size_t>(((step / down) * up + sub) % own)];
            if (!s.on || !conditionMet(s.condition, pass)) continue;   // PROD-04: certain, so no draw
            // The generator only advances for steps that can miss, so a pattern of
            // certain hits plays identically however the probabilities are edited elsewhere.
            // One draw decides the whole step, ratchets included.
            if (s.probability < 100 && nextRandom(instance) % 100u >= s.probability) continue;
            if (clips[static_cast<std::size_t>(c)].load(std::memory_order_relaxed) == nullptr
                && !snap.channels[static_cast<std::size_t>(c)].isInstrument()) continue;
            // Ratchets split the step evenly; the gate is a share of the time between them.
            const int hits = std::clamp(static_cast<int>(s.ratchet), 1, maxRatchet);
            const double spacing = rowSamples / hits;
            const std::int64_t gate = s.gate >= fullGate && !snap.channels[static_cast<std::size_t>(c)].isInstrument() ? -1
                : std::max<std::int64_t>(1, std::llround(spacing * static_cast<double>(s.gate) / 100.0));
            const double offset = rowStart + rowSamples * static_cast<double>(std::min<int>(s.nudge, maxNudge)) / 100.0;
            const float velocity = static_cast<float>(s.velocity) / 127.0f, pan = static_cast<float>(s.pan) / 63.0f;
            for (int k = 0; k < hits; ++k) {
                const auto delay = static_cast<std::int64_t>(std::llround(offset + spacing * k));
                if (delay >= remainingSamples) continue;
                const auto boundedGate = gate < 0 && remainingSamples == std::numeric_limits<std::int64_t>::max()
                    ? gate : std::min(gate < 0 ? remainingSamples - delay : gate, remainingSamples - delay);
                if (delay <= 0) play(snap, clips, c, velocity, pan, s.pitch, boundedGate, patternIndex, 0, instance);
                else schedule({now + delay, boundedGate, velocity, pan, c, s.pitch, patternIndex, -1, 0,
                               snap.clips[static_cast<std::size_t>(patternIndex)], instance});
            }
            }   // each row step in this pattern step
        }
    }

    // A min heap over the reserved chunks bounds both memory and scheduling work. No allocation.
    // `order` is unique, so the heap order is total and hits come out exactly as they went in.
    void schedule(const Pending& hit) noexcept {
        if (pendingCount >= pendingCapacity) { dropped.store(dropped.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed); return; }
        auto& entry = pendingAt(pendingCount);
        entry = hit; entry.order = ++pendingOrder;
        siftUp(pendingCount++);
        nextDue = pendingAt(0).due;
    }
    void firePending(const Snapshot& snap, const SampleTable& clips) noexcept {
        while (pendingCount > 0 && pendingAt(0).due <= now) {
            const auto due = pendingAt(0);
            pendingAt(0) = pendingAt(--pendingCount);
            siftDown(0);
            bool current = due.patternClip == 0 || snap.indexOfClip(due.patternClip) >= 0;
            const NoteExpression* expression = nullptr;   // MIDI-08 part 6: the note's own, while its notes are unchanged
            std::int64_t length = 0;
            if (due.sequence != 0) {
                const auto* p = snap.pattern(due.patternClip != 0 ? snap.indexOfClip(due.patternClip) : due.pattern);
                current = p && p->noteRevisions[static_cast<std::size_t>(due.channel)] == due.sequence;
                if (current && due.noteIndex >= 0) {
                    const auto& sequence = p->notes[static_cast<std::size_t>(due.channel)];
                    if (sequence && static_cast<std::size_t>(due.noteIndex) < sequence->notes.size()) {
                        const auto& note = sequence->notes[static_cast<std::size_t>(due.noteIndex)];
                        expression = &note.expression; length = noteSamples(note);
                    }
                }
            }
            if (current && snap.audible(due.channel))
                play(snap, clips, due.channel, due.velocity, due.pan, due.pitch, due.gate,
                     due.patternClip != 0 ? snap.indexOfClip(due.patternClip) : due.pattern, due.sequence, due.instance, expression, length);
        }
        nextDue = pendingCount > 0 ? pendingAt(0).due : std::numeric_limits<std::int64_t>::max();
    }
    using PendingChunk = std::array<Pending, pendingPerChannel>;
    Pending& pendingAt(int i) noexcept {
        return (*adoptedChunks[static_cast<std::size_t>(i / pendingPerChannel)])[static_cast<std::size_t>(i % pendingPerChannel)];
    }
    void siftUp(int i) noexcept {
        while (i > 0) {
            const int parent = (i - 1) / 2;
            if (!later(pendingAt(parent), pendingAt(i))) break;
            std::swap(pendingAt(parent), pendingAt(i)); i = parent;
        }
    }
    void siftDown(int i) noexcept {
        for (;;) {
            int child = 2 * i + 1;
            if (child >= pendingCount) break;
            if (child + 1 < pendingCount && later(pendingAt(child), pendingAt(child + 1))) ++child;
            if (!later(pendingAt(i), pendingAt(child))) break;
            std::swap(pendingAt(i), pendingAt(child)); i = child;
        }
    }
    // Audio thread: takes the chunks reserved since the last block. No allocation.
    void adoptPending() noexcept {
        const int reserved = reservedPending.load(std::memory_order_acquire);
        for (; adoptedCount < reserved; ++adoptedCount)
            adoptedChunks[static_cast<std::size_t>(adoptedCount)] = pendingChunks[static_cast<std::size_t>(adoptedCount)].load(std::memory_order_relaxed);
        pendingCapacity = adoptedCount * pendingPerChannel;
    }
    // A note's length in samples at the current tempo (MIDI-08 part 6: its expression runs over this).
    std::int64_t noteSamples(const PianoRollNote& note) const noexcept {
        return std::max<std::int64_t>(1, std::llround(note.lengthSteps * stepSamples));
    }
    void play(const Snapshot& snap, const SampleTable& clips, int c, float velocity, float stepPan, int pitch, std::int64_t gate, int pattern = -1, std::uint64_t sequence = 0, int instance = -1,
              const NoteExpression* expression = nullptr, std::int64_t length = 0) noexcept {
        // A layer channel (T2-02) plays its member channels, each with its own sound, mix and choke, instead of itself.
        if (const auto rows = snap.layerRows[static_cast<std::size_t>(c)]; rows != 0) {
            for (int member = 0; member < snap.channelCount; ++member)
                if (((rows >> member) & 1u) != 0) play(snap, clips, member, velocity, stepPan, pitch, gate, pattern, sequence, instance, expression, length);
            return;
        }
        const SessionAudioClip* clip = clips[static_cast<std::size_t>(c)].load(std::memory_order_relaxed);
        if (clip == nullptr && !snap.channels[static_cast<std::size_t>(c)].isInstrument()) return;
        int root = stepPitchBaseNote;
        if (clip != nullptr && clip->keyZones && !snap.channels[static_cast<std::size_t>(c)].resynthesis.on) { clip = zoneFor(*clip, pitch, root); if (clip == nullptr) return; }
        Voice* started = start(snap.channels[static_cast<std::size_t>(c)], c, clip, velocity, stepPan, pitch, false, instance, root, expression, length);
        if (started == nullptr) return;
        Voice& v = *started;
        v.gateLeft = (v.synthPreset >= 0 || v.plugin || v.granular || v.resynth) && gate < 0 ? static_cast<std::int64_t>(stepSamples) + 1 : gate; v.pattern = pattern; v.sequence = sequence; v.instance = instance;
        v.patternClip = pattern >= 0 && pattern < maxPatterns ? snap.clips[static_cast<std::size_t>(pattern)] : 0;
    }

    // A key-mapped sample (T2-01) plays the zone holding the note, pitched from the zone's root. A note on no zone is
    // silent. `semitones` comes back as the offset from that root.
    static const SessionAudioClip* zoneFor(const SessionAudioClip& map, int& semitones, int& root) noexcept {
        const int note = stepPitchBaseNote + semitones;
        for (const auto& zone : *map.keyZones)
            if (note >= zone.low && note <= zone.high) { semitones = note - zone.root; root = zone.root; return zone.clip.get(); }
        return nullptr;
    }

    // Null when a plugin note has no room in this block's list (see maxMidiNotes); nothing changes then.
    Voice* start(const Channel& channel, int index, const SessionAudioClip* clip, float velocity, float stepPan, int semitones,
                 bool preview = false, int instance = -1, int root = stepPitchBaseNote,
                 const NoteExpression* expression = nullptr, std::int64_t length = 0) noexcept {
        // Room for this note-on and its note-off, beside the note-off already owed to every plugin voice playing.
        if (channel.plugin && midiCount + pluginHeld + 2 > maxMidiNotes) {
            dropped.store(dropped.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
            return nullptr;
        }
        if (channel.chokeGroup != 0)
            for (auto& v : voices) if (v.active && v.choke == channel.chokeGroup && v.instance == instance && v.preview == preview) releaseVoice(v);
        Voice* chosen = nullptr;
        for (auto& v : voices) if (!v.active) { chosen = &v; break; }
        if (chosen == nullptr) {  // steal the oldest
            chosen = &voices[0];
            for (auto& v : voices) if (v.age < chosen->age) chosen = &v;
        }
        const auto c = static_cast<std::size_t>(index);
        if (chosen->active && chosen->plugin) { emitNote(chosen->channel, chosen->note, 0.0f, chosen->midiChannel); --pluginHeld; }   // a stolen plugin note ends
        *chosen = Voice{};
        chosen->clip = clip;
        chosen->synthPreset = channel.instrumentPreset;
        chosen->plugin = channel.plugin;
        chosen->note = std::clamp(stepPitchBaseNote + semitones, 0, 127);
        if (chosen->plugin) {
            // Velocity goes to the plugin with the note; the channel's fader and pan are applied to its output.
            const int midiChannel = expression != nullptr && expression->present ? freePluginChannel(index) : 1;
            if (midiChannel > 1) {   // MIDI-08 part 7: with the start of its expression, on a channel of its own
                chosen->expressive = true; chosen->expression = *expression; chosen->midiChannel = midiChannel;
                chosen->expressionLength = std::max<std::int64_t>(1, length);
                const auto first = midiExpression(expression->at(0.0));
                chosen->sent = first;
                emitNote(index, chosen->note, std::clamp(velocity, 1.0f / 127.0f, 1.0f), midiChannel, first.bend, first.pressure, first.slide);
            } else
            emitNote(index, chosen->note, std::clamp(velocity, 1.0f / 127.0f, 1.0f));
            ++pluginHeld;
        } else if (chosen->synthPreset >= 0) {
            auto& synth = synthFor(*chosen);
            synth.prepare(sampleRate);
            // INST-06 part 3: a drum preset plays with the channel's drum settings (a copy on the stack, no allocation).
            // INST-05 part 6: a string preset plays with the channel's string settings the same way.
            synth.setPatch(channel.strings.applied(channel.drum.applied(alien::presets[static_cast<std::size_t>(std::clamp(chosen->synthPreset, 0, alien::presetCount - 1))])));
            if (expression != nullptr && expression->present) {
                // MIDI-08 part 6: a note drawn or recorded with MPE expression plays it on an expression channel of
                // its own synth, from the start of its curve; renderSample follows the curve over the note's length.
                chosen->expressive = true; chosen->expression = *expression;
                chosen->expressionLength = std::max<std::int64_t>(1, length);
                const auto first = expression->at(0.0);
                synth.setExpression(SynthEngine::expressionChannel, first.bendSemitones, first.pressure, first.slide);
                synth.noteOn(chosen->note, 1.0f, SynthEngine::expressionChannel);
            } else
            synth.noteOn(chosen->note, 1.0f); // Velocity is applied once, by the rack's stereo gains.
        } else {
            chosen->rate = clip->sampleRate / sampleRate * pitchRatio(root, semitones);
            if (!(chosen->rate > 0.0)) { *chosen = Voice{}; return nullptr; }   // a key the tuning's mapping leaves silent
            if (const auto& g = channel.granular; g.on && clip->frames > 0) {
                // Grains of `grainMs`, `density` a second; their windows overlap by length / spacing on average, and
                // the gain keeps that sum near one grain's level.
                chosen->granular = true;
                const auto frames = static_cast<double>(clip->frames);
                chosen->grainCentre = std::clamp(static_cast<double>(g.position), 0.0, 1.0) * (frames - 1.0);
                chosen->grainSpray = static_cast<double>(g.spray) * frames;
                const double requestedLength = sampleRate * g.grainMs / 1000.0;
                const double availableLength = std::floor((frames - 1.0) / chosen->rate) + 1.0;
                chosen->grainLength = std::max(1, static_cast<int>(std::min(requestedLength, availableLength)));
                // Keep the full window within the source, including at 100% position and with spray.
                chosen->grainLastStart = std::max(0.0, frames - 1.0 - (chosen->grainLength - 1) * chosen->rate);
                chosen->grainEvery = std::max(1, static_cast<int>(sampleRate / std::max(1.0f, g.density)));
                const float overlap = 0.5f * static_cast<float>(chosen->grainLength) / static_cast<float>(chosen->grainEvery);
                chosen->grainGain = overlap > 1.0f ? 1.0f / std::sqrt(overlap) : 1.0f;
                chosen->untilGrain = 0;
            } else if (const auto& rs = channel.resynthesis; rs.on && rs.measured()) {
                // The measured harmonics, from the note's pitch; any at or above 0.45 of the output rate are left out.
                chosen->resynth = true;
                chosen->partialFundamental = static_cast<double>(rs.fundamental()) * pitchRatio(root, semitones);
                for (int k = 0; k < Resynthesis::maxPartials; ++k) {
                    const float level = rs.partial(k);
                    if (level <= 0.0f) continue;
                    const auto n = static_cast<std::size_t>(chosen->partialCount++);
                    chosen->partialLevel[n] = level;
                    chosen->partialHarmonic[n] = static_cast<std::uint8_t>(k + 1);
                    chosen->phaseX[n] = 1.0f; chosen->phaseY[n] = 0.0f;
                }
                turnPartials(*chosen, 1.0);
            }
            if (expression != nullptr && expression->present) {
                // MIDI-08 part 8: a sampled note follows its curve too; renderSample moves along it over its length.
                chosen->expressive = true; chosen->expression = *expression;
                chosen->expressionLength = std::max<std::int64_t>(1, length);
                chosen->baseRate = chosen->rate;
                applySampleExpression(*chosen, expression->at(0.0));
            }
        }
        chosen->velocity = velocity; chosen->stepPan = stepPan;
        chosen->channel = index; chosen->choke = channel.chokeGroup;
        chosen->bus = busFor(channel.output, tracksInUse);
        chosen->instance = instance;
        chosen->age = ++ageCounter; chosen->active = true; chosen->preview = preview;
        const float position = std::clamp(pan[c] + stepPan, -1.0f, 1.0f);
        const float angle = (position + 1.0f) * 0.78539816339744830962f;
        chosen->gl = std::cos(angle) * velocity * gain[c] * chosen->pressureGain;
        chosen->gr = std::sin(angle) * velocity * gain[c] * chosen->pressureGain;
        return chosen;
    }

    // MIDI-08 part 8: how a sampled note (plain, sliced, zoned, granular or resynthesized) answers its expression.
    // Bend moves its pitch over 48 semitones either way; pressure its level from samplePressureFloor at none to full
    // at full (a neutral note, at full pressure, plays exactly as a plain one); slide below the middle closes a
    // one-pole low-pass from 20 kHz down to about 160 Hz, and the middle and above leave the sample open.
    static constexpr float samplePressureFloor = 0.3f;
    void applySampleExpression(Voice& v, const NoteExpression::Value& e) noexcept {
        const double ratio = e.bendSemitones == 0.0 ? 1.0 : std::exp2(e.bendSemitones / 12.0);
        v.rate = v.baseRate * ratio;
        const auto pressure = static_cast<float>(std::clamp(e.pressure, 0.0, 1.0));
        v.pressureGain = pressure >= 1.0f ? 1.0f : samplePressureFloor + (1.0f - samplePressureFloor) * pressure;
        if (e.slide < 0.0) {
            const double cutoff = 20000.0 * std::exp2(7.0 * std::max(-1.0, e.slide));
            v.slideCoefficient = static_cast<float>(std::min(1.0, 1.0 - std::exp(-6.283185307179586 * cutoff / sampleRate)));
        } else v.slideCoefficient = 1.0f;
        if (v.resynth && ratio != v.partialBend) turnPartials(v, ratio);
    }
    // Each partial's step for a bend of `ratio`; a partial at or above 0.45 of the output rate is left out.
    void turnPartials(Voice& v, double ratio) noexcept {
        v.partialBend = ratio;
        v.partialMuted = 0;
        for (int k = 0; k < v.partialCount; ++k) {
            const auto n = static_cast<std::size_t>(k);
            const double frequency = v.partialFundamental * ratio * v.partialHarmonic[n];
            if (frequency >= 0.45 * sampleRate) { v.partialMuted |= 1u << k; continue; }
            const double step = 6.283185307179586 * frequency / sampleRate;
            v.turnX[n] = static_cast<float>(std::cos(step)); v.turnY[n] = static_cast<float>(std::sin(step));
        }
    }

    static float hermite(const float* x, std::size_t frames, std::size_t i, float f) noexcept {
        const float y0 = x[i];
        const float ym = i > 0 ? x[i - 1] : 0.0f;
        const float y1 = i + 1 < frames ? x[i + 1] : 0.0f;
        const float y2 = i + 2 < frames ? x[i + 2] : 0.0f;
        const float c1 = 0.5f * (y1 - ym);
        const float c2 = ym - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }

    void renderSample(int index, float* const* left, float* const* right) noexcept {
        for (auto& v : voices) {
            if (!v.active) continue;
            if (v.plugin) {   // only its gate is kept here; the plugin makes the sound
                // MIDI-08 part 7: an expressive note's curve, every pluginExpressionInterval samples, sending only what
                // changed, and only while the list keeps room for every note-off still owed (D9).
                if (v.expressive && ++v.expressionAge % pluginExpressionInterval == 0 && midiCount + pluginHeld + 1 <= maxMidiNotes) {
                    const auto now = midiExpression(v.expression.at(static_cast<double>(v.expressionAge) / static_cast<double>(v.expressionLength)));
                    if (now.bend != v.sent.bend || now.pressure != v.sent.pressure || now.slide != v.sent.slide) {
                        emitNote(v.channel, -1, 0.0f, v.midiChannel, now.bend != v.sent.bend ? now.bend : -1,
                                 now.pressure != v.sent.pressure ? now.pressure : -1, now.slide != v.sent.slide ? now.slide : -1);
                        v.sent = now;
                    }
                }
                if (v.gateLeft > 0 && --v.gateLeft == 0) releaseVoice(v);
                continue;
            }
            if (v.gateLeft > 0 && --v.gateLeft == 0) {
                if (v.synthPreset >= 0) synthFor(v).noteOff(v.note);
                else v.releasing = true;
            }
            if (v.expressive && v.synthPreset < 0) {   // MIDI-08 part 8: a sampled note's curve, every control interval
                if (v.expressionAge % controlInterval == 0)
                    applySampleExpression(v, v.expression.at(static_cast<double>(v.expressionAge) / static_cast<double>(v.expressionLength)));
                ++v.expressionAge;
            }
            float l = 0, r = 0;
            if (v.synthPreset >= 0) {
                auto& synth = synthFor(v);
                if (v.expressive) {   // MIDI-08 part 6: the note's curve, every control interval
                    if (v.expressionAge % controlInterval == 0) {
                        const auto e = v.expression.at(static_cast<double>(v.expressionAge) / static_cast<double>(v.expressionLength));
                        synth.setExpression(SynthEngine::expressionChannel, e.bendSemitones, e.pressure, e.slide);
                    }
                    ++v.expressionAge;
                }
                l = r = synth.nextSample();
                if (synth.activeVoices() == 0) { v.active = false; continue; }
            } else if (v.resynth) {
                float sum = 0.0f;
                for (int k = 0; k < v.partialCount; ++k) {
                    if ((v.partialMuted >> k) & 1u) continue;
                    const auto n = static_cast<std::size_t>(k);
                    const float x = v.phaseX[n], y = v.phaseY[n];
                    v.phaseX[n] = x * v.turnX[n] - y * v.turnY[n];
                    v.phaseY[n] = x * v.turnY[n] + y * v.turnX[n];
                    sum += v.partialLevel[n] * v.phaseY[n];
                }
                // Rounding slowly changes each phasor's length: it is set back to one now and then.
                if (++v.partialTick >= 256) {
                    v.partialTick = 0;
                    for (int k = 0; k < v.partialCount; ++k) {
                        const auto n = static_cast<std::size_t>(k);
                        const float g = 1.5f - 0.5f * (v.phaseX[n] * v.phaseX[n] + v.phaseY[n] * v.phaseY[n]);
                        v.phaseX[n] *= g; v.phaseY[n] *= g;
                    }
                }
                // A 2 ms fade in, so the note starts without a click.
                if (v.partialRamp < 1.0f) v.partialRamp = std::min(1.0f, v.partialRamp + static_cast<float>(500.0 / sampleRate));
                l = r = sum * v.partialRamp;
            } else if (v.granular) {
                const SessionAudioClip& clip = *v.clip;
                const SessionAudioClip& pcm = clip.sliceSource ? *clip.sliceSource : clip;
                const std::size_t offset = clip.sliceSource ? clip.sliceOffset : 0;
                const float* leftPcm = pcm.left.data() + offset;
                const float* rightPcm = clip.channels == 2 ? pcm.right.data() + offset : leftPcm;
                if (--v.untilGrain <= 0) {
                    v.untilGrain = v.grainEvery;
                    for (auto& g : v.grains) if (!g.on) {
                        // Up to half the spray either side of the centre, at random.
                        const double jitter = v.grainSpray * (static_cast<double>(nextRandom(v.instance) & 0xffff) / 65535.0 - 0.5);
                        g = {std::clamp(v.grainCentre + jitter, 0.0, v.grainLastStart), 0, v.grainLength, true};
                        break;
                    }
                }
                for (auto& g : v.grains) {
                    if (!g.on) continue;
                    const auto i = static_cast<std::size_t>(g.position);
                    if (i >= clip.frames || g.age >= g.length) { g.on = false; continue; }
                    const float f = static_cast<float>(g.position - static_cast<double>(i));
                    const float window = 0.5f - 0.5f * std::cos(6.28318530717958647692f * static_cast<float>(g.age) / static_cast<float>(g.length));
                    l += window * hermite(leftPcm, clip.frames, i, f);
                    r += window * hermite(rightPcm, clip.frames, i, f);
                    ++g.age; g.position += v.rate;
                }
                l *= v.grainGain; r *= v.grainGain;
            } else {
                // A slice is a view of its source's PCM, from its offset: frame 0 and the interpolation limits are the view's.
                const SessionAudioClip& clip = *v.clip;
                const SessionAudioClip& pcm = clip.sliceSource ? *clip.sliceSource : clip;
                const std::size_t offset = clip.sliceSource ? clip.sliceOffset : 0;
                const auto i = static_cast<std::size_t>(v.position);
                if (i >= clip.frames) { v.active = false; continue; }
                const float f = static_cast<float>(v.position - static_cast<double>(i));
                const float* leftPcm = pcm.left.data() + offset;
                l = f == 0.0f ? leftPcm[i] : hermite(leftPcm, clip.frames, i, f);
                if (clip.channels == 2) {
                    const float* rightPcm = pcm.right.data() + offset;
                    r = f == 0.0f ? rightPcm[i] : hermite(rightPcm, clip.frames, i, f);
                } else r = l;
            }
            if (v.synthPreset < 0) {   // MIDI-08 part 8: the slide low-pass, its state following the sound while open
                if (v.slideCoefficient < 1.0f) { v.slideL += (l - v.slideL) * v.slideCoefficient; v.slideR += (r - v.slideR) * v.slideCoefficient; l = v.slideL; r = v.slideR; }
                else { v.slideL = l; v.slideR = r; }
            }
            float fade = 1.0f;
            if (v.releasing) {
                v.release *= releaseCoefficient;
                fade = v.release;
                if (fade < 0.001f) { v.active = false; if (v.synthPreset >= 0) synthFor(v).allSoundOff(); continue; }
            }
            left[v.bus][index] += l * v.gl * fade;
            right[v.bus][index] += r * v.gr * fade;
            v.gl += v.dl; v.gr += v.dr;
            v.position += v.rate;
        }
    }

    std::uint32_t nextRandom(int instance) noexcept {
        auto& state = instance >= 0 && instance < launchSlots + timelineSlots
            ? instanceRandom[static_cast<std::size_t>(instance)] : random;
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return state;
    }

    RackClock clock;
    // The voice pool lives on the heap, allocated once here, so the engine that holds this player
    // stays small enough for the tests that keep one on the stack.
    std::unique_ptr<std::array<Voice, voiceCount>> voiceStorage = std::make_unique<std::array<Voice, voiceCount>>();
    // The pending-hit queue, a chunk per reserved channel (control thread makes them, never frees
    // them while the player lives); the audio thread reads the chunks it has adopted.
    std::array<std::atomic<PendingChunk*>, maxChannels> pendingChunks{};
    std::atomic<int> reservedPending{};
    std::array<PendingChunk*, maxChannels> adoptedChunks{};
    int adoptedCount{}, pendingCapacity{};
    std::atomic<std::uint64_t> dropped{};
    // Independent one-note engines keep same-pitch overlaps and releases separate.
    // The shared rack voice pool still limits the total to 64 voices, not 64x16.
    std::unique_ptr<std::array<SynthEngine, voiceCount>> synthStorage = std::make_unique<std::array<SynthEngine, voiceCount>>();
    const TuningTable* tuning{};   // MIDI-09: owned by the ToneEngine; null is the standard tuning
    std::unique_ptr<std::array<MidiNote, maxMidiNotes>> midiStorage = std::make_unique<std::array<MidiNote, maxMidiNotes>>();
    int midiCount{}, midiSample{};
    int pluginHeld{};   // plugin voices playing: each still owes a note-off (D9)
    std::array<Voice, voiceCount>& voices = *voiceStorage;
    int pendingCount{};
    std::uint64_t pendingOrder{};
    std::int64_t now{}, nextDue{};   // samples rendered so far, and when the soonest pending hit is due
    double stepSamples{5512.5};
    std::array<float, maxChannels> gain = [] { std::array<float, maxChannels> g{}; g.fill(1.0f); return g; }();
    std::array<float, maxChannels> pan{};
    std::array<bool, maxChannels> wasAudible = [] { std::array<bool, maxChannels> a{}; a.fill(true); return a; }();
    double sampleRate{44100.0};
    float smoothing{0.1f}, releaseCoefficient{0.99f};
    std::uint64_t ageCounter{};
    std::uint32_t random{seed};
    std::array<std::uint32_t, launchSlots + timelineSlots> instanceRandom = [] {
        std::array<std::uint32_t, launchSlots + timelineSlots> states{}; states.fill(seed); return states;
    }();
    int controlCountdown{};
    int tracksInUse{4};
    int lastStep{-1};
    bool wasRunning{false};
};

} // namespace alien::rack
