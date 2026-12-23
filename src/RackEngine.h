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
    static MidiExpression midiExpression(NoteExpression::Value value) noexcept;
    static constexpr int pluginExpressionInterval = 128;   // samples between a plug-in note's expression updates
    static constexpr int maxMidiNotes = 1024;
    static_assert(voiceCount * 2 <= maxMidiNotes, "every plugin voice's note-off, and as many new notes, fit in a block");
    const MidiNote* midiNotes() const noexcept { return midiStorage->data(); }
    int midiNoteCount() const noexcept { return midiCount; }
    void clearMidiNotes() noexcept { midiCount = 0; midiSample = 0; }
    // A plugin channel's fader and pan as they glide (the same values the rack's own voices follow).
    // PARITY-33: what the Song's channel lanes set for this block; a field not set leaves the channel's own control.
    struct ChannelAutomation {
        bool hasVolume{}, hasPan{}, hasMute{}, muted{};
        float volume{}, pan{};
    };
    void clearAutomation() noexcept { automated = {}; }
    ChannelAutomation* automationFor(int channel) noexcept { return channel >= 0 && channel < maxChannels ? &automated[static_cast<std::size_t>(channel)] : nullptr; }
    // Mute and solo applied, with a mute lane standing in for the channel's own mute while it plays.
    bool audible(const Snapshot& snap, int channel) const noexcept {
        if (channel < 0 || channel >= snap.channelCount) return false;
        const auto& a = automated[static_cast<std::size_t>(channel)];
        if (!a.hasMute) return snap.audible(channel);
        return !a.muted && (!snap.anySolo || snap.channels[static_cast<std::size_t>(channel)].solo);
    }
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
    bool reserveChannels(int channels) noexcept;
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
    double pitchRatio(int root, int semitones) const noexcept;
    void prepare(double rate) noexcept;
    // Fades every sound out over a few milliseconds, drops hits not yet played and rewinds the clock.
    void stop() noexcept;

    std::uint64_t playingClip(int slot = 0) const noexcept { return validSlot(slot) ? launches[static_cast<std::size_t>(slot)].clip : 0; }
    std::uint64_t waitingClip(int slot = 0) const noexcept { return validSlot(slot) && launches[static_cast<std::size_t>(slot)].queued ? launches[static_cast<std::size_t>(slot)].request : noLaunchRequest; }

    // Each Session row owns a launch slot; the Rack menu keeps slot zero. Selection
    // seeds only slot zero at transport start. Requests replace only their slot.
    // A global stop (request == 0) also clears all Session slots on the boundary.
    void processLaunched(const Snapshot& snap, const SampleTable& clips, bool running, double bpm, int activeTracks,
                         int samples, float* const* left, float* const* right, std::uint64_t request,
                         int quantization, bool startSelected, const LaunchTick* ticks = nullptr, int tickCount = 0,
                         std::uint64_t sceneRequest = noLaunchRequest, int sceneSample = -1,
                         const LaunchSources* requests = nullptr, const LaunchSources* sceneSources = nullptr) noexcept;

    // Plays one channel now, as when its name is clicked. Mute, solo and
    // probability do not apply: a preview always sounds.
    void audition(const Snapshot& snap, int channel, float velocity, const SessionAudioClip* clip, int pitch = 0, bool held = false) noexcept;

    // Renders `samples` samples and ADDS them to the per-bus output pointers.
    // While `running`, the selected pattern loops on the built-in step clock.
    void process(const Snapshot& snap, const SampleTable& clips, bool running, double bpm, int activeTracks,
                 int samples, float* const* left, float* const* right) noexcept;

    // One step of one pattern, due on a given sample of the block. The arrangement
    // timeline decides when each step is due (it knows where every pattern region
    // begins, ends and loops), so no clock runs here.
    struct TimelineHit { int sample{}, pattern{}, step{}; std::int64_t remainingSamples{std::numeric_limits<std::int64_t>::max()}; std::int64_t elapsedSamples{};
        int instance{-1}; bool reset{}; double samplesPerStep{};
        std::int64_t pass{};   // PROD-04: which pass of the pattern this step is in, from the region's content start
    };
    // `hits` must be in ascending order of sample. `bpm` sets how far nudges and ratchets reach.
    void processTimeline(const Snapshot& snap, const SampleTable& clips, bool running, const TimelineHit* hits, int hitCount,
                         double bpm, int activeTracks, int samples, float* const* left, float* const* right) noexcept;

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
    void releaseInstance(int instance) noexcept;
    // Shared block loop. `onSample(i)` runs before sample i while `running` and
    // starts whatever is due then.
    template <class OnSample>
    void render(const Snapshot& snap, const SampleTable& clips, bool running, int activeTracks, int samples,
                float* const* left, float* const* right, OnSample&& onSample) noexcept;

    // The length of one straight sixteenth, in samples (the clock's tempo rule).
    double stepLength(double bpm) const noexcept;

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
        bool active{false}, releasing{false}, preview{false}, plugin{false}, soundFont{false};   // soundFont: a note of an SF2 preset (T2-02)
        // MIDI-08 part 6: a built-in synth note's MPE expression, how far into the note it is and how long the note is.
        bool expressive{false};
        NoteExpression expression{};
        std::int64_t expressionAge{}, expressionLength{1};
        int colourChannel{}, glideSamples{};
        int slidPitch{-1};          // REQ-28: the note a slide took this voice to; -1: still its own note
        bool slideClaimed{};        // a slide took it since the last rendered sample
        float glideGain{1}, glideTarget{1}, glideStep{};
        int midiChannel{1};          // MIDI-08 part 7: a plug-in note's MIDI channel, and the expression it last sent
        MidiExpression sent{};
        // MIDI-08 part 8: a sampled note's expression: its unbent rate, the level its pressure gives it, and the
        // low-pass its slide closes (coefficient 1: open; the filter's state follows the sound while open).
        double baseRate{};
        float pressureGain{1.0f}, slideCoefficient{1.0f}, slideL{}, slideR{};
        // PARITY-28: a plain sample note's shaping. `shaped` is false for the default shape, which costs nothing.
        // Reverse reads the sample from its end back to `playFrames` frames in; the volume envelope is a level moved
        // by stage (0 attack, 1 hold, 2 decay, 3 sustain, 4 release); the filter is one pole per side.
        bool shaped{false}, reversed{false}, shapeEnvelope{false};
        // Loop points: `looping` repeats [loopStart, loopEnd) (frames) while held; `loopBack` is a ping-pong note heading backwards;
        // `loopFade` frames before loopEnd blend in the sample one loop earlier, so the seam is smooth.
        bool looping{false}, loopPing{false}, loopBack{false};
        double loopStart{}, loopEnd{}, loopFade{};
        double playFrames{};
        int envStage{}, envHoldLeft{};
        float envLevel{1.0f}, envAttackStep{}, envDecayStep{}, envSustain{1.0f}, envReleaseCoefficient{0.99f};
        std::uint8_t filterKind{};
        float filterCoefficient{1.0f}, filterL{}, filterR{};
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
    int freePluginChannel(int index) const noexcept;
    sf2::Note& soundFontFor(const Voice& voice) noexcept { return (*soundFontStorage)[static_cast<std::size_t>(&voice - voices.data())]; }
    SynthEngine& synthFor(const Voice& voice) noexcept { return (*synthStorage)[static_cast<std::size_t>(&voice - voices.data())]; }
    void emitNote(int channel, int note, float velocity, int midiChannel = 1, int bend = -1, int pressure = -1, int slide = -1) noexcept;
    void releaseVoice(Voice& v) noexcept;
    void releaseAll() noexcept { for (auto& v : voices) releaseVoice(v); }

    // Voices of a channel that has just been muted (or removed) are released.
    void syncChannels(const Snapshot& snap) noexcept;

    // Channel faders and pans glide, and every voice's gains follow, every 16 samples.
    void updateControl(const Snapshot& snap) noexcept;

    void trigger(const Snapshot& snap, const SampleTable& clips, std::int64_t grid) noexcept;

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
        bool slide{};
    };
    static bool later(const Pending& a, const Pending& b) noexcept {
        if (a.due != b.due) return a.due > b.due;
        if (a.slide != b.slide) return a.slide;
        return a.order > b.order;
    }

    void triggerStep(const Snapshot& snap, const SampleTable& clips, const Pattern& pattern, int step, int patternIndex,
                     std::int64_t remainingSamples = std::numeric_limits<std::int64_t>::max(), std::int64_t elapsedSamples = 0, int instance = -1, std::int64_t pass = 0) noexcept;

    // A min heap over the reserved chunks bounds both memory and scheduling work. No allocation.
    // `order` is unique, so the heap order is total and hits come out exactly as they went in.
    void schedule(const Pending& hit) noexcept;
    void firePending(const Snapshot& snap, const SampleTable& clips) noexcept;
    using PendingChunk = std::array<Pending, pendingPerChannel>;
    Pending& pendingAt(int i) noexcept {
        return (*adoptedChunks[static_cast<std::size_t>(i / pendingPerChannel)])[static_cast<std::size_t>(i % pendingPerChannel)];
    }
    void siftUp(int i) noexcept;
    void siftDown(int i) noexcept;
    // Audio thread: takes the chunks reserved since the last block. No allocation.
    void adoptPending() noexcept;
    // A note's length in samples at the current tempo (MIDI-08 part 6: its expression runs over this).
    std::int64_t noteSamples(const PianoRollNote& note) const noexcept {
        return std::max<std::int64_t>(1, std::llround(note.lengthSteps * stepSamples));
    }
    void play(const Snapshot& snap, const SampleTable& clips, int c, float velocity, float stepPan, int pitch, std::int64_t gate, int pattern = -1, std::uint64_t sequence = 0, int instance = -1,
              const NoteExpression* expression = nullptr, std::int64_t length = 0, NotePerformance performance = {}) noexcept;

    // A key-mapped sample (T2-01) plays the zone holding the note, pitched from the zone's root. A note on no zone is
    // silent. `semitones` comes back as the offset from that root.
    static const SessionAudioClip* zoneFor(const SessionAudioClip& map, int& semitones, int& root) noexcept;

    // Null when a plugin note has no room in this block's list (see maxMidiNotes); nothing changes then.
    Voice* start(const Channel& channel, int index, const SessionAudioClip* clip, float velocity, float stepPan, int semitones,
                 bool preview = false, int instance = -1, int root = stepPitchBaseNote,
                 const NoteExpression* expression = nullptr, std::int64_t length = 0, int colourChannel = 0) noexcept;

    // MIDI-08 part 8: how a sampled note (plain, sliced, zoned, granular or resynthesized) answers its expression.
    // Bend moves its pitch over 48 semitones either way; pressure its level from samplePressureFloor at none to full
    // at full (a neutral note, at full pressure, plays exactly as a plain one); slide below the middle closes a
    // one-pole low-pass from 20 kHz down to about 160 Hz, and the middle and above leave the sample open.
    static constexpr float samplePressureFloor = 0.3f;
    void applySampleExpression(Voice& v, const NoteExpression::Value& e) noexcept;
    // Each partial's step for a bend of `ratio`; a partial at or above 0.45 of the output rate is left out.
    void turnPartials(Voice& v, double ratio) noexcept;

    static float hermite(const float* x, std::size_t frames, std::size_t i, float f) noexcept;

    void renderSample(int index, float* const* left, float* const* right) noexcept;

    std::uint32_t nextRandom(int instance) noexcept;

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
    std::unique_ptr<std::array<sf2::Note, voiceCount>> soundFontStorage = std::make_unique<std::array<sf2::Note, voiceCount>>();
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
    float volumeFor(const Snapshot& snap, std::size_t c) const noexcept {
        return (automated[c].hasVolume ? automated[c].volume : snap.channels[c].volume) / defaultChannelVolume;
    }
    float panFor(const Snapshot& snap, std::size_t c) const noexcept { return automated[c].hasPan ? automated[c].pan : snap.channels[c].pan; }
    std::array<ChannelAutomation, maxChannels> automated{};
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
