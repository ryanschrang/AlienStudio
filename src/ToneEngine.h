#pragma once
#include "NoteRepeat.h"
#include "LiveStretch.h"
#include "Arpeggiator.h"
#include "MidiFx.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "SynthEngine.h"
#include "NoteQueue.h"
#include "FactoryPresetPreview.h"
#include "UserSynthPatch.h"
#include "SamplePreview.h"
#include "LiveLoudness.h"
#include "MasterCompare.h"
#include "LiveChords.h"
#include "MusicalContext.h"
#include "SessionAudioLoop.h"
#include "SpectrumAnalyser.h"
#include "StereoMeter.h"
#include "ReferenceTrack.h"
#include "RetiringMailbox.h"
#include "StepClock.h"
#include "PianoRollSequence.h"
#include "MidiInputEngine.h"
#include "MidiOutputEngine.h"
#include "CueOutput.h"
#include "Talkback.h"
#include "SurroundMonitor.h"
#include "ExternalSyncEngine.h"
#include "MidiClockSync.h"
#include "MtcSync.h"
#include "ParameterAutomation.h"
#include <string_view>
#include "MidiControllerMappings.h"
#include "DjMidiTap.h"
#include "SessionAudioClip.h"
#include "TrackMixer.h"
#include "SessionProject.h"
#include "DrumSampler.h"
#include "Arrangement.h"
#include "StreamedClipView.h"
#include "AudioCapture.h"
#include "PluginRuntime.h"
#include "DeviceAudition.h"
#include "StemCapture.h"
#include "MidiRecording.h"
#include "MidiCapture.h"
#include "SongRecording.h"
#include "RackEngine.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <ableton/Link.hpp>
#include "LinkTransport.h"

// Fixed-capacity array stored on the heap. Allocated once at construction, so
// large per-track buffers do not bloat the engine object (or a test's stack)
// and nothing is ever allocated on the audio thread.
template <class T, std::size_t N>
class FixedHeapArray {
public:
    FixedHeapArray() : data(std::make_unique<std::array<T, N>>()) {}
    T& operator[](std::size_t i) noexcept { return (*data)[i]; }
    const T& operator[](std::size_t i) const noexcept { return (*data)[i]; }
    static constexpr std::size_t size() noexcept { return N; }
    T* raw() noexcept { return data->data(); }
    auto begin() noexcept { return data->begin(); }
    auto end() noexcept { return data->end(); }
    auto begin() const noexcept { return data->cbegin(); }
    auto end() const noexcept { return data->cend(); }
private:
    std::unique_ptr<std::array<T, N>> data;
};

// One object per track slot, created when a project first uses the slot (T1-04 D3) instead of for
// every compiled slot. reserve() runs on the control thread and publishes the object through an
// atomic pointer; objects are never freed while the store lives, so a reference once handed out
// stays valid. operator[] reads a slot that has been reserved: the audio thread only reads slots
// below a count published after reserving them.
template <class T, std::size_t N>
class SlotStore {
public:
    SlotStore() = default;
    SlotStore(const SlotStore&) = delete;
    SlotStore& operator=(const SlotStore&) = delete;
    ~SlotStore() { for (auto& slot : slots) delete slot.load(std::memory_order_relaxed); }
    T& reserve(std::size_t i) {
        if (auto* held = slots[i].load(std::memory_order_acquire)) return *held;
        auto* made = new T();
        slots[i].store(made, std::memory_order_release);
        return *made;
    }
    T& operator[](std::size_t i) noexcept { return *slots[i].load(std::memory_order_acquire); }
    const T& operator[](std::size_t i) const noexcept { return *slots[i].load(std::memory_order_acquire); }
    bool reserved(std::size_t i) const noexcept { return i < N && slots[i].load(std::memory_order_acquire) != nullptr; }
    std::size_t reservedCount() const noexcept {
        std::size_t count = 0;
        for (const auto& slot : slots) count += slot.load(std::memory_order_acquire) != nullptr ? 1 : 0;
        return count;
    }
    static constexpr std::size_t size() noexcept { return N; }
private:
    std::array<std::atomic<T*>, N> slots{};
};

// Per-slot mailboxes the GUI writes and the callback reads. operator[] (control thread) creates the
// slot's mailbox on first use, so a publish never meets a missing one; the callback reads with ready(),
// and only for slots it has adopted (T1-04 D3).
template <class T, std::size_t N>
class MailboxSlots : public SlotStore<T, N> {
public:
    T& operator[](std::size_t i) { return this->reserve(i); }
    T& ready(std::size_t i) noexcept { return SlotStore<T, N>::operator[](i); }
};

// The Channel Rack's snapshot mailbox, which first reserves the rack player's pending-hit queue
// for the snapshot's channels (T1-04 D8), so a published channel always has room for its hits.
class RackSnapshotMailbox {
public:
    explicit RackSnapshotMailbox(alien::rack::RackPlayer& p) noexcept : player(p) {}
    // Control thread. If the queue cannot be reserved the snapshot is still published (the edit has
    // happened); the player keeps the room it has and counts hits it cannot keep. Callers that can
    // refuse first check ToneEngine::prepareRackChannels.
    bool publish(std::shared_ptr<const alien::rack::Snapshot> value) {
        if (value) player.reserveChannels(value->channelCount);
        return box.publish(std::move(value));
    }
    const alien::rack::Snapshot* consume() noexcept { return box.consume(); }
    const alien::rack::Snapshot* current() const noexcept { return box.current(); }
    std::size_t collect() { return box.collect(); }
private:
    alien::rack::RackPlayer& player;
    alien::rack::SnapshotMailbox box;
};

class ToneEngine : public juce::AudioIODeviceCallback {
public:
    // Pre-allocated capacity; activeTracks says how many the session uses.
    static constexpr std::size_t sessionTracks = static_cast<std::size_t>(alien::maxSessionTracks);
    // Level of decoded audio clips before the track fader (it used to be 0.25, -12 dB).
    static constexpr float audioClipLevel = alien::timeline::audioClipLevel;
    std::array<std::atomic<bool>, 16> steps{};
    std::array<std::atomic<int>, 16> stepPitches{};
    std::array<std::atomic<int>, 16> stepVelocities{};
    std::atomic<bool> playing{false};
    std::atomic<bool> arrangementPreparing{false}; // background warp cache is not ready
    std::atomic<double> bpm{120.0};
    std::atomic<int> currentStep{-1}, preset{0};
    alien::user_synth::LivePatchSlot liveCustomPatch; // PARITY-15: user patch for the live / step synth
    alien::SoundControls liveSound;   // the live synth's drum and string settings (INST-06, INST-05)
    // MIDI-09: the project tuning every built-in synth (live keyboard, Session tracks, rack channels) plays.
    alien::TuningTable tuning;
    FixedHeapArray<alien::TrackControls, sessionTracks> tracks;   // on the heap: the engine object must stay small
    std::array<alien::ReturnControls, alien::maxReturns> returns;   // return slots; `active` says which exist
    std::array<alien::VcaControls, alien::maxVcas> vcas;   // VCA faders (ROADMAP 7.2); members name one in their `vca`
    std::array<alien::BusControls, alien::maxBuses> buses;   // group buses; `active` says which exist
    std::unique_ptr<alien::StemCapture> stemCapture; // Idle offline engine only; never set on live engine.
    alien::MasterControls masterControls;
    alien::CueOutputControls cueOutput;
    alien::TalkbackControls talkback;
    // Discrete monitor layout (C3): stereo master feeds front L/R; other speakers stay silent for now.
    alien::SurroundMonitorControls surroundMonitor;
    // Live crossfader position: -1 is A, 0 is centre, +1 is B.
    std::atomic<float> crossfadePosition{0.0f};
    // Record, count-in and metronome state shared with the GUI, and the delay the
    // audio device reports between rendering a sample and hearing it.
    alien::RecordControls recording;
    std::atomic<int> deviceLatencySamples{0}, deviceInputLatencySamples{0};
    // Capture MIDI (MIDI-04): every note played live, stamped with the capture clock (seconds of audio rendered
    // since the engine was made), for the GUI to drain into its history. captureClockNow is where the clock is.
    alien::capture::CaptureRing capturedNotes;
    std::atomic<double> captureClockNow{0.0};
    // A Song-view audio take (recording.audioTake): the armed tracks' sinks and what was captured.
    std::unique_ptr<alien::SongTakeCapture> songTake = std::make_unique<alien::SongTakeCapture>();
    // 128 pads a track (about 9 KiB each) are too big to sit inside the engine object: tests keep a whole engine on the stack.
    MailboxSlots<alien::DrumKitControls, sessionTracks> drumKits;   // created as slots are used (LIVE-04)
    FixedHeapArray<NoteQueue, sessionTracks> drumAuditions;
    std::atomic<int> liveDrumTrack{-1};
    // A Channel Rack channel whose plugin instrument plays the live MIDI (T1-09), or -1. A track in liveDrumTrack,
    // and an armed track while recording, take precedence.
    std::atomic<int> liveRackChannel{-1};
    alien::ArrangementMailbox arrangementMailbox;
    alien::DeviceAudition deviceAudition;   // REQ-21: the device open in Plug Studio, heard on one track
    // The arrangement timeline. The GUI asks for a position with timelineSeek (the
    // song starts there when playback starts, or jumps there if it is playing) and
    // reads where the song is from timelinePosition. Both count ticks (960 to a
    // quarter note); -1 means "no request" and "not playing".
    // A store from the message thread first loads that place of the streamed live-warped clips (PARITY-16).
    struct SeekRequest {
        std::function<void(std::int64_t)> prepare;
        std::atomic<std::int64_t> tick{-1};
        void store(std::int64_t to, std::memory_order order = std::memory_order_seq_cst) {
            if (to >= 0 && prepare) prepare(to);
            tick.store(to, order);
        }
        void storeFromAudio(std::int64_t to) noexcept { tick.store(to, std::memory_order_relaxed); }
        std::int64_t load(std::memory_order order = std::memory_order_seq_cst) const noexcept { return tick.load(order); }
        std::int64_t exchange(std::int64_t to, std::memory_order order = std::memory_order_seq_cst) noexcept { return tick.exchange(to, order); }
    };
    SeekRequest timelineSeek;
    std::atomic<std::int64_t> timelinePosition{-1};
    std::atomic<std::int64_t> timecodePosition{-1};   // MTC can locate the playhead while stopped
    // Export only: a tick before the end of the song where playback stops (-1: the song's end).
    std::atomic<std::int64_t> timelineEnd{-1};
    // P0 WS-5: the track automation lanes being written now, one mask per track (bit `parameter`: volume 0, pan 1,
    // sends from 2). The Song plays the control, not the lane, while it is written. Set by the message thread.
    std::array<std::atomic<std::uint32_t>, sessionTracks> automationWriting{};
    // PARITY-33 part 6: the mixer lanes (master, returns, buses) being written now, bit automation::mixSlot; the Song plays their faders.
    std::atomic<std::uint64_t> mixWriting{0};
    // PARITY-33: the Channel Rack lanes being written now: for volume, pan and mute, bit `row` set.
    std::array<std::atomic<std::uint64_t>, alien::automation::channelParameters> channelWriting{};
    static_assert(alien::automation::maxChannelStrips == alien::rack::maxChannels);
    // The macro lanes being written now, by their rack's track identity (bit `macro` set); a slot with mask 0 is free.
    // The message thread clears a slot's mask before it changes the slot's rack, so a reader sees at worst one block
    // of a stale or missing entry. The audio thread only reads, with no lock.
    struct MacroWriting { std::atomic<std::uint64_t> rack{}; std::atomic<std::uint32_t> mask{}; };
    static constexpr std::size_t macroWritingSlots = 16;
    std::array<MacroWriting, macroWritingSlots> macroWriting{};
    // Message thread: publishes the macro lanes being written (AutomationWriter::macrosWriting); past the slots, the
    // rest go on playing their lanes.
    void setMacrosWriting(const std::vector<std::pair<std::uint64_t, std::uint32_t>>& writing) noexcept {
        for (std::size_t i = 0; i < macroWritingSlots; ++i) {
            const auto [rack, mask] = i < writing.size() ? writing[i] : std::pair<std::uint64_t, std::uint32_t>{0, 0};
            auto& slot = macroWriting[i];
            if (slot.rack.load(std::memory_order_relaxed) == rack && slot.mask.load(std::memory_order_relaxed) == mask) continue;
            slot.mask.store(0, std::memory_order_release);
            slot.rack.store(rack, std::memory_order_release);
            slot.mask.store(mask, std::memory_order_release);
        }
    }
    // Audio thread: whether a macro lane is being written, so the Song plays the macro's knob instead.
    bool macroLaneWriting(std::uint64_t rack, int macro) const noexcept {
        if (macro < 0 || macro >= 32) return false;
        for (const auto& slot : macroWriting) {
            const auto mask = slot.mask.load(std::memory_order_acquire);
            if (mask != 0 && slot.rack.load(std::memory_order_acquire) == rack && ((mask >> static_cast<unsigned>(macro)) & 1u)) return true;
        }
        return false;
    }
    // The plugin parameter lanes being written now, by their plugin's instance identity and a hash of the parameter's
    // ID; a slot with instance 0 is free. Like macroWriting: the message thread frees a slot before it changes it, so a
    // reader sees at worst one block of a stale or missing entry, and the audio thread only reads.
    struct ParameterWriting { std::atomic<std::uint64_t> instance{}; std::atomic<std::uint64_t> id{}; };
    static constexpr std::size_t parameterWritingSlots = 16;
    std::array<ParameterWriting, parameterWritingSlots> parameterWriting{};
    std::atomic<std::size_t> parametersWritingCount{0};
    // FNV-1a: no allocation, the same on both threads.
    static std::uint64_t parameterIdHash(std::string_view id) noexcept {
        std::uint64_t hash = 14695981039346656037ull;
        for (const unsigned char c : id) { hash ^= c; hash *= 1099511628211ull; }
        return hash;
    }
    // Message thread: publishes the plugin lanes being written (AutomationWriter::pluginsWriting); past the slots, the
    // rest go on playing their lanes.
    void setParametersWriting(const std::vector<alien::automation::ParameterTarget>& writing) noexcept {
        for (std::size_t i = 0; i < parameterWritingSlots; ++i) {
            const std::uint64_t instance = i < writing.size() ? writing[i].instance : 0;
            const std::uint64_t id = i < writing.size() ? parameterIdHash(writing[i].parameterId) : 0;
            auto& slot = parameterWriting[i];
            if (slot.instance.load(std::memory_order_relaxed) == instance && slot.id.load(std::memory_order_relaxed) == id) continue;
            slot.instance.store(0, std::memory_order_release);
            slot.id.store(id, std::memory_order_release);
            slot.instance.store(instance, std::memory_order_release);
        }
        parametersWritingCount.store(std::min(writing.size(), parameterWritingSlots), std::memory_order_release);
    }
    // Audio thread: whether a plugin parameter's lane is being written, so the Song leaves the parameter to the person.
    bool parameterLaneWriting(const alien::automation::ParameterTarget& target) const noexcept {
        if (parametersWritingCount.load(std::memory_order_acquire) == 0 || target.instance == 0) return false;
        const auto id = parameterIdHash(target.parameterId);
        for (const auto& slot : parameterWriting)
            if (slot.instance.load(std::memory_order_acquire) == target.instance && slot.id.load(std::memory_order_acquire) == id) return true;
        return false;
    }
    TimedNoteQueue notes;
    alien::SamplePreview samplePreview;
    // T2-03: the loudness of what the Master output plays (after the master volume, before the output's safety
    // limiter), measured in the callback with fixed storage; paused while the reference is heard, so it is the mix's. The interface reads it and may ask for a reset.
    alien::LiveLoudness masterLoudness;
    alien::MasterCompare masterCompare;   // T2-03: hear the mix before Master FX at the loudness after them
    // T2-03: what the Master output plays (the mix or the reference), for the spectrum display. Fixed ring.
    alien::spectrum::Tap masterSpectrum;
    alien::StereoMeter masterStereo;   // T2-03: correlation, width and balance of what the Master output plays
    // T2-03: a mastering reference. The message thread publishes it; while referenceListening is on, the Master
    // output plays it instead of the mix (both at the master volume), so the two can be switched while playing.
    alien::RetiringMailbox<alien::reference::Audio> referenceMailbox{std::make_shared<const alien::reference::Audio>()};
    std::atomic<bool> referenceListening{false};
    alien::reference::Player referencePlayer;   // audio thread
    alien::FactoryPresetPreview factoryPresetPreview; // isolated monitor preview; never a project instrument
    alien::MidiInputPipe midi;
    alien::dj::MidiTap djMidi;   // DJ-06: pads and knobs the DJ window has taken
    std::array<alien::MidiOutputPipe, sessionTracks> midiOutputs;
    alien::ExternalSyncMailbox<> externalSync;
    std::atomic<alien::SyncSource> syncSource{alien::SyncSource::internal};
    std::unique_ptr<ableton::Link> linkSession{std::make_unique<ableton::Link>(120.0)};
    // A tempo the user set, waiting to be sent to the Link session (0 = none).
    std::atomic<double> linkTempoRequest{0.0};
    alien::LinkTransport linkTransport; // audio thread only
    alien::MidiClockOutputScheduler midiClockOutput;
    alien::MtcOutputScheduler midiTimecodeOutput;
    alien::MidiControllerMappings controllerMappings;
    alien::MidiControllerEventQueue controllerEvents;
    MailboxSlots<alien::PianoRollMailbox, sessionTracks> pianoRollNotes;      // created as slots are used (T1-04 D3)
    MailboxSlots<alien::SessionClipMailbox, sessionTracks> pianoRollLaunches;
    // PARITY-09 MIDI FX: each track's chain, published by the message thread and adopted at the start of a block. The
    // chain sits between the track's clip playback and its instrument (see sendPattern).
    MailboxSlots<alien::midifx::ChainMailbox, sessionTracks> midiFxChains;
    MailboxSlots<alien::GrooveMailbox, sessionTracks> trackGrooves;   // MIDI-05: the groove each track's clips play
    // Audio thread, or a test between callbacks: whether a track's chain changes its notes, and how many notes it sounds.
    bool midiFxActive(std::size_t track) const noexcept { return track < sessionTracks && midiFx.reserved(track) && midiFx[track].active(); }
    int midiFxSounding(std::size_t track) const noexcept { return track < sessionTracks && midiFx.reserved(track) ? midiFx[track].sounding() : 0; }
    std::array<std::atomic<int>, sessionTracks> sessionTrackPositions;
    std::atomic<int> patternMode{0}, pianoRollPosition{-1};
    std::array<std::atomic<int>, sessionTracks> requestedPianoRollClip;
    std::array<std::atomic<int>, sessionTracks> activePianoRollClip;
    // Number of Session tracks in use (scene launches wait for this many).
    // How many Session track slots the project uses. Set it with setActiveTracks (control thread), which
    // first prepares what those slots need; the audio thread only reads it.
    std::atomic<int> activeTracks{alien::sessionProjectTrackCount};
    // Control thread (T1-04 D). Reserves what every slot below `tracks` needs and has not got yet: four stream
    // voices (two for its clips, two for a crossfade's outgoing clip, D2) and its note state, the note and
    // launch mailboxes and the note scheduler (D3). Then it publishes the count; the callback adopts a
    // reserved slot at its next block. Nothing is freed when a project shrinks (a later, larger one reuses
    // it), so a project pays for the most track slots it has used, not the compiled limit.
    // Control thread. Reserves the stream voices and note state of every slot below `tracks`. T1-04 D7:
    // returns false when memory runs out, keeping what it reserved; a slot counts as reserved only when
    // all of it is, so a later call carries on where this one stopped.
    bool prepareTracks(int tracks) noexcept;
    // Track slots whose stream voices and note state all exist.
    int preparedTracks() const noexcept { return static_cast<int>(reservedSlots.load(std::memory_order_acquire)); }
    // Control thread (T1-04 D8): room in the rack's pending-hit queue for `channels` Channel Rack
    // channels. False if memory ran out; preparedRackChannels() then says how many have room.
    bool prepareRackChannels(int channels) noexcept { return rackPlayer.reserveChannels(channels); }
    int preparedRackChannels() const noexcept { return rackPlayer.reservedChannels(); }
    // Hits the rack's pending queue had no room for (audio thread writes; diagnostics and tests).
    std::uint64_t droppedRackHits() const noexcept { return rackPlayer.droppedHits(); }
    // MIDI events for Song and Session track instruments dropped because a block had too many (T1-04 D11).
    std::uint64_t droppedTrackMidi() const noexcept { return plugins->droppedTrackEvents(); }
    // Control thread. Prepares the slots, then publishes the count. If they cannot all be prepared, the
    // count published is the slots that exist, and the answer is false: the controller checks with
    // prepareTracks() before it commits a larger project, so this happens only to a caller that did not.
    bool setActiveTracks(int tracks);
    // Stream voices the engine holds, of DiskAudioStreamService::voiceCount (four per reserved slot).
    std::size_t reservedStreamVoices() const noexcept { return diskStreams.reservedVoices(); }
    // Track slots whose note scheduler exists (T1-04 D3), of sessionTracks.
    std::size_t reservedNoteSlots() const noexcept { return rolls.reservedCount(); }
    // T1-04 D5. To free the audio of a project it replaced, the controller first publishes the new project,
    // then stores a new number in audioReleaseRequest. The callback stops everything that could still point
    // into the old audio and answers with the same number in audioReleaseDone; only then may it be freed.
    std::atomic<std::uint64_t> audioReleaseRequest{0}, audioReleaseDone{0};
    // T1-04 D16. Audio an edit left unreachable (no undo or redo step, clipboard or cache can bring it back) is
    // freed during the session through a lighter request: the callback answers it only while the transport is
    // stopped, and then stops only what can point into audio (clip players, crossfade tails, Song lanes, drum
    // and Channel Rack voices), not synth notes being played live. While playing it waits.
    std::atomic<std::uint64_t> editedAudioRequest{0}, editedAudioDone{0};
    std::atomic<bool> synchronizedSceneLaunch{false};
    // Scene follow actions (T2-05): each synchronized scene launch (or stop) counts here when it starts, at the
    // Session beat it starts on; sessionBeat is the Session transport's beat at the end of the last block, or -1
    // when the Session is not playing.
    std::atomic<std::uint64_t> sceneStarts{0};
    std::atomic<int> sessionBarSteps{16};   // 7.4: sixteenths in a Session bar; a scene's time signature sets it, the controller puts 16 back
    // INTEL-01 Play in key: live notes (MIDI input and the typing keyboard) are snapped to the project scale, or to the
    // Song chord at the playhead, before they are played or recorded. liveScaleMask is the project scale's pitch
    // classes, set by the message thread when the scale changes.
    std::atomic<int> liveKeyMode{static_cast<int>(alien::music::KeyLock::off)};
    std::atomic<std::uint16_t> liveScaleMask{alien::music::allClasses};
    // REQ-33 and REQ-40 (LiveChords.h): with chordKeys on, one note from MIDI or the typing keyboard plays the chord of
    // the key on it; chordPads takes the chord pads' presses, which play chords either way. chordKey is the scale the
    // chords come from (chordKeyValue). Message thread sets all of them; nothing here is saved in a project.
    std::atomic<bool> chordKeys{false}, chordSevenths{false}, chordSmooth{true};
    std::atomic<int> chordStrumMs{0}, chordHumanize{0};
    std::atomic<int> chordKey{0};
    // REQ-33: the project scale (a chordKeyValue), for a saved Chord device that plays in key.
    std::atomic<int> projectKey{0};
    static int chordKeyValue(const alien::ProjectMusicalScale& scale) noexcept {
        const auto used = alien::music::chordScale(scale);
        return used.rootPitchClass * 16 + static_cast<int>(used.type);
    }
    TimedNoteQueue chordPads;
    // REQ-44: a chord bank's pads. Pad notes 0 to 6 play these chords (root * 64 + ChordType, -1 none); the pads of the
    // key send the scale's own notes, from middle C up, which never collide with them.
    std::array<std::atomic<int>, 7> padChords{-1, -1, -1, -1, -1, -1, -1};
    // MIDI-07 Note repeat (NoteRepeat.h): held live notes strike again on a beat grid. The rate is an index into
    // NoteRepeat::rateBeats (0 off), set by the message thread.
    std::atomic<int> noteRepeatRate{0};
    // MIDI-08: live input comes from an MPE controller (one note per channel): the built-in synths bend 48 semitones
    // and follow each note's pressure and slide (CC 74). Kept for the session; off by default.
    std::atomic<bool> mpeMode{false};
    // MIDI-08 part 2 (audio thread): each MIDI channel's latest MPE expression (index 1..16) and which changed this block.
    std::array<alien::RecordEvent, 17> expressionNow{};
    std::uint32_t expressionChanged{};
    // MIDI-08 part 3 (audio thread): what each track last sent its plug-in instrument on each MPE note channel.
    static constexpr int pluginExpressionChannel = 3, pluginExpressionVoices = 14;
    struct SentExpression { int bend{-1}, pressure{-1}, slide{-1}; };
    std::array<std::array<SentExpression, pluginExpressionVoices>, sessionTracks> pluginExpressionSent{};
    // Held notes the repeat follows; audio-thread state, so read it only while no device is running (tests).
    int noteRepeatHeld() const noexcept { return noteRepeat.heldCount(); }
    // INTEL-01 live arpeggiator (Arpeggiator.h): while arpRate is on (an index into NoteRepeat::rateBeats, 0 off), held
    // live keys play one at a time on the grid in arpOrder (Arpeggiator::Order) over arpOctaves octaves, instead of
    // as a chord. Set by the message thread; it takes the place of Note repeat while on.
    std::atomic<int> arpRate{0}, arpOrder{0}, arpOctaves{1};
    // Keys the arpeggiator holds, and the note it is sounding (-1 none); audio-thread state, so read them only while
    // no device is running (tests).
    int arpeggiatorHeld() const noexcept { return arpeggiator.heldCount(); }
    int arpeggiatorSounding() const noexcept { return arpeggiator.soundingNote(); }
    // T2-05: an audio loop being recorded into a Session clip (SessionAudioLoop.h). The controller stores it; the
    // engine takes it at the start of a block and lets go of it once it is done or cancelled.
    std::atomic<alien::SessionLoopCapture*> sessionLoop{nullptr};
    std::atomic<double> sceneStartBeat{0.0}, sessionBeat{-1.0};
    std::atomic<std::uint64_t> sceneRackClip{alien::rack::RackPlayer::noLaunchRequest};
    // Slot zero is the Rack menu; slots 1..16 belong to Session tracks.
    using RackSources = alien::rack::RackPlayer::LaunchSources;
    static_assert(alien::rack::RackPlayer::timelineSlots == alien::timeline::rackLanes);
    static_assert(alien::PluginRuntime::maxRackChannels == alien::rack::maxChannels, "one plugin slot per rack channel");
    static_assert(alien::DiskAudioStreamService::voiceCount >= 4 * sessionTracks, "two clip and two crossfade stream voices per track slot");
    std::array<std::atomic<std::uint64_t>, sessionTracks> requestedTrackRackClip{}, sceneTrackRackClip{}, activeTrackRackClip{}, queuedTrackRackClip{};
    std::atomic<int> launchQuantizationSteps{16}; // One bar by default (16 sixteenth-note steps).
    // Channel Rack. The project is published as an immutable snapshot; each
    // channel's decoded sample is an immutable clip retained by the session
    // owner; previews from the GUI arrive as (channel, velocity) events.
    // Rack mode seeds playback from selection once; explicit launches use library identities.
    RackSnapshotMailbox rackMailbox{rackPlayer};   // only keeps the reference; rackPlayer is made later
    std::atomic<std::uint64_t> requestedRackClip{alien::rack::RackPlayer::noLaunchRequest};
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "Rack launch requests must be lock-free");
    std::atomic<std::uint64_t> activeRackClip{0}, queuedRackClip{alien::rack::RackPlayer::noLaunchRequest};
    std::atomic<bool> rackPerformMode{false}; // GUI view changes keep Perform playback while editing rack notes
    std::atomic<bool> resetRackPlayback{false}; // a new/opened document has its own identity namespace
    alien::rack::RackPlayer::SampleTable rackSamples{};
    NoteQueue rackAuditions;
    // Piano-roll key previews (PROD-06): a note played on one Session track's own instrument (its plugin, drum
    // sampler or synth), whatever the transport is doing and never recorded. Message thread pushes; see trackAuditionEvent.
    NoteQueue trackAuditions;
    static constexpr int trackAuditionEvent(int track, int note) noexcept { return (note & 0x7f) | (track << 8); }
    // Rack preview pitch is relative to C4 (-60..67); retain the original packing for drum-range previews.
    static constexpr int rackPreviewHeld = 1 << 25;
    static constexpr int rackAuditionEvent(int channel, int pitch = 0, bool held = false) noexcept {
        pitch = std::clamp(pitch, -60, 67);
        const int encoded = pitch == 0 ? channel : (pitch >= -24 && pitch <= 24 ? channel | ((pitch + 25) << 8) : channel | ((pitch + 61) << 8) | (1 << 24));
        return encoded | (held ? rackPreviewHeld : 0);
    }
    std::atomic<int> rackStep{-1}; // step of the selected pattern that started last, or -1

    ToneEngine();

    const alien::DiskAudioFile* retainDiskAudioSource(std::shared_ptr<const alien::DiskAudioFile> source) {
        return diskStreams.retain(std::move(source));
    }
    // For a render's own engine, before it plays anything: disk-streamed clips are then read on the
    // rendering thread, so the same project always renders to the same samples.
    void renderStreamsDeterministically() noexcept { diskStreams.setDeterministic(); streamWindows.setDeterministic(); }
    std::uint64_t sessionStreamUnderruns(std::size_t track) const noexcept {
        return track < sessionTracks ? audioPlayers[track].underrunCount() + tailPlayers[track].underrunCount() : 0;
    }
    bool sessionStreamFailed(std::size_t track) const noexcept {
        return track < sessionTracks && (audioPlayers[track].streamFailed() || tailPlayers[track].streamFailed());
    }
    // The Session audio a track is playing and the frame it plays next. Audio thread, or a test between callbacks.
    const alien::SessionAudioClip* playingSessionAudio(std::size_t track) const noexcept {
        return track < sessionTracks ? audioPlayers[track].playingClip() : nullptr;
    }
    double sessionAudioPosition(std::size_t track) const noexcept { return track < sessionTracks ? audioPlayers[track].position() : 0.0; }
    // Streams on a track that could not be read, before or while they played, since the engine was made (T1-04 D12).
    std::uint64_t sessionStreamFailures(std::size_t track) const noexcept {
        return track < sessionTracks ? audioPlayers[track].failureCount() + tailPlayers[track].failureCount() : 0;
    }

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    // Shared by device startup and offline callback regression tests.
    void prepare(double rate);
    void audioDeviceStopped() override;
    std::atomic<alien::AudioCaptureSink*> capture{};
    // Real-time export (hardware bounce): while a sink is here, every block's stereo mix is copied to it as the finished
    // file would hold it (after Master FX, master gain and the output limiter; no click, preview or reference listening),
    // and tracks routed to direct hardware outputs join that mix as they do in an offline render. The exporter sets and
    // clears it; the device stopping seals it.
    std::atomic<alien::AudioCaptureSink*> bounce{};
    double deviceRate() const noexcept { return sampleRate; }   // the rate the engine was prepared at
    std::unique_ptr<alien::PluginRuntime> plugins = std::make_unique<alien::PluginRuntime>();

    void audioDeviceIOCallbackWithContext(const float* const* inputs, int inputChannels,
        float* const* outputs, int channels, int samples,
        const juce::AudioIODeviceCallbackContext&) override;
private:
    void renderBlock(float* const* outputs, int channels, int samples, int outputOffset);
    std::unique_ptr<std::array<std::array<float, alien::PluginRuntime::blockSize>, 2>> bounceBlock =
        std::make_unique<std::array<std::array<float, alien::PluginRuntime::blockSize>, 2>>();
    bool bounceStarted{};   // audio thread: playback has begun since the sink was set, so every block from here on is the file's   // audio thread: this block's mix for the bounce
private:
    // The group buses: their FX and alignment (PluginRuntime::processBus), then each bus's strip,
    // into the master or the bus it goes to. A bus that does not exist has no input and stays silent.
    void mixBuses(int samples) noexcept;
    alien::bus_routing::Plan busPlan;   // audio thread: this block's bus order, destinations and delays (ROADMAP 7.2)
    static bool silentBlock(const juce::AudioBuffer<float>& buffer, int samples) noexcept;
    void cancelRackRequests() noexcept;
    // Renders the Channel Rack and adds each output bus after the track
    // instruments, so a plug-in instrument on a track cannot replace it: buses
    // for Session tracks join that track (and so pass through its effects and
    // mixer strip), the master bus joins the live bus, aligned like the tracks.
    void renderRack(int samples, bool running, bool timelineRunning, bool startSelected) noexcept;
    // The Channel Rack's plugin instruments (T1-09): each plays this block's notes for its channel, and its output
    // joins the channel's bus (its track, or `live` for the master) with the channel's fader and pan (silent while
    // muted or soloed out), gliding across the block so a fader move never steps.
    static_assert(alien::rack::RackPlayer::maxMidiNotes <= alien::PluginRuntime::rackNotesPerBlock,
                  "a rack channel's instrument takes every note the rack player can give it in one block (T1-04 D9)");
    void renderRackPlugins(int samples) noexcept;
    // --- Live audio input --------------------------------------------------------------
    // An armed or monitoring track meters its input; a monitoring one also plays it, through the
    // track's own effects and fader like anything else on the track. A mono input feeds both sides.
    // The samples of this block's chunk (index them from 0) for input `index`: a hardware channel, or one side
    // of an internal tap (InternalInput.h), which is last block's audio when a recording asked for it.
    const float* inputChannel(int index, int offset) const noexcept {
        if (alien::isInternalInput(index)) {
            const int relative = index - alien::internalInputBase, which = relative / 2;
            return which < alien::internalTapCount && tapWanted[static_cast<std::size_t>(which)]
                ? taps[static_cast<std::size_t>(which)].view[static_cast<std::size_t>(relative % 2)].data() : nullptr;
        }
        return deviceInputs != nullptr && index >= 0 && index < deviceInputCount ? deviceInputs[index] + offset : nullptr;
    }
    // --- Internal audio inputs (ROADMAP 7.2) -----------------------------------------------
    // A track can record the master (Resampling), another track before or after its FX, or a group bus. The
    // mix writes each wanted tap into a ring as it goes; a recording reads it tapDelay samples late, which is
    // what lets the mix finish before anything is read, and compensates for that, and for the alignment
    // behind the tap, when it places the take (sourceLatencySamples). Only taps a recording is using are written.
    static constexpr int tapViewLength = alien::PluginRuntime::blockSize, tapDelay = alien::PluginRuntime::blockSize, tapRing = 2 * tapDelay;
    static_assert((tapRing & (tapRing - 1)) == 0, "the tap ring wraps with a mask");
    // One stereo ring and view per tap. The master's and the buses' exist from the start; a track's two
    // are reserved with its slot (prepareTracks), and a tap without them is never wanted.
    struct Tap {
        std::array<std::array<float, tapRing>, 2> ring{};
        std::array<std::array<float, tapViewLength>, 2> view{};
    };
    SlotStore<Tap, alien::internalTapCount> taps;
    std::array<bool, alien::internalTapCount> tapWanted{}, tapWasWanted{};   // audio thread
    std::uint64_t tapPosition{};   // audio thread: samples written to every ring so far
    void prepareTaps(int samples) noexcept;
    void tapStore(int tap, int i, float left, float right) noexcept {
        if (!tapWanted[static_cast<std::size_t>(tap)]) return;
        const auto at = static_cast<std::size_t>((tapPosition + static_cast<std::uint64_t>(i)) & (tapRing - 1));
        auto& ring = taps[static_cast<std::size_t>(tap)].ring;
        ring[0][at] = left;
        ring[1][at] = right;
    }
    void tapStoreBuffer(int tap, const juce::AudioBuffer<float>& buffer, int samples) noexcept {
        if (!tapWanted[static_cast<std::size_t>(tap)]) return;
        for (int i = 0; i < samples; ++i) tapStore(tap, i, buffer.getSample(0, i), buffer.getSample(1, i));
    }
public:
    // How many samples later than the timeline a recording from `input` arrives, which the take is placed back by:
    // a hardware input by the device's round trip, an internal source by its tap and the delay compensation before it.
    int sourceLatencySamples(int input) const noexcept {
        if (const auto source = alien::decodeInternalInput(input)) return tapDelay + plugins->tapLatency(*source);
        return deviceInputLatencySamples.load() + deviceLatencySamples.load();
    }
private:
    void addTrackInputs(int samples, int offset) noexcept;
    // A Song-view audio take: every armed track's sink receives the input of the samples whose song
    // position is being recorded (all of them, or only those inside the punch range). Those samples
    // are one run in the block, so each sink gets one append. The take ends by itself at the punch-out.
    // When the loop wraps it goes on as the next pass, and the frame and song position where each pass
    // begins are reported, so the passes become separate takes of the one file.
    void captureSongTake(int samples, int offset) noexcept;
    void endSongTake(int reason) noexcept;

    // --- Arrangement timeline --------------------------------------------------------
    // Each Session track and each rack lane plays at most one region at a time.
    // A lane remembers which region it started and the tick at which that changes
    // (the region ends, or the next one begins), so the per-sample cost is one
    // comparison per lane; looking regions up costs only at those moments.
    static constexpr int timelineFadeSamples = 64;     // about 1.5 ms: joining or leaving the middle of a waveform
    // A clip's envelope copied onto the audio thread: fixed size, so starting or editing a clip allocates nothing.
    struct ClipEnvelope {
        struct Point { std::int32_t tick; float value; };   // half a saved point: every track holds four envelopes
        std::array<Point, alien::timeline::maxEnvelopePoints> points{};
        std::size_t count{};
        std::int64_t loop{};
        void set(const std::vector<alien::timeline::EnvelopePoint>& source, std::int64_t repeat) noexcept {
            loop = repeat;
            count = std::min(source.size(), points.size());
            for (std::size_t i = 0; i < count; ++i) points[i] = {static_cast<std::int32_t>(source[i].tick), source[i].value};
        }
        double at(double tick, double fallback) const noexcept { return alien::timeline::envelopeValue(points.data(), count, alien::timeline::envelopeTick(tick, loop), fallback); }
    };
    struct TimelineLane {
        bool active{}, midi{};
        int source{-1};
        std::uint64_t clip{};          // placement clip on a track; region identity on a rack lane
        std::uint64_t rackClip{};      // stable rack source; source is only its resolved index cache
        std::int64_t start{}, end{}, offset{};
        double audioOffset{}, gain{1.0};
        std::int64_t fadeIn{}, fadeOut{}, crossfade{};
        alien::timeline::FadeCurve fadeInCurve{}, fadeOutCurve{}, crossfadeCurve{alien::timeline::FadeCurve::equalPower};
        bool loopSource{}, reversed{};
        const alien::SessionAudioClip* audio{};
        const alien::timeline::Region* liveWarp{}; // belongs to the current Song snapshot
        ClipEnvelope volume, pan;      // at content ticks: offset + (tick - start)
        ClipEnvelope velocity, cc;     // MIDI only: note velocity scale and a controller (format 124)
        int ccController{1};           // the controller `cc` drives (format 140)
        int liveFadeLeft{};
        double boundary{-1.0};         // sync when the playhead reaches this tick
        std::int64_t nextStep{};       // rack lanes: the next pattern step due, counted from the region's content start
        // Audio streamed from disk: the track waits for the stream to be buffered, and the next region's stream is asked for ahead of time.
        bool audioWaiting{};
        const alien::SessionAudioClip* nextAudio{};
        double nextAudioOffset{}, prefetchAt{-1.0};
        bool prefetched{};
        double lead{};                 // while waiting: how far ahead of the song (seconds) the stream was last asked to start
    };
    // The clip a crossfade leaves: it plays on past its region's end on the track's tail player,
    // fading out over [start, end) while the region that starts at `start` fades in.
    struct CrossfadeTail {
        bool active{}, waiting{};      // waiting: its stream was asked for and is not buffered yet
        double start{}, end{};
        double gain{1.0};
        const alien::SessionAudioClip* audio{};
        const alien::timeline::Region* liveWarp{}; // rebound on Song publication
        std::int64_t origin{};         // tick at which the clip's audioOffset plays
        std::int64_t offset{};         // the clip's content tick at `origin`, for its envelopes
        ClipEnvelope volume, pan;
        double audioOffset{};
        alien::timeline::FadeCurve curve{alien::timeline::FadeCurve::equalPower};   // the crossfade's shape (the incoming region's)
    };
    static double equalPowerOut(double x) noexcept { return std::cos(std::clamp(x, 0.0, 1.0) * 1.5707963267948966); }
    // The outgoing side of a crossfade `x` of the way through it: the incoming shape mirrored.
    static double fadeOutGain(alien::timeline::FadeCurve curve, double x) noexcept {
        return curve == alien::timeline::FadeCurve::equalPower ? equalPowerOut(x) : alien::timeline::fadeGain(curve, 1.0 - x);
    }
    // T1-04 D5, audio thread. The controller replaced the project and wants to free the audio it held. By now
    // this block has adopted the new Song snapshot, launches and drum pads, so the only pointers left into the
    // old audio are in what is playing: clip players and crossfade tails, timeline lanes, drum voices and the
    // rack player. They are stopped and cleared (a playing Song picks its lanes up again from the new snapshot),
    // every slot's drum pads are brought up to date, and the request is answered.
    void letGoOfReplacedAudio(std::uint64_t request) noexcept;
    // T1-04 D16, audio thread, only while the transport is stopped (so no Song or Session clip is playing): the
    // controller wants to free audio no edit can bring back. This block has adopted the current Song snapshot
    // and drum pads, so what could still point into it is a clip player or tail left from before the stop, a
    // Song lane, a sounding drum voice or a Channel Rack sample voice. Those are stopped and cleared; synth notes
    // played live are left alone.
    void letGoOfEditedAudio(std::uint64_t request) noexcept;
    void stopClipPlayers() noexcept;
    void endTail(std::size_t track, bool hard) noexcept;
    // The audio region that ends where `region` starts on its track, if a crossfade can continue it.
    const alien::timeline::Region* crossfadePartner(std::size_t track, const alien::timeline::Region& region) const noexcept;
    // Starts a crossfade's outgoing clip part-way through (the song started or jumped inside the crossfade).
    void startTail(std::size_t track, const alien::timeline::Region& region) noexcept;
    double tailFrame(const CrossfadeTail& tail, bool reversed, bool looped) const noexcept;
    // Whether the clip on `lane` crosses into `next`, which starts where it ends.
    bool crossesInto(const TimelineLane& lane, const alien::timeline::Region& next) const noexcept;
    // The voice just handed to the tail player plays on as the outgoing side of `next`'s crossfade.
    void continueAsTail(std::size_t track, const TimelineLane& from, const alien::timeline::Region& next) noexcept;
    // Where the engine has nothing to play: clears the lane, keeping a crossfade into an ARA-rendered `next` (or null).
    void fadeIntoRendered(std::size_t track, const alien::timeline::Region* next) noexcept;
    // A crossfade ends where its outgoing side is silent; a streamed one that was not ready starts once it is.
    void advanceTail(std::size_t track, double at) noexcept;
    static constexpr double timelinePrefetchSeconds = 0.25;   // how long before a streamed region starts its audio is requested
    static constexpr double timelineLaunchWindow = 1024.0;    // a buffered stream may start this many frames after the point it was asked for
    static constexpr double timelineCatchUpSeconds = 0.1, timelineMaxCatchUpSeconds = 1.6;
    // The region on `row` that covers the playhead, and the tick at which "what plays on this row" next changes.
    // `upcoming`, if given, is the first region on the row that starts after the playhead.
    const alien::timeline::Region* regionNow(int row, double& boundary, const alien::timeline::Region** upcoming = nullptr) const noexcept;
    // T2-05: takes an audio loop capture the controller has stored, and ends one whose transport stopped, whose view
    // changed or that the controller cancelled.
    void adoptSessionLoop() noexcept;
    // T2-05: one sample of an audio loop recording: it begins on a launch boundary, writes the track's input (after the
    // latency) until the loop is full, and on the boundary where the loop ends starts playing the clip as a loop.
    void recordSessionLoop(int i, int offset) noexcept;
    // T2-05 overdub: ends the capture. One that did not finish puts the source loop back where the copy was playing.
    void endSessionOverdub(bool finished) noexcept;
    // T2-05 overdub: one sample. On the launch boundary the copy takes the source's place; from then on the input is
    // added to it at the frame heard when it was played (the device latency earlier), for one pass of the loop.
    void overdubSessionLoop(int i, int offset) noexcept;
    // Stops everything a track is playing for the timeline. A hard cut also silences
    // the voices' release tails, as when the playhead jumps somewhere else.
    void clearTrack(std::size_t track, bool hard, bool keepTail = false, bool keepQueued = false) noexcept;
    // A track slot leaving use (T1-04 C), in the last block it is processed: its notes end, its clips and rack
    // occurrence stop, and its voices are cut.
    void releaseTrackSlot(std::size_t track) noexcept;
    void startTrackRegion(std::size_t track, const alien::timeline::Region& region) noexcept;
    // Makes the track play what the timeline says belongs at the playhead, changing
    // only what differs from what it is already playing.
    void syncTrack(std::size_t track) noexcept;
    // Remembers the next region on a track if its audio streams from disk, so that audio can be requested a moment early.
    void noteUpcoming(TimelineLane& lane, std::size_t track, const alien::timeline::Region* next) noexcept;
    void prefetchNext(std::size_t track) noexcept;
    // A streamed region whose audio was not buffered when it began. Once the stream is ready the audio starts where
    // the song has got to, so it stays in time. If the song has moved on too far for what was buffered, the stream is
    // asked again for a point just ahead of the song and starts when the song gets there.
    void launchWaiting(std::size_t track) noexcept;
    void syncTrackNow(std::size_t track, const alien::timeline::Region*& upcoming) noexcept;
    // Whether `region` places its content where the lane already has it: the same origin, however much of it is shown.
    bool sameOrigin(const TimelineLane& lane, const alien::timeline::Region& region, bool audio) const noexcept;
    double rackStepTick(std::int64_t n) const noexcept;
    void syncRackLane(int index) noexcept;
    void fireRackSteps(int sample) noexcept;
    // Puts the playhead at `tick` and makes every lane catch up there on the next
    // sample. `hard` (the user jumped) silences what was sounding; a loop wrap
    // lets release tails ring.
    void loadAtPlayPosition(double tick) noexcept;
    void seekTimeline(double tick, bool hard, bool keepQueued = false) noexcept;
    // The timeline changed while the song plays: every lane looks again.
    void resyncTimeline() noexcept;
    // One sample of the song: wraps at the loop, brings every lane up to date when
    // the playhead reaches one of its boundaries, and advances. False at the end.
    bool timelineSample(int sample) noexcept;
    // The playhead passed a tempo change during the last sample. The part of that sample after the
    // change runs at the new tempo and a new segment starts there, so the position stays exact and
    // does not depend on the block size. MIDI clips finish their current sixteenth at the new tempo.
    void crossTempoChange(double previous) noexcept;
    // The song's tempo map: the snapshot's tempo changes after the live project tempo.
    alien::timeline::TempoMap songTempo() const noexcept {
        return {song->timeline.tempoChanges, static_cast<double>(bpm.load())};
    }
    double rateForTempo(double tempo) const noexcept {
        return sampleRate > 0.0 ? tempo * static_cast<double>(alien::timeline::ticksPerBeat) / (sampleRate * 60.0) : 0.0;
    }
    bool followsSongTempoMap() const noexcept {
        const auto source = syncSource.load(std::memory_order_relaxed);
        return source == alien::SyncSource::internal || source == alien::SyncSource::mtc;
    }
    double songRate(double tick) const noexcept {
        return rateForTempo(followsSongTempoMap()
            ? songTempo().tempoAt(tick) : static_cast<double>(bpm.load()));
    }
    // The tempo the click and count-in run at: the song's where the playhead is in the Song view, else the project's.
    double clockTempo(int mode) const noexcept {
        return mode == 2 && followsSongTempoMap()
            ? songTempo().tempoAt(timelineTick) : static_cast<double>(bpm.load());
    }
    void setTimelineTick(double tick) noexcept;
    void stopMidiDrums() noexcept;
    // --- Recording --------------------------------------------------------------
    // Where the clip on `track` is right now, moved earlier by the output delay
    // plus the user's offset, as a loop pass and a tick inside the loop.
    alien::RecordPosition recordPositionNow(std::size_t track) const noexcept;
    bool validRecordingTarget(int track, int scene) const noexcept;
    void pushRecordEvent(alien::RecordEventKind kind, int note, float velocity, int channel = 0,
                         const alien::RecordEvent* expression = nullptr, int track = -1) noexcept;
    // MIDI-08 part 2: while a MIDI take records with live MPE on, each channel's bend, pressure and slide, sent to the
    // recorder at most once a block for each channel that changed (so a busy controller cannot flood the ring).
    void noteExpressionChange(int channel, int controller, int value) noexcept;
    void flushExpressionChanges() noexcept;
    // Only notes played while the chosen clip is the one actually looping on its
    // track are captured, so they always line up with that clip.
    void captureNote(int note, float velocity, int channel = 0) noexcept;
    // A Song MIDI take: a note on one of the tracks that record notes.
    void captureSongNote(int track, int note, float velocity, int channel) noexcept;
    void endRecording() noexcept;
    void resetRecordingForDeviceChange() noexcept;
    void beginRecording() noexcept;
    void handleRecording() noexcept;
    void consumeExternalSync(double nowMs) noexcept;
    void followLinkSession() noexcept;
    // Loop recording (T2-05): once the clip is looping, note the first pass that starts at its loop's start (the one
    // now, if the clip has only just begun), and end the take when `passes` passes have played.
    void loopRecordingPass() noexcept;
    int samplesUntilCountInEnds() const noexcept;
    // While a take is in progress the played notes go to the chosen track's own
    // instrument and mixer, so you hear what the recording will sound like.
    void updateMonitorRoute() noexcept;
    void releaseMonitor(std::size_t track) noexcept;
    // The note source piano-roll previews play as, apart from the keyboard (64) and MIDI input (65-80), so letting
    // go of a preview never releases a note someone is holding on a keyboard.
    static constexpr int auditionSource = 81;
    void releaseAuditions(std::size_t track) noexcept;
    void routeToTrack(std::size_t track, int note, float velocity, int source) noexcept;
    // Plays a note on a track's instrument and sends it to the track's MIDI output (when it has one).
    void dispatchTrackNote(std::size_t track, int note, float velocity, bool on, int source, int pluginChannel) noexcept;
    // Computer-keyboard and mouse piano notes.
    void captureLive(int note, float velocity, int source) noexcept;
    // INTEL-01: the pitch classes Play in key snaps to now (0: play notes as they are).
    std::uint16_t liveKeyMask() const noexcept;
    void keyboardNote(int note, float velocity) noexcept;
    // INTEL-01 arpeggiator: true when it took the live note. While it is on it holds every press (nothing sounds until
    // its grid line); a release of a key it holds is its own business. A key pressed before it was turned on is not
    // its, so that key's release still plays.
    bool arpeggiate(int note, float velocity, int source) noexcept;
    void playKeyboardNote(int note, float velocity) noexcept;

    void sendMidi(int note, float velocity, int channel) noexcept;
    void playMidiNote(int note, float velocity, int channel) noexcept;
    void playMidiInputNote(int note, float velocity, int channel, std::uint8_t source) noexcept;
    void sendMidiControl(int channel,int controller,int value) noexcept;
    void resetMidiControllers() noexcept;
    void resetMidiInput() noexcept;   // the pipe's reset, and every mapped pad and button released
    void liveRackNote(int note, float velocity, int channel) noexcept;
    void sendExternalTrackNote(std::size_t track, int note, float velocity, bool on, int sampleOffset, int channelOverride = 0) noexcept;
    // What an External Instrument sees of a track's MIDI output (HardwareIO::midi).
    static alien::HardwareIO::MidiPort::State hardwareMidiState(void* context, int track) noexcept;
    static void hardwareMidiNote(void* context, int track, int note, float velocity, bool on, int sampleOffset) noexcept;
    void sendExternalTrackControl(std::size_t track, int controller, int value, int sampleOffset,
                                  int channelOverride = 0) noexcept;
    void routeLiveChannelVoice(int status, int data1, int data2, std::uint8_t source) noexcept;
    void captureSongControl(int channel, int controller, int value, std::uint8_t source) noexcept;   // channel 1..16
    // Where a track's clip sends its notes. MIDI-08 part 2: a note recorded with MPE expression comes with an
    // expression voice and plays on a synth channel of its own (see PianoRollScheduler).
    // PARITY-18: a MIDI clip's velocity envelope scales note-ons (note-offs keep their velocity).
    struct PatternSend {
        ToneEngine* engine; std::size_t track;
        float scaled(float velocity, bool on) const noexcept { return engine->clipVelocityScale(track, velocity, on); }
        void operator()(int n, float v, bool on) const noexcept { engine->sendFollowedPattern(track, n, scaled(v, on), on); }
        void operator()(alien::ClipControl control) const noexcept { engine->sendPatternControl(track, control); }
        void group(const alien::PianoRollNote& note, float velocity, bool on) const noexcept {
            engine->sendFollowedGroup(track, note, scaled(velocity, on), on);
        }
        void keySwitch(const alien::PianoRollNote& note, bool on) const noexcept { engine->sendKeySwitch(track, note, on); }
        void slide(const alien::PianoRollNote& note, float velocity, int samples) const noexcept {
            auto moved = note;
            moved.pitch = engine->followedPitch(track, note.pitch);
            engine->slidePattern(track, moved, scaled(velocity, true), samples);
        }
        void operator()(int n, float v, bool on, int voice, alien::NoteExpression::Value x) const noexcept {
            const int pitch = on ? engine->followPress(track, 0, n) : engine->followRelease(track, 0, n).pitch;
            engine->sendExpressivePattern(track, pitch, scaled(v, on), on, voice, x);
        }
    };
    float clipVelocityScale(std::size_t track, float velocity, bool on) const noexcept;
    // REQ-41: a following track's clip notes move with the chord track (ChordFollow.h). Audio thread.
    int followedPitch(std::size_t track, int pitch) const noexcept;
    int followPress(std::size_t track, int channel, int written) noexcept;
    alien::chord_follow::Sounding::Release followRelease(std::size_t track, int channel, int written) noexcept;
    void sendFollowedPattern(std::size_t track, int note, float velocity, bool on) noexcept;
    void sendFollowedGroup(std::size_t track, const alien::PianoRollNote& note, float velocity, bool on) noexcept;
    std::vector<alien::chord_follow::Sounding> followSounding = std::vector<alien::chord_follow::Sounding>(alien::maxSessionTracks);
    void applyMidiClipCc(std::size_t track, double contentTick) noexcept;
    // MIDI-08 part 3: a plug-in instrument gets an expressive clip note MPE-style, on a MIDI channel of its own
    // (pluginExpressionChannel + voice, 3..16; the clip's other notes stay on channel 2), with a 48-semitone bend
    // range and its bend, pressure and slide (CC 74) sent before the note and, once a block, whenever they change.
    void sendPluginExpression(std::size_t track, int voice, alien::NoteExpression::Value value, bool force) noexcept;
    void sendExpressivePattern(std::size_t track, int note, float velocity, bool on, int voice,
                               alien::NoteExpression::Value value) noexcept;
    // Once a block: each note playing with its expression takes its value at the playhead.
    void updatePatternExpression(std::size_t track) noexcept;
    void sendPattern(std::size_t track, int note, float velocity, bool on) noexcept;
    // A clip's controller lane: to the track's instrument and its hardware MIDI output, on the clip's channels.
    void sendPatternControl(std::size_t track, alien::ClipControl control) noexcept;
    void sendGroupedPattern(std::size_t track, const alien::PianoRollNote& note, float velocity, bool on) noexcept;
    // REQ-10: to a plug-in instrument and the MIDI output only; the built-in instruments would play it as a note.
    void sendKeySwitch(std::size_t track, const alien::PianoRollNote& note, bool on) noexcept;
    void slidePattern(std::size_t track, const alien::PianoRollNote& note, float velocity, int samples) noexcept;
    // PARITY-09: a clip note after the track's MIDI FX chain (sendPattern is what the clip plays into the chain).
    void sendPatternDirect(std::size_t track, int note, float velocity, bool on) noexcept;
    // Ends every note a track's chain is sounding and starts its devices fresh (a stop, a hard cut, a slot leaving use).
    void flushMidiFx(std::size_t track) noexcept;
    // A note played live into a track: through the track's MIDI FX chain when it has one running, else straight to
    // the instrument. A note-off follows the way its note-on went, so switching a chain on or off with a key held
    // never strands the note. Notes that come out of a chain play as the track's own (like its clip notes).
    void liveTrackNote(std::size_t track, int note, float velocity, bool on, int source, int pluginChannel) noexcept;
    std::array<std::array<bool, 128>, sessionTracks> liveDirect{};
    void allSoundOff(bool stopRack = true) noexcept;
    void discardPendingNotes() noexcept;
    void resetTransport() noexcept;
    // Immutable snapshot owned by arrangementMailbox; only the audio thread moves it.
    const alien::ArrangementPlayback* song = arrangementMailbox.current();
    static constexpr double tickEpsilon = 1.0e-7;   // slack for comparing the playhead with whole-tick boundaries
    double timelineStopAt = std::numeric_limits<double>::max();
    double timelineTick{}, timelineStart{}, transportBeat{};   // the playhead, and where the next play begins (ticks)
    double timelineSegmentBase{}, timelineRate{};
    double timelineNextTempo{std::numeric_limits<double>::infinity()};   // the next tempo change after the playhead              // playhead = base + samples * rate since the last jump or tempo change
    std::int64_t timelineSegmentSamples{};
    bool loopArmed{};   // the playhead is before the loop's end, so reaching it wraps (starting past it plays on)
    FixedHeapArray<TimelineLane, sessionTracks> trackLanes;   // on the heap, like the tails: each lane holds its envelopes
    // WARP-04: the stretchers of Live Stretch regions, a lane and a crossfade-tail one per track row. Each is large, so the
    // message thread makes it (reserveLiveStretch, when a snapshot that needs one is published) and the audio thread only
    // uses it; a row without one plays silence for its stretch regions.
    // PARITY-16: one per flavour (Tones, Beats, Texture, Complex), since a row's regions may use different ones.
    static constexpr std::size_t stretchFlavours = 4;
    std::array<std::array<std::atomic<alien::LiveStretcher*>, sessionTracks>, stretchFlavours> laneStretch{}, tailStretch{};
    alien::StreamWindowService streamWindows;   // keeps the disk windows of streamed live-warped regions filled
    // Message thread: the windows of the last published song, so an edit goes on with the one a region already has.
    struct OpenWindow { std::uint32_t region{}; std::weak_ptr<const alien::DiskAudioFile> file; std::weak_ptr<alien::StreamWindow> window;
                        alien::timeline::Region placed{}; alien::SessionAudioClip clip{}; };
    std::vector<OpenWindow> openWindows;
    std::int64_t askedForTick{};   // message thread: where the Song was last asked to go, so where Play starts
    static void holdAt(alien::StreamWindow& window, const OpenWindow& open, alien::StreamWindow::Held which, std::int64_t tick);
    static std::size_t stretchFlavourOf(alien::timeline::WarpMode mode) noexcept {
        return mode == alien::timeline::WarpMode::beats ? 1 : mode == alien::timeline::WarpMode::texture ? 2 : mode == alien::timeline::WarpMode::complex ? 3 : 0;
    }
    std::vector<std::unique_ptr<alien::LiveStretcher>> stretchStore;   // message thread; kept until the engine goes
    void reserveLiveStretch(const alien::ArrangementPlayback& snapshot);
    std::array<float, 2> liveSample(std::size_t track, bool tail, const alien::SessionAudioClip& clip,
                                    const alien::timeline::Region& region, double tick) noexcept;
    void resetLiveStretch(std::size_t track, bool tail) noexcept;
    FixedHeapArray<TimelineLane, alien::timeline::rackLanes> rackLaneState;
    // At most a reset and four catch-up hits per lane per sample (fireRackSteps' guard).
    FixedHeapArray<alien::rack::RackPlayer::TimelineHit, alien::PluginRuntime::blockSize * alien::timeline::rackLanes * 5> rackHits;
    std::array<std::uint64_t, alien::timeline::rackLanes> rackInstanceRegion{}, rackInstanceSource{};
    std::array<std::int64_t, alien::timeline::rackLanes> rackInstanceOrigin{};
    std::array<bool, alien::timeline::rackLanes> rackLaneReset{};
    int rackHitCount{};
    std::array<alien::rack::RackPlayer::LaunchTick, alien::PluginRuntime::blockSize> rackLaunchTicks{};
    int rackLaunchTickCount{}, rackSceneSample{-1};
    std::int64_t sessionRackGrid{};
    RackSources rackTrackRequests = alien::rack::RackPlayer::noRequests(), rackTrackSceneDue = alien::rack::RackPlayer::noRequests();
    RackSources synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
    std::uint64_t synchronizedRackSource{alien::rack::RackPlayer::noLaunchRequest};
    std::uint64_t rackSceneDue{alien::rack::RackPlayer::noLaunchRequest}, rackRequestInBlock{alien::rack::RackPlayer::noLaunchRequest};
    std::array<juce::AudioBuffer<float>, sessionTracks> clipBuffers;
    // T1-07, audio thread only: the left and right gain a MIDI clip's envelopes last left each track's instrument at,
    // and the start of the region that set it (a new region takes its level at once, without a ramp).
    struct MidiEnvelopeGain { float left{1.0f}, right{1.0f}; std::int64_t from{-1}; };
    std::array<MidiEnvelopeGain, sessionTracks> midiEnvelopeGains{};
    // PARITY-18: the last value and controller sent from a MIDI clip's cc envelope (-1 = nothing yet this region).
    std::array<int, sessionTracks> midiClipCcLast{};
    std::array<int, sessionTracks> midiClipCcNumber{};
    void restoreMidiClipCc(std::size_t track) noexcept;
    // Drum pads with an output of their own add to their track's buffer here, and pads with sends add to the returns' (ROADMAP 6.2).
    // A buffer is zero between blocks: the block that used it clears it after adding it in.
    std::array<juce::AudioBuffer<float>, sessionTracks> padRouteBuffers;
    std::array<juce::AudioBuffer<float>, static_cast<std::size_t>(alien::maxReturns)> padSendBuffers;
    std::array<bool, sessionTracks> padRouteUsed{};
    alien::DrumExtras drumExtras;   // the pads' sends and outputs for the sample being rendered
    std::array<bool, static_cast<std::size_t>(alien::maxReturns)> padSendUsed{};
    alien::SynthEngine synth; // Live keyboard and legacy step sequencer.
    SlotStore<alien::SynthEngine, sessionTracks> trackSynths;   // reserved with a slot (LIVE-04)
    SlotStore<alien::TrackMixer, sessionTracks> trackMixers;   // reserved with a slot (LIVE-04): each holds a delay line
    std::array<alien::TrackMixer, alien::maxReturns> returnMixers{};
    std::array<alien::TrackMixer, alien::maxBuses> busMixers{};
    std::array<int, sessionTracks> trackOutputs{};   // this block: -1 the master, else the bus
    alien::SoloState soloState;
    // Each track's send to each return: its glided level, and (for this block) whether it is taken before the fader.
    FixedHeapArray<std::array<alien::SendRamp, alien::maxReturns>, sessionTracks> sendRamps;
    std::array<std::array<bool, alien::maxReturns>, sessionTracks> sendPre{};
    std::array<bool, alien::maxReturns> returnActive{};   // this block: which returns exist
    float masterRamp{1.0f}, masterRampCoefficient{1.0f};
    float altRamp{0.0f};       // how much of the monitor is on the second speakers, glided the same way
    float monitorRamp{1.0f};   // Control Room Dim/Mute level, glided as the master fader is
    // PARITY-33 part 5: this block's Song tick (or -1 when the Song is not playing) and the Song's mixer lanes, so the master's,
    // the returns' and the buses' volume and pan can follow a lane once per block (their own smoothing glides between blocks).
    double mixAutomationTick{-1.0};
    alien::PluginRuntime::StageLatency mixStages{};
    const std::vector<alien::automation::MixLane>* mixAutomationLanes{nullptr};
    void applyChannelAutomation(double tick) noexcept;
    // The song tick each recent sample was rendered at (-1 outside the playing Song), so what is heard late reads
    // the automation of its own moment, through a loop wrap or a tempo change. Longer waits work back by tempo.
    static constexpr std::size_t tickHistorySize = std::size_t{1} << 17;
    std::vector<double> tickHistory = std::vector<double>(tickHistorySize, -1.0);
    std::uint64_t tickClock{};   // the history position of this block's first sample
    double automationTickAt(int sample, int lag, const alien::timeline::TempoMap& tempo) const noexcept;
    // A strip's mute as its mute lane has it, or `manual` with no lane playing.
    bool mixMuted(alien::automation::MixStage stage, int index, bool manual) const noexcept {
        return mixAutomated(stage, index, alien::automation::Parameter::mute, manual ? 1.0f : 0.0f) >= 0.5f;
    }
    float mixAutomated(alien::automation::MixStage stage, int index, alien::automation::Parameter parameter, float manual) const noexcept {
        if (mixAutomationTick < 0.0 || mixAutomationLanes == nullptr) return manual;
        if ((mixWriting.load(std::memory_order_relaxed) >> static_cast<unsigned>(alien::automation::mixSlot(stage, index, parameter))) & 1u) return manual;
        for (const auto& lane : *mixAutomationLanes)
            if (lane.stage == stage && lane.index == index && lane.parameter == parameter && lane.enabled && !lane.points.empty())
                return std::clamp(lane.valueAt(mixAutomationTick, manual), alien::automation::mixMinimum(parameter), alien::automation::mixMaximum(stage, parameter));
        return manual;
    }
    SlotStore<alien::DrumSampler, sessionTracks> drumSamplers;   // reserved with a slot (LIVE-04)
    std::array<int, sessionTracks> instrumentModes{};
    int currentLiveDrumTrack{-1};
    int currentLiveRackChannel{-1};   // audio thread: liveRackChannel as applied
    alien::MetronomeClick click;
    std::unique_ptr<alien::music::LiveKeyLock> liveKeyLock = std::make_unique<alien::music::LiveKeyLock>();   // heap: 2 KB
    // MIDI-07 Note repeat: the held live notes, and the beat clock their repeats follow.
    static constexpr int keyboardRepeatSource = 100;
    std::unique_ptr<alien::music::LiveChords> liveChords = std::make_unique<alien::music::LiveChords>();
    // True when the chord player took this note-on or note-off, so it is not to be played as it is.
    bool takeChordNote(int note, float velocity, int route, int source, bool pad) noexcept;
    void emitChordNote(int note, float velocity, int route, int source) noexcept;
    alien::music::LiveChordSettings chordSettings() const noexcept;
    void playKeyboardInput(int note, float velocity) noexcept;
    void routeMidiInputNote(int note, float velocity, int channel, std::uint8_t source) noexcept;
    alien::NoteRepeat noteRepeat;
    alien::Arpeggiator arpeggiator;   // INTEL-01
    double repeatBlockBeat{}, repeatFreeBeat{};
    std::array<bool, sessionTracks> audioLegatoPending{};   // 7.4: the queued Session audio clip carries on in phase
    std::array<bool, sessionTracks> audioLoopPending{};   // T2-05: the queued Session audio clip loops
    std::array<int, sessionTracks> recordedLoopScene{};   // T2-05: the scene of a just-recorded loop playing on the track, or -1
    alien::SessionLoopCapture* loopTake{};               // T2-05: the audio loop being recorded (audio thread)
    std::array<float, alien::PluginRuntime::blockSize> clickBuffer{};
    std::array<double, alien::PluginRuntime::blockSize> automationTicks{};
    std::array<std::array<float, 2>, alien::PluginRuntime::maxRackChannels> rackPluginGains{};   // each rack plugin's last gains
    std::int64_t lastClickBeat{-1};
    double countInBeats{}, countInTotalBeats{};                 // in quarter notes
    double countInBeatQuarters{1.0}; int countInNumerator{4};    // the count-in's beat and bar
    alien::timeline::MeterMap::Bar clickBar{}; bool clickBarKnown{};   // the bar the song's click is in
    double songTakeLastTick{-1.0};   // song position of the last sample a Song-view take looked at
    int songMidiPass{};          // REQ-01, audio thread: loop passes of a Song MIDI take
    double songMidiLastTick{};
    bool songNotesBeforePunchOut{};   // punch on a take of notes alone: the punch-out has not been heard yet
    int monitorTrack{-1}; // track whose instrument plays live input during a take, or -1
    alien::StepClock clock;
    struct RackBuses {
        std::array<std::array<float, alien::PluginRuntime::blockSize>, alien::rack::RackPlayer::busCount> left{}, right{};
    };
    std::unique_ptr<RackBuses> rackBuses = std::make_unique<RackBuses>();
    alien::rack::RackPlayer rackPlayer{rackMailbox.current()->channelCount};   // the default project's channels
    const alien::rack::Snapshot* rackSnapshot = rackMailbox.current();
    alien::DiskAudioStreamService diskStreams;
    SlotStore<alien::midifx::Chain, sessionTracks> midiFx;   // reserved with a slot, like rolls
    // Whether an expressive clip note's voice began without the chain, so its end goes the same way. (A chain that is
    // switched on or off while the note sounds then cannot leave it hanging.)
    std::array<std::array<bool, alien::PianoRollScheduler::expressionVoices>, sessionTracks> expressiveDirect{};
    SlotStore<alien::PianoRollScheduler, sessionTracks> rolls;   // reserved with a slot; the callback reads slots below boundSlots
    FixedHeapArray<alien::SessionAudioPlayer, sessionTracks> audioPlayers;
    FixedHeapArray<alien::SessionAudioPlayer, sessionTracks> tailPlayers;   // a crossfade's outgoing clip
    FixedHeapArray<CrossfadeTail, sessionTracks> tails;   // on the heap: tests keep whole engines on the stack
    const float* const* deviceInputs{};   // this callback's enabled input channels, in order (null offline)
    int deviceInputCount{};
    std::array<bool, sessionTracks> audioClipMode{};
    double sampleRate{44100.0};
    std::array<float, alien::maxMacroFollowers> followerLevels{};   // audio thread only: each envelope follower's smoothed level
    std::array<alien::NoteGate, alien::maxSessionTracks> noteGates{};   // audio thread only: each Session track's keys down (REQ-29)
    std::array<alien::MacroEnvelope::State, alien::maxMacroEnvelopes> envelopeStates{};
    std::array<float, alien::maxMacroEnvelopes> envelopeLevels{};
    std::array<float, alien::maxSessionTracks + alien::maxReturns + 1> lastTrackPeaks{};   // each Session track's, then each return's, then the master's peak in the block before (follower sources)
    double lfoSeconds{}, lfoBeats{};   // audio thread only: how long the macro LFOs have been running (PARITY-34)
public:
    // The millisecond clock for live arrival times and MIDI output timestamps. Tests replace it.
    double (*clockMs)() noexcept = [] () noexcept { return juce::Time::getMillisecondCounterHiRes(); };
private:
    // Live timing, audio thread only. callbackStartMs is the clock when the device callback began. liveAgeSamples is
    // how long before the current slice's start the live event being handled arrived; 0 for everything else.
    double callbackStartMs{}, liveAgeSamples{};
    int callbackSamples{};
    void setLiveArrival(double arrivalMs, int sliceOffset) noexcept;
    double captureClock{}, captureBlockStart{};   // audio thread only; see capturedNotes
    bool wasPlaying{}, midiClockContinuePending{};
    double linkSeekTick{-1.0};   // PARITY-19: audio thread only; a Link phase correction for this block
    int wasMode{};
    bool synchronizedScenePending{};
    alien::TrackMask synchronizedSceneTracksQueued;   // a bit per track slot
    std::size_t tracksInUse{}, blockTracks{};   // audio thread: renderBlock (no slot is in use before the first block)
    // Slots whose per-track objects exist: note paths may touch any slot below this.
    std::size_t readySlots() const noexcept { return reservedSlots.load(std::memory_order_acquire); }
    // This block's controls per track, filled in renderBlock: a member, as the whole limit is too big for the stack.
    FixedHeapArray<alien::TrackSettings, sessionTracks> blockSettings;
    std::atomic<std::size_t> reservedSlots{};   // control thread: slots whose voices and note state exist (setActiveTracks)
    std::size_t boundSlots{};                   // audio thread: slots adopted (players bound, note state readable)
    std::uint64_t releaseAnswered{};            // audio thread: the last audioReleaseRequest answered
    std::uint64_t editedAnswered{};             // audio thread: the last editedAudioRequest answered (D16)
    int synchronizedSceneQuantizationSteps{16};
    int activeStepPitch{-1};
};

