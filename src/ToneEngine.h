#pragma once
#include "NoteRepeat.h"
#include "Arpeggiator.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "SynthEngine.h"
#include "NoteQueue.h"
#include "FactoryPresetPreview.h"
#include "SamplePreview.h"
#include "LiveLoudness.h"
#include "MasterCompare.h"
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
#include "MidiControllerMappings.h"
#include "SessionAudioClip.h"
#include "TrackMixer.h"
#include "SessionProject.h"
#include "DrumSampler.h"
#include "Arrangement.h"
#include "AudioCapture.h"
#include "PluginRuntime.h"
#include "StemCapture.h"
#include "MidiRecording.h"
#include "MidiCapture.h"
#include "SongRecording.h"
#include "RackEngine.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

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
    static constexpr float audioClipLevel = 0.5f;
    std::array<std::atomic<bool>, 16> steps{};
    std::array<std::atomic<int>, 16> stepPitches{};
    std::array<std::atomic<int>, 16> stepVelocities{};
    std::atomic<bool> playing{false};
    std::atomic<bool> arrangementPreparing{false}; // background warp cache is not ready
    std::atomic<int> bpm{120}, currentStep{-1}, preset{0};
    alien::SoundControls liveSound;   // the live synth's drum and string settings (INST-06, INST-05)
    // MIDI-09: the project tuning every built-in synth (live keyboard, Session tracks, rack channels) plays.
    alien::TuningTable tuning;
    std::array<alien::TrackControls, sessionTracks> tracks;
    std::array<alien::ReturnControls, alien::maxReturns> returns;   // return slots; `active` says which exist
    std::array<alien::BusControls, alien::maxBuses> buses;   // group buses; `active` says which exist
    std::unique_ptr<alien::StemCapture> stemCapture; // Idle offline engine only; never set on live engine.
    alien::MasterControls masterControls;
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
    std::array<alien::DrumKitControls, sessionTracks> drumKits;
    std::array<NoteQueue, sessionTracks> drumAuditions;
    std::atomic<int> liveDrumTrack{-1};
    // A Channel Rack channel whose plugin instrument plays the live MIDI (T1-09), or -1. A track in liveDrumTrack,
    // and an armed track while recording, take precedence.
    std::atomic<int> liveRackChannel{-1};
    alien::ArrangementMailbox arrangementMailbox;
    // The arrangement timeline. The GUI asks for a position with timelineSeek (the
    // song starts there when playback starts, or jumps there if it is playing) and
    // reads where the song is from timelinePosition. Both count ticks (960 to a
    // quarter note); -1 means "no request" and "not playing".
    std::atomic<std::int64_t> timelineSeek{-1}, timelinePosition{-1};
    // Export only: a tick before the end of the song where playback stops (-1: the song's end).
    std::atomic<std::int64_t> timelineEnd{-1};
    NoteQueue notes;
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
    std::array<alien::MidiOutputPipe, sessionTracks> midiOutputs;
    alien::MidiControllerMappings controllerMappings;
    alien::MidiControllerActionQueue controllerActions;
    MailboxSlots<alien::PianoRollMailbox, sessionTracks> pianoRollNotes;      // created as slots are used (T1-04 D3)
    MailboxSlots<alien::SessionClipMailbox, sessionTracks> pianoRollLaunches;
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
    bool prepareTracks(int tracks) noexcept {
        const auto count = static_cast<std::size_t>(std::clamp(tracks, 1, static_cast<int>(sessionTracks)));
        try {
            for (auto t = reservedSlots.load(std::memory_order_acquire); t < count; ++t) {
                diskStreams.reserve(t * 2); diskStreams.reserve(t * 2 + 1);
                diskStreams.reserve(sessionTracks * 2 + t * 2); diskStreams.reserve(sessionTracks * 2 + t * 2 + 1);
                pianoRollNotes.reserve(t); pianoRollLaunches.reserve(t); rolls.reserve(t);
                reservedSlots.store(t + 1, std::memory_order_release);
            }
        } catch (const std::exception&) {
            return false;
        }
        return true;
    }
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
    bool setActiveTracks(int tracks) {
        const int clamped = std::clamp(tracks, 1, static_cast<int>(sessionTracks));
        const bool ready = prepareTracks(clamped);
        activeTracks.store(ready ? clamped : preparedTracks());
        return ready;
    }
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
    // INTEL-01 Play in key: live notes (MIDI input and the typing keyboard) are snapped to the project scale, or to the
    // Song chord at the playhead, before they are played or recorded. liveScaleMask is the project scale's pitch
    // classes, set by the message thread when the scale changes.
    std::atomic<int> liveKeyMode{static_cast<int>(alien::music::KeyLock::off)};
    std::atomic<std::uint16_t> liveScaleMask{alien::music::allClasses};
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

    ToneEngine() {
        setActiveTracks(activeTracks.load());   // stream voices for the default project's tracks
        for (auto& pitch : stepPitches) pitch.store(57, std::memory_order_relaxed);
        for (auto& velocity : stepVelocities) velocity.store(102, std::memory_order_relaxed);
        for (std::size_t t = 0; t < sessionTracks; ++t) {
            requestedTrackRackClip[t].store(alien::rack::RackPlayer::noLaunchRequest);
            sceneTrackRackClip[t].store(alien::rack::RackPlayer::noLaunchRequest);
            queuedTrackRackClip[t].store(alien::rack::RackPlayer::noLaunchRequest);
            sessionTrackPositions[t].store(-1000, std::memory_order_relaxed);
            requestedPianoRollClip[t].store(-1, std::memory_order_relaxed);
            activePianoRollClip[t].store(-1, std::memory_order_relaxed);
            recordedLoopScene[t] = -1;
        }
        // Like a new project: returns A-D.
        for (int r = 0; r < alien::defaultReturns; ++r) returns[static_cast<std::size_t>(r)].active.store(true, std::memory_order_relaxed);
        synth.setTuning(&tuning);
        for (auto& voice : trackSynths) voice.setTuning(&tuning);
        rackPlayer.setTuning(&tuning);
    }

    const alien::DiskAudioFile* retainDiskAudioSource(std::shared_ptr<const alien::DiskAudioFile> source) {
        return diskStreams.retain(std::move(source));
    }
    // For a render's own engine, before it plays anything: disk-streamed clips are then read on the
    // rendering thread, so the same project always renders to the same samples.
    void renderStreamsDeterministically() noexcept { diskStreams.setDeterministic(); }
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

    void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
        prepare(device->getCurrentSampleRate());
        deviceLatencySamples.store(std::max(0, device->getOutputLatencyInSamples()));
        deviceInputLatencySamples.store(std::max(0, device->getInputLatencyInSamples()));
    }
    // Shared by device startup and offline callback regression tests.
    void prepare(double rate) {
        // A device restart may arrive while a take is active or still pending.
        // Complete/refuse it before resetting transport state so the controller
        // cannot remain attached to a take the audio thread has forgotten.
        resetRecordingForDeviceChange();
        sampleRate = std::isfinite(rate) && rate > 0 ? rate : 44100.0;
        plugins->prepare(sampleRate);
        for (auto& buffer : clipBuffers) buffer.setSize(2, alien::PluginRuntime::blockSize);
        if (stemCapture) stemCapture->prepare(*plugins);
        for (std::size_t track = 0; track < boundSlots; ++track)   // only adopted slots have note state
            rolls[track].stop(PatternSend{this, track});
        stopClipPlayers();
        audioClipMode.fill(false);
        synth.prepare(sampleRate);
        factoryPresetPreview.prepare(sampleRate); samplePreview.prepare(sampleRate); masterLoudness.prepare(sampleRate); masterCompare.prepare(sampleRate); masterStereo.prepare(sampleRate);
        for (auto& voice : trackSynths) voice.prepare(sampleRate);
        for (auto& sampler : drumSamplers) sampler.prepare(sampleRate);
        rackPlayer.prepare(sampleRate); rackStep.store(-1);
        for (auto& mixer : trackMixers) mixer.prepare(sampleRate);
        for (auto& mixer : returnMixers) mixer.prepare(sampleRate);
        for (auto& mixer : busMixers) mixer.prepare(sampleRate);
        for (auto& trackSends : sendRamps) for (auto& ramp : trackSends) ramp.prepare(sampleRate);
        masterRampCoefficient = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * 0.005)));
        masterRamp = alien::sanitizedMasterGain(masterControls.gain.load()); // no fade-in on start
        click.prepare(sampleRate);
        monitorTrack = -1; lastClickBeat = -1; countInBeats = 0; countInTotalBeats = 0;
        midi.resetAudio([this](int n, float v, int ch) { sendMidi(n, v, ch); });
        discardPendingNotes();
        resetTransport();
    }
    void audioDeviceStopped() override {
        if (auto* take = capture.load()) take->done.store(true);
        resetRecordingForDeviceChange();
        for (std::size_t track = 0; track < boundSlots; ++track)   // only adopted slots have note state
            rolls[track].stop(PatternSend{this, track});
        stopClipPlayers();
        audioClipMode.fill(false);
        allSoundOff(); discardPendingNotes(); resetTransport();
        midi.resetAudio([this](int n, float v, int ch) { sendMidi(n, v, ch); });
    }
    std::atomic<alien::AudioCaptureSink*> capture{};
    std::unique_ptr<alien::PluginRuntime> plugins = std::make_unique<alien::PluginRuntime>();

    void audioDeviceIOCallbackWithContext(const float* const* inputs, int inputChannels,
        float* const* outputs, int channels, int samples,
        const juce::AudioIODeviceCallbackContext&) override {
        juce::ScopedNoDenormals noDenormals;
        if (auto* take = capture.load(std::memory_order_acquire)) take->append(inputs,inputChannels,samples);
        deviceInputs = inputs; deviceInputCount = inputs != nullptr ? std::max(0, inputChannels) : 0;
        for (int offset = 0; offset < samples;) {
            // A block boundary falls exactly where a count-in ends, so playback starts on that very sample.
            const int count = std::min({alien::PluginRuntime::blockSize, samples - offset, samplesUntilCountInEnds()});
            renderBlock(outputs, channels, count, offset);
            offset += count;
        }
    }
private:
    void renderBlock(float* const* outputs, int channels, int samples, int outputOffset) {
        // Read before this block takes anything from its mailboxes: whatever the controller published before
        // asking is then what this block adopts (T1-04 D5).
        const auto releaseAsked = audioReleaseRequest.load(std::memory_order_acquire);
        const auto editedAsked = editedAudioRequest.load(std::memory_order_acquire);
        // Slots reserved since the last block are adopted now (pointers only): their players get their stream
        // voices, and their note state may be read. A slot not yet adopted is never processed.
        for (const auto reserved = reservedSlots.load(std::memory_order_acquire); boundSlots < reserved; ++boundSlots) {
            const auto t = boundSlots;
            audioPlayers[t].bind(diskStreams.voice(t * 2), diskStreams.voice(t * 2 + 1));
            tailPlayers[t].bind(diskStreams.voice(sessionTracks * 2 + t * 2), diskStreams.voice(sessionTracks * 2 + t * 2 + 1));
        }
        const auto midiBlockStart = juce::Time::getMillisecondCounterHiRes();
        for (auto& output : midiOutputs) output.beginBlock(sampleRate, midiBlockStart);
        captureBlockStart = captureClock;   // live notes that arrive in this block are stamped with its start
        if (sampleRate > 0.0 && samples > 0) captureClock += samples / sampleRate;
        captureClockNow.store(captureClock, std::memory_order_relaxed);
        handleRecording();
        adoptSessionLoop();
        // Track slots this block (T1-04 C): the project's tracks, not the compiled limit. A slot leaving use plays
        // one more block with its notes ended and its clips stopped, and is then skipped; one coming into use
        // starts from silence. Everything per track below runs for blockTracks slots.
        // The count may already be newer than the slots adopted above: never process a slot not adopted.
        const auto inUse = std::min(boundSlots,
            static_cast<std::size_t>(std::clamp(activeTracks.load(), 1, static_cast<int>(sessionTracks))));
        const auto entering = tracksInUse;
        blockTracks = std::max(inUse, tracksInUse);
        bool playNow = playing.load();
        if (arrangementPreparing.load(std::memory_order_acquire)) { playing.store(false); playNow = false; }
        const int modeNow = patternMode.load();
        referenceMailbox.consume();
        referencePlayer.begin(referenceMailbox.current(), playNow, modeNow == 2 ? songTempo().secondsBetween(0.0, timelineTick) : -1.0, sampleRate);
        if (modeNow == 2) {
            const auto bar = song->timeline.meterMap().barAt(timelineTick);
            plugins->begin(samples, songTempo().tempoAt(timelineTick), playNow, timelineTick / alien::timeline::ticksPerBeat,
                           songTempo().secondsBetween(0.0, timelineTick), bar.meter.numerator, bar.meter.denominator,
                           static_cast<double>(bar.start) / alien::timeline::ticksPerBeat);
        }
        else plugins->begin(samples, bpm.load(), playNow, transportBeat);
        plugins->useTracks(blockTracks);
        for (auto t = inUse; t < tracksInUse; ++t) releaseTrackSlot(t);
        for (auto t = entering; t < inUse; ++t) tracks[t].peak.store(0.0f, std::memory_order_relaxed);
        tracksInUse = inUse;
        for (auto& b : clipBuffers) b.clear();
        if (stemCapture) stemCapture->clear();
        // A new snapshot is only a pointer swap. While the song plays, an edit
        // never restarts it: every lane re-checks what should be sounding at the
        // playhead and changes only what differs (a moved, trimmed or deleted
        // region, edited notes, a new loop range).
        if (const auto* fresh = arrangementMailbox.consume()) {
            song = fresh;
            timelineNextTempo = songTempo().nextChange(timelineTick);
            clickBarKnown = false;   // the meter may have changed
            if (modeNow == 2 && playNow && wasPlaying && wasMode == 2) resyncTimeline();
        }
        if ((wasPlaying && !playNow) || wasMode != modeNow) {
            for (std::size_t track = 0; track < boundSlots; ++track)
                rolls[track].stop(PatternSend{this, track});
            stopClipPlayers();
            audioClipMode.fill(false);
            allSoundOff(); resetTransport();
            midi.requestReset();
        }
        if (const auto* fresh = rackMailbox.consume()) {
            rackSnapshot = fresh;
            // Indices are compiled bindings for this immutable bank revision.
            // Resolve once on publication, rather than searching the bank per sample.
            for (auto& lane : rackLaneState)
                if (lane.active && lane.rackClip != 0) lane.source = rackSnapshot->indexOfClip(lane.rackClip);
        }
        if (resetRackPlayback.exchange(false)) {
            rackPlayer.stop();
            synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
            synchronizedRackSource = alien::rack::RackPlayer::noLaunchRequest;
        }
        if (synchronizedSceneLaunch.exchange(false)) {
            synchronizedScenePending = true;
            synchronizedSceneTracksQueued = 0;
            synchronizedSceneQuantizationSteps = launchQuantizationSteps.load();
            synchronizedRackSource = sceneRackClip.exchange(alien::rack::RackPlayer::noLaunchRequest);
            for (std::size_t t = 0; t < sessionTracks; ++t)
                synchronizedTrackRackSources[t + 1] = sceneTrackRackClip[t].exchange(alien::rack::RackPlayer::noLaunchRequest);
        }
        if (modeNow == 2) {
            // A requested position is where the song starts when it next plays, or
            // where it jumps to if it already is.
            const bool begins = playNow && (!wasPlaying || wasMode != modeNow);
            const auto stopAt = timelineEnd.load(std::memory_order_relaxed);
            timelineStopAt = stopAt >= 0 ? static_cast<double>(stopAt) : std::numeric_limits<double>::max();
            const auto request = timelineSeek.exchange(-1);
            if (request >= 0) timelineStart = static_cast<double>(std::min<std::int64_t>(request, alien::timeline::maxLength));
            if (begins) seekTimeline(timelineStart, true);
            else if (request >= 0 && playNow) seekTimeline(timelineStart, true);
            else if (request >= 0) setTimelineTick(timelineStart);
        }
        wasPlaying = playNow; wasMode = modeNow;
        synth.setPatch(liveSound.applied(alien::presets[static_cast<std::size_t>(juce::jlimit(0, alien::presetCount - 1, preset.load()))]));
        // Where each track goes this block (a missing bus means the master), and who solo leaves audible.
        soloState = {};
        for (std::size_t t = 0; t < blockTracks; ++t) {
            const int output = tracks[t].output.load();
            trackOutputs[t] = output >= 0 && output < alien::maxBuses && buses[static_cast<std::size_t>(output)].active.load() ? output : -1;
            soloState.addTrack(trackOutputs[t], tracks[t].solo.load());
        }
        // Which returns exist this block. A missing one takes no send and is not mixed.
        for (std::size_t r = 0; r < static_cast<std::size_t>(alien::maxReturns); ++r) {
            returnActive[r] = returns[r].active.load();
            plugins->setReturnActive(static_cast<int>(r), returnActive[r]);
        }
        for (int b = 0; b < alien::maxBuses; ++b)
            soloState.addBus(b, buses[static_cast<std::size_t>(b)].active.load() && buses[static_cast<std::size_t>(b)].solo.load());
        const bool anySolo = soloState.any;
        std::array<float, sessionTracks> peaks{};
        // T1-04 D23: each track's controls are read once per block, here, and the mix below uses this
        // copy instead of reading every atomic again for every sample.
        std::array<alien::TrackSettings, sessionTracks> blockSettings;
        const float crossfade = crossfadePosition.load(std::memory_order_relaxed);
        for (std::size_t t = 0; t < blockTracks; ++t) {
            auto& settings = blockSettings[t];
            settings = tracks[t].snapshot();
            if (modeNow == 1)
                settings.gain *= alien::crossfadeGain(tracks[t].crossfadeSide.load(std::memory_order_relaxed), crossfade);
            settings.solo = soloState.trackHeard(trackOutputs[t], settings.solo);
            auto& rack=plugins->racks[t];
            if(rack.frozen!=settings.frozen()) {
                trackSynths[t].allSoundOff();drumSamplers[t].stop();
                if(!settings.frozen())plugins->silence(t);
                rack.frozen=settings.frozen();
            }
            // A drum or string preset plays with the track's drum or string settings (a copy on the stack, no allocation).
            trackSynths[t].setPatch(settings.strings.applied(settings.drum.applied(
                alien::presets[static_cast<std::size_t>(std::clamp(settings.preset, 0, alien::presetCount - 1))])));
            trackMixers[t].setTarget(settings, anySolo);
            // A pre-fader send skips the fader but not mute or solo; a post-fader one hears all three.
            const float gate = settings.mute || (anySolo && !settings.solo) ? 0.0f : 1.0f;
            for (std::size_t r = 0; r < static_cast<std::size_t>(alien::maxReturns); ++r) {
                sendPre[t][r] = settings.sendPre[r];
                sendRamps[t][r].setTarget(returnActive[r] ? settings.send[r] * (settings.sendPre[r] ? gate : 1.0f) : 0.0f);
            }
            if (instrumentModes[t] != settings.instrument) {
                trackSynths[t].allSoundOff(); drumSamplers[t].stop();
                instrumentModes[t] = settings.instrument;
            }
            for (int pad = 0; pad < alien::drumPadCount; ++pad)
                drumSamplers[t].setSample(pad, drumKits[t].samples[static_cast<std::size_t>(pad)].load());
        }
        if (releaseAsked != releaseAnswered) letGoOfReplacedAudio(releaseAsked);
        if (editedAsked != editedAnswered && !playNow) letGoOfEditedAudio(editedAsked);
        const int requestedRoute = std::clamp(liveDrumTrack.load(), -1, static_cast<int>(sessionTracks) - 1);
        const int route = requestedRoute;
        const int rackRoute = route >= 0 ? -1 : std::clamp(liveRackChannel.load(), -1, alien::PluginRuntime::maxRackChannels - 1);
        if (route != currentLiveDrumTrack || rackRoute != currentLiveRackChannel) {
            // The old destination hears its note-offs (and controller resets) before the new one takes over.
            resetMidiControllers();
            midi.resetAudio([this](int n, float v, int ch) { sendMidi(n, v, ch); });
            stopMidiDrums();
            if (currentLiveDrumTrack >= 0) releaseMonitor(static_cast<std::size_t>(currentLiveDrumTrack));
            if (currentLiveRackChannel >= 0) plugins->silenceLiveRack(currentLiveRackChannel);
            synth.allSoundOff(0);
            for (int channel = 1; channel <= 16; ++channel) synth.allSoundOff(channel + 8);
            currentLiveDrumTrack = route;
            currentLiveRackChannel = rackRoute;
        }
        updateMonitorRoute();
        // MIDI-07: the beat live notes are pressed on this block (the transport's, or a free-running one when stopped).
        repeatBlockBeat = playNow ? (modeNow == 2 ? timelineTick / alien::timeline::ticksPerBeat : transportBeat) : repeatFreeBeat;
        NoteQueue::Event event{};
        const bool panic = notes.panic.exchange(false);
        factoryPresetPreview.beginBlock(panic); samplePreview.beginBlock(panic);
        // Bound work per callback even if the producer keeps publishing.
        for (int n = 0; n < 256 && notes.pop(event); ++n) {
            if (!panic) keyboardNote(event.note, event.velocity);
        }
        {   // Piano-roll key previews, on the edited track's instrument.
            NoteQueue::Event preview{};
            for (int n = 0; n < 64 && trackAuditions.pop(preview); ++n) {
                const int track = preview.note >> 8, note = preview.note & 0x7f;
                if (!panic && track >= 0 && track < static_cast<int>(blockTracks))
                    routeToTrack(static_cast<std::size_t>(track), note, preview.velocity, auditionSource);
            }
            if (trackAuditions.panic.exchange(false))
                for (std::size_t track = 0; track < sessionTracks; ++track) releaseAuditions(track);
        }
        {   // Previews from the Channel Rack screen (sound whatever the transport is doing).
            NoteQueue::Event preview{};
            for (int n = 0; n < 64 && rackAuditions.pop(preview); ++n) {
                const int encoded = preview.note & ~rackPreviewHeld;
                const int channel = encoded & 0xff, pitch = (encoded & (1 << 24)) != 0 ? ((encoded >> 8) & 0xffff) - 61 : encoded >> 8 == 0 ? 0 : (encoded >> 8) - 25;
                if (!panic && preview.note >= 0 && channel < alien::rack::maxChannels) {
                    // A layer channel (T2-02) sounds its members.
                    const auto rows = rackSnapshot->layerRows[static_cast<std::size_t>(channel)];
                    for (int member = 0; member < alien::rack::maxChannels; ++member) {
                        const int target = rows != 0 ? member : channel;
                        if (rows != 0 && ((rows >> member) & 1u) == 0) continue;
                        rackPlayer.audition(*rackSnapshot, target, preview.velocity,
                                            rackSamples[static_cast<std::size_t>(target)].load(std::memory_order_relaxed), pitch, (preview.note & rackPreviewHeld) != 0);
                        if (rows == 0) break;
                    }
                }
            }
            if (rackAuditions.panic.exchange(false)) { rackPlayer.stop(); cancelRackRequests(); }
        }
        if (panic) {
            for (std::size_t track = 0; track < boundSlots; ++track)
                rolls[track].stop(PatternSend{this, track});
            stopClipPlayers();
            audioClipMode.fill(false);
            synchronizedScenePending = false;
            synchronizedSceneTracksQueued = 0;
            synchronizedSceneLaunch.store(false);
            activeStepPitch = -1;
            allSoundOff(); cancelRackRequests(); midi.requestReset();
            noteRepeat.releaseAll();
            arpeggiator.reset();
            if (modeNow == 2) resetTransport();
        }
        for (std::size_t t = 0; t < sessionTracks; ++t) {
            NoteQueue::Event hit{};
            for (int n = 0; n < 256 && drumAuditions[t].pop(hit); ++n)
                if (!panic && t < blockTracks && !plugins->racks[t].frozen && instrumentModes[t] == 1) drumSamplers[t].noteOn(hit.note, hit.velocity, 1);
            if (drumAuditions[t].panic.exchange(false)) drumSamplers[t].stop(1);
        }
        {   // MIDI-08: the built-in synths follow MPE pressure, slide and the wide bend range while it is on.
            const bool mpeNow = mpeMode.load(std::memory_order_relaxed);
            synth.setMpe(mpeNow);
            for (std::size_t t = 0; t < sessionTracks; ++t) trackSynths[t].setMpe(mpeNow);
        }
        midi.process([this](int n, float v, int ch) { sendMidi(n, v, ch); },
            [this](int channel, int controller, int value) {
                if (channel < 0) {
                    controllerMappings.resetEdges(); stopMidiDrums(); resetMidiControllers();
                    expressionNow.fill({}); expressionChanged = 0;   // MIDI-08 part 2
                    return;
                }
                sendMidiControl(channel,controller,value);
                noteExpressionChange(channel, controller, value);   // MIDI-08 part 2
                if(controller<128) {
                    const int action = controllerMappings.processCC(channel, controller, value);
                    if (action >= 0) controllerActions.push(action);
                }
            });
        flushExpressionChanges();   // MIDI-08 part 2
        {   // MIDI-07 Note repeat: strike the held live notes on the grid lines this block covers.
            const double to = repeatBlockBeat + (sampleRate > 0.0 ? samples * clockTempo(modeNow) / (sampleRate * 60.0) : 0.0);
            noteRepeat.advance(repeatBlockBeat, to, noteRepeatRate.load(std::memory_order_relaxed), [this](int n, float v, int source) {
                if (source == keyboardRepeatSource) playKeyboardNote(n, v); else playMidiNote(n, v, source);
            });
            // INTEL-01 arpeggiator: one held key per grid line, through the same paths as a played note (so recorded).
            arpeggiator.advance(repeatBlockBeat, to, arpRate.load(std::memory_order_relaxed), arpOrder.load(std::memory_order_relaxed),
                                arpOctaves.load(std::memory_order_relaxed), [this](int n, float v, int source) {
                if (source == keyboardRepeatSource) playKeyboardNote(n, v); else playMidiNote(n, v, source);
            }, liveKeyMask());
            repeatFreeBeat = playNow ? 0.0 : to;
        }
        for (std::size_t track = 0; track < blockTracks; ++track) {
            const alien::SessionClipLaunch* launch = modeNow != 2 ? pianoRollLaunches.ready(track).consume() : nullptr;
            if (launch != nullptr
                && !(launch->keepPlaying && launch->audio != nullptr && !audioPlayers[track].hasPending()
                     && audioPlayers[track].playingClip() == launch->audio)) {   // T2-05: an overdub plays on
                const int quantization = synchronizedScenePending
                    ? synchronizedSceneQuantizationSteps : launchQuantizationSteps.load();
                const int clipIndex = launch->clipIndex == -2
                    ? requestedPianoRollClip[track].load() : launch->clipIndex;
                rolls[track].queuePattern(launch->pattern, clipIndex,
                    synchronizedScenePending, quantization);
                audioPlayers[track].queue(launch->audio, quantization);
                audioLoopPending[track] = launch->audio != nullptr && launch->loop;
                recordedLoopScene[track] = -1;
                if (synchronizedScenePending)
                    synchronizedSceneTracksQueued |= std::uint64_t{1} << track;
            }
            if (modeNow == 2)
                rolls[track].setTiming(sampleRate, songTempo().tempoAt(timelineTick));   // the timeline starts and stops each clip itself
            else
                rolls[track].beginBlock(pianoRollNotes.ready(track), playNow && modeNow == 1, sampleRate, bpm.load(),
                    PatternSend{this, track});
            updatePatternExpression(track);   // MIDI-08 part 2
        }
        const bool countingIn = recording.phase.load(std::memory_order_relaxed) == alien::RecordControls::countIn;
        const bool clockRunning = countingIn || playNow;
        const bool clickEnabled = countingIn || recording.metronome.load(std::memory_order_relaxed);
        const float clickVolume = recording.metronomeVolume.load(std::memory_order_relaxed);
        const double beatsPerSample = clockTempo(modeNow) / (sampleRate * 60.0);
        rackHitCount = 0;
        rackLaunchTickCount = 0; rackSceneDue = alien::rack::RackPlayer::noLaunchRequest; rackSceneSample = -1;
        rackTrackSceneDue = alien::rack::RackPlayer::noRequests();
        for (std::size_t t = 0; t < sessionTracks; ++t) {
            rackTrackRequests[t + 1] = requestedTrackRackClip[t].exchange(alien::rack::RackPlayer::noLaunchRequest);
            if (rackTrackRequests[t + 1] != alien::rack::RackPlayer::noLaunchRequest)
                synchronizedTrackRackSources[t + 1] = alien::rack::RackPlayer::noLaunchRequest;
        }
        rackRequestInBlock = requestedRackClip.exchange(alien::rack::RackPlayer::noLaunchRequest);
        if (rackRequestInBlock != alien::rack::RackPlayer::noLaunchRequest) synchronizedRackSource = alien::rack::RackPlayer::noLaunchRequest;
        if (rackRequestInBlock == 0) synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
        if (timelineRate != songRate(timelineTick)) setTimelineTick(timelineTick);   // the project tempo or the tempo map changed: a new segment
        const bool rackTimelineBlock = playNow && modeNow == 2;
        const double beatBase = countingIn ? countInBeats : transportBeat;
        if (!clockRunning) lastClickBeat = -1;
        for (int i = 0; i < samples; ++i) {
            plugins->sampleOffset = i;
            automationTicks[static_cast<std::size_t>(i)] = -1.0;
            if (playNow && modeNow == 2 && !timelineSample(i)) {
                // Rack rendering consumes the collected events after this sample loop.
                // End its instances at this exact sample, retaining earlier hits in the block.
                for (int lane = 0; lane < alien::timeline::rackLanes; ++lane)
                    if (rackHitCount < static_cast<int>(rackHits.size()))
                        rackHits[static_cast<std::size_t>(rackHitCount++)] = {i, -1, 0, 0, 0, alien::rack::RackPlayer::launchSlots + lane, true};
                allSoundOff(false); playing.store(false); playNow = false;   // the song reached its end
            }
            if (clockRunning) {
                // A playing song clicks on its own beats, so the click follows tempo and time signature
                // changes and loop wraps, accenting each bar's first beat. A count-in clicks the bars of
                // the meter where recording starts; everything else is in 4/4.
                std::int64_t beat = -1;
                bool accent = false;
                if (!countingIn && modeNow == 2) {
                    const double songTick = automationTicks[static_cast<std::size_t>(i)];
                    if (songTick >= 0.0) {
                        if (!clickBarKnown || songTick < static_cast<double>(clickBar.start)
                            || songTick >= static_cast<double>(clickBar.start + clickBar.meter.barTicks())) {
                            clickBar = song->timeline.meterMap().barAt(songTick);
                            clickBarKnown = true;
                        }
                        const auto inBar = static_cast<std::int64_t>(std::floor((songTick - static_cast<double>(clickBar.start))
                            / static_cast<double>(clickBar.meter.beatTicks()) + 1.0e-9));
                        beat = clickBar.index * (alien::timeline::maxMeterNumerator + 1) + inBar;
                        accent = inBar == 0;
                    }
                } else {
                    const double unit = countingIn ? countInBeatQuarters : 1.0;
                    beat = static_cast<std::int64_t>(std::floor((beatBase + i * beatsPerSample) / unit + 1.0e-9));
                    accent = beat % (countingIn ? countInNumerator : 4) == 0;
                }
                if (beat >= 0 && beat != lastClickBeat) {
                    lastClickBeat = beat;
                    if (clickEnabled) click.trigger(accent, clickVolume);
                }
            }
            clickBuffer[static_cast<std::size_t>(i)] = click.next();
            if (playNow && modeNow == 0) {
                const auto tick = clock.next(sampleRate, bpm.load());
                if (tick.noteOff && activeStepPitch >= 0) {
                    synth.noteOff(activeStepPitch, 1);
                    activeStepPitch = -1;
                }
                if (tick.step >= 0) {
                    currentStep.store(tick.step);
                    const auto step = static_cast<std::size_t>(tick.step);
                    if (steps[step].load()) {
                        activeStepPitch = juce::jlimit(0, 127, stepPitches[step].load());
                        const int velocity = juce::jlimit(1, 127, stepVelocities[step].load());
                        synth.noteOn(activeStepPitch, static_cast<float>(velocity) / 127.0f, 1);
                    }
                }
            }
            if (playNow && modeNow == 1) {
                if (loopTake != nullptr) recordSessionLoop(i, outputOffset);
                const std::uint64_t allSessionTracks = inUse >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << inUse) - 1u;
                bool synchronizedAudioReady = true;
                if (synchronizedScenePending)
                    for (std::size_t track = 0; track < blockTracks; ++track)
                        synchronizedAudioReady = synchronizedAudioReady && (!audioPlayers[track].pendingIsAudio()
                            || audioPlayers[track].pendingReady() || audioPlayers[track].pendingFailed());
                if (synchronizedScenePending && synchronizedAudioReady
                    && (synchronizedSceneTracksQueued & allSessionTracks) == allSessionTracks
                    && rolls[0].launchBoundaryDue(synchronizedSceneQuantizationSteps)) {
                    rackSceneDue = synchronizedRackSource; rackSceneSample = i;
                    rackTrackSceneDue = synchronizedTrackRackSources; rackTrackSceneDue[0] = rackSceneDue;
                    synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
                    synchronizedRackSource = alien::rack::RackPlayer::noLaunchRequest;
                    for (std::size_t track = 0; track < blockTracks; ++track)
                        rolls[track].launchPendingNow(PatternSend{this, track});
                    for (std::size_t track = 0; track < blockTracks; ++track) {
                        const bool isAudioClip = audioPlayers[track].pendingIsAudio();
                        if (audioPlayers[track].launchPendingNow(sampleRate, 0.0, 0, false, audioLoopPending[track]))
                            audioClipMode[track] = isAudioClip;
                    }
                    synchronizedScenePending = false;
                    synchronizedSceneTracksQueued = 0;
                    sceneStartBeat.store(transportBeat + i * bpm.load() / (sampleRate * 60.0), std::memory_order_relaxed);
                    sceneStarts.fetch_add(1, std::memory_order_release);
                }
                for (std::size_t track = 0; track < blockTracks; ++track) {
                    if (!synchronizedScenePending && audioPlayers[track].hasPending()
                        && rolls[track].launchBoundaryDue(audioPlayers[track].pendingQuantizationSteps())) {
                        const bool isAudioClip = audioPlayers[track].pendingIsAudio();
                        if (audioPlayers[track].launchPendingNow(sampleRate, 0.0, 0, false, audioLoopPending[track])) audioClipMode[track] = isAudioClip;
                    }
                    const int tick = rolls[track].nextSample(PatternSend{this, track});
                    if (track == 0 && tick >= 0 && rackLaunchTickCount < static_cast<int>(rackLaunchTicks.size()))
                        rackLaunchTicks[static_cast<std::size_t>(rackLaunchTickCount++)] = {i, sessionRackGrid++};
                }
            }
            const float value = synth.nextSample();
            plugins->live.setSample(0,i,value); plugins->live.setSample(1,i,value);
            for (std::size_t track = 0; track < blockTracks; ++track) {
                // T1-04 D30: plugins->begin() cleared every track's lane, so a frozen track, or one whose synth
                // and drum sampler have nothing sounding, leaves its zeros as they are. Its synth's vibrato clock
                // still moves on, as nextSample() would have moved it.
                if (!plugins->racks[track].frozen) {
                    auto& voices = trackSynths[track];
                    auto& drums = drumSamplers[track];
                    if (voices.silent() && drums.voicesInUse() == 0) voices.skipSilentSample();
                    else {
                        const float voice = voices.nextSample();
                        const auto drum = drums.nextSample();
                        plugins->tracks[track].setSample(0,i,voice + drum[0]);
                        plugins->tracks[track].setSample(1,i,voice + drum[1]);
                    }
                }
                // D23: a track with no clip and no crossfade tail playing has nothing to fade or mix.
                // D28: its clip lane was cleared at the start of the block, so it is left as it is (a lane
                // nothing was written to is also skipped when it is added to the track below).
                if (playNow && (modeNow == 1 || modeNow == 2) && (audioPlayers[track].isPlaying() || tails[track].active)) {
                    const auto sample = audioPlayers[track].nextSample();
                    const auto& lane = trackLanes[track];
                    const double into = std::max(0.0, timelineTick - static_cast<double>(lane.start));
                    const double remaining = std::max(0.0, static_cast<double>(lane.end) - timelineTick);
                    double editGain = lane.gain;
                    if (lane.fadeIn > 0) editGain *= alien::timeline::fadeGain(lane.fadeInCurve, into / static_cast<double>(lane.fadeIn));
                    if (lane.fadeOut > 0) editGain *= alien::timeline::fadeGain(lane.fadeOutCurve, remaining / static_cast<double>(lane.fadeOut));
                    if (lane.crossfade > 0) editGain *= alien::timeline::fadeGain(lane.crossfadeCurve, into / static_cast<double>(lane.crossfade));
                    const float level = static_cast<float>(editGain) * audioClipLevel;
                    float clipLeft = sample[0] * level, clipRight = sample[1] * level;
                    if (const auto& tail = tails[track]; tail.active) {
                        const auto out = tailPlayers[track].nextSample();
                        const float tailLevel = static_cast<float>(tail.gain
                            * fadeOutGain(tail.curve, (timelineTick - tail.start) / (tail.end - tail.start))) * audioClipLevel;
                        clipLeft += out[0] * tailLevel; clipRight += out[1] * tailLevel;
                    }
                    clipBuffers[track].setSample(0,i,clipLeft);
                    clipBuffers[track].setSample(1,i,clipRight);
                }
            }
        }
        // Plugin parameter and rack macro automation (Song), set from where the song is at the start of the block.
        if (modeNow == 2 && (!song->timeline.parameterLanes.empty() || !song->macros.empty()))
            for (int i = 0; i < samples; ++i)
                if (const double tick = automationTicks[static_cast<std::size_t>(i)]; tick >= 0.0) {
                    plugins->applyParameterAutomation(song->timeline.parameterLanes, tick);
                    plugins->applyMacroAutomation(song->macros, tick);
                    break;
                }
        plugins->instruments(samples);
        for (std::size_t t = 0; t < blockTracks; ++t)
            for (int c = 0; c < 2; ++c) plugins->tracks[t].addFrom(c,0,clipBuffers[t],c,0,samples);
        addTrackInputs(samples, outputOffset);
        if (modeNow == 2) captureSongTake(samples, outputOffset);
        renderRack(samples, playNow && (modeNow == 3 || modeNow == 1), rackTimelineBlock, modeNow == 3);
        plugins->effectsAndAlign(samples);
        for (std::size_t r = 0; r < static_cast<std::size_t>(alien::maxReturns); ++r)
            returnMixers[r].setTarget(returns[r].snapshot().asTrack(), false);
        // Skip idle manual sends, but keep tracks with send automation active even
        // when their manual knobs are off and a curve starts at zero.
        std::array<bool, sessionTracks> sending{};
        for (std::size_t t = 0; t < blockTracks; ++t)
            for (const auto& ramp : sendRamps[t]) sending[t] = sending[t] || !ramp.idle();
        // D23: only tracks with an enabled mixer automation lane look through the lanes on each sample.
        std::array<bool, sessionTracks> laneAutomated{};
        if (modeNow == 2) for (const auto& lane : song->timeline.automationLanes)
            if (lane.enabled && !lane.points.empty() && lane.track >= 0 && lane.track < static_cast<int>(sessionTracks)) {
                laneAutomated[static_cast<std::size_t>(lane.track)] = true;
                if (alien::automation::sendIndex(lane.parameter) >= 0) sending[static_cast<std::size_t>(lane.track)] = true;
            }
        // T1-04 D29: a track whose block is all zeros, with its fader settled, no automation lane and no
        // send gliding or open, would only add zeros to its bus or the master and meter nothing. It is left
        // out of the per-sample mix; its post-fader key is silence, as the loop would have written.
        std::array<std::size_t, sessionTracks> mixedTracks{};
        std::size_t mixedCount = 0;
        for (std::size_t t = 0; t < blockTracks; ++t) {
            if (!stemCapture && !laneAutomated[t] && !sending[t] && trackMixers[t].settled()
                && silentBlock(plugins->tracks[t], samples)) plugins->silentPostFaderKey(t, samples);
            else mixedTracks[mixedCount++] = t;
        }
        for (int i = 0; i < samples; ++i) {
            float left = plugins->live.getSample(0,i), right = plugins->live.getSample(1,i);
            if (stemCapture) {
                stemCapture->buses[alien::StemCapture::directBus].setSample(0,i,left);
                stemCapture->buses[alien::StemCapture::directBus].setSample(1,i,right);
            }
            for (std::size_t m = 0; m < mixedCount; ++m) {
                const std::size_t t = mixedTracks[m];
                float l = plugins->tracks[t].getSample(0,i), r = plugins->tracks[t].getSample(1,i);
                const float preLeft = l, preRight = r;
                const alien::TrackSettings* current = &blockSettings[t];
                alien::TrackSettings automatedSettings;
                bool automated = false;
                std::array<bool, alien::maxReturns> automatedSends{};
                const double automationTick = automationTicks[static_cast<std::size_t>(i)];
                if (modeNow == 2 && automationTick >= 0.0 && laneAutomated[t]) {
                    automatedSettings = blockSettings[t];
                    current = &automatedSettings;
                    auto& settings = automatedSettings;
                    for (const auto& lane : song->timeline.automationLanes) {
                        if (lane.track != static_cast<int>(t) || !lane.enabled || lane.points.empty()) continue;
                        const int send = alien::automation::sendIndex(lane.parameter);
                        if (send >= 0) {
                            settings.send[static_cast<std::size_t>(send)] = lane.valueAt(automationTick, settings.send[static_cast<std::size_t>(send)]);
                            automatedSends[static_cast<std::size_t>(send)] = true;
                        } else if (lane.parameter == alien::automation::Parameter::volume) {
                            automated = true; settings.gain = lane.valueAt(automationTick, settings.gain);
                        } else if (lane.parameter == alien::automation::Parameter::pan) {
                            automated = true; settings.pan = lane.valueAt(automationTick, settings.pan);
                        }
                    }
                }
                const auto& settings = *current;
                if (automated) trackMixers[t].processAutomated(l, r, settings, anySolo);
                else trackMixers[t].process(l,r);
                plugins->keyPostFader(t, i, l, r);   // a sidechain key for the buses', returns' and master's FX
                if (stemCapture) { stemCapture->buses[t].setSample(0,i,stemCapture->freezeTrack==static_cast<int>(t)?preLeft:l); stemCapture->buses[t].setSample(1,i,stemCapture->freezeTrack==static_cast<int>(t)?preRight:r); }
                peaks[t] = std::max(peaks[t], std::max(std::abs(l), std::abs(r)));
                if (const int bus = trackOutputs[t]; bus >= 0) {
                    plugins->buses[static_cast<std::size_t>(bus)].addSample(0, i, l);
                    plugins->buses[static_cast<std::size_t>(bus)].addSample(1, i, r);
                } else { left += l; right += r; }
                if (!sending[t]) continue;
                for (std::size_t k = 0; k < static_cast<std::size_t>(alien::maxReturns); ++k) {
                    const float gate = sendPre[t][k] && (settings.mute || (anySolo && !settings.solo)) ? 0.0f : 1.0f;
                    const float level = automatedSends[k] ? sendRamps[t][k].automated(returnActive[k] ? settings.send[k] * gate : 0.0f) : sendRamps[t][k].next();
                    if (level == 0.0f || !returnActive[k]) continue;
                    plugins->returns[k].addSample(0, i, (sendPre[t][k] ? preLeft : l) * level);
                    plugins->returns[k].addSample(1, i, (sendPre[t][k] ? preRight : r) * level);
                }
            }
            plugins->master.setSample(0,i,left); plugins->master.setSample(1,i,right);
        }
        mixBuses(samples);
        plugins->processReturns(samples);
        std::array<float, alien::maxReturns> returnPeaks{};
        for (int i = 0; i < samples; ++i)
            for (std::size_t k = 0; k < static_cast<std::size_t>(alien::maxReturns); ++k) {
                if (!returnActive[k]) continue;
                float l = plugins->returns[k].getSample(0, i), r = plugins->returns[k].getSample(1, i);
                returnMixers[k].process(l, r);
                plugins->keyReturn(k, i, l, r);   // a sidechain key for the master's FX
                if (stemCapture) {
                    stemCapture->buses[alien::StemCapture::returnBase + k].setSample(0,i,l);
                    stemCapture->buses[alien::StemCapture::returnBase + k].setSample(1,i,r);
                }
                returnPeaks[k] = std::max(returnPeaks[k], std::max(std::abs(l), std::abs(r)));
                plugins->master.addSample(0, i, l); plugins->master.addSample(1, i, r);
            }
        for (std::size_t k = 0; k < static_cast<std::size_t>(alien::maxReturns); ++k) returns[k].peak.store(returnPeaks[k], std::memory_order_relaxed);
        if (stemCapture) stemCapture->alignDry(samples,plugins->busLatency(),plugins->returnLatency());
        masterCompare.capture(plugins->master.getReadPointer(0), plugins->master.getReadPointer(1), samples);
        plugins->processMaster(samples);
        const float masterTarget = alien::sanitizedMasterGain(masterControls.gain.load(std::memory_order_relaxed));
        float masterPeak = 0.0f;
        const bool hearReference = referenceListening.load(std::memory_order_relaxed);
        for (int i = 0; i < samples; ++i) {
            masterRamp += masterRampCoefficient * (masterTarget - masterRamp);
            if (std::abs(masterRamp - masterTarget) < 1.0e-6f) masterRamp = masterTarget;
            // Preview joins the monitor output after project FX/stem buffers.
            // It follows master gain and the output safety limiter, never inserts.
            const float preview = factoryPresetPreview.nextSample() * masterRamp;
            const double auditionTick = automationTicks[static_cast<std::size_t>(i)];
            const auto sampleAudition = samplePreview.waitingForBeat()
                ? samplePreview.nextSample(modeNow == 2 ? auditionTick >= 0.0 : playNow,
                    modeNow == 2 ? auditionTick / alien::timeline::ticksPerBeat : transportBeat + i * beatsPerSample,
                    modeNow == 2 && auditionTick >= 0.0 ? songRate(auditionTick) / alien::timeline::ticksPerBeat : beatsPerSample)
                : samplePreview.nextSample();
            // The reference advances every sample, heard or not, so switching to it lands on the same moment.
            const auto reference = referencePlayer.next();
            const float afterLeft = plugins->master.getSample(0,i), afterRight = plugins->master.getSample(1,i);
            // While comparing, the mix before Master FX at matched loudness is heard (MasterCompare).
            const auto compared = masterCompare.heard(i, afterLeft, afterRight, masterRamp);
            const float mixLeft = hearReference ? reference[0] : compared[0];
            const float mixRight = hearReference ? reference[1] : compared[1];
            const float extraLeft = preview + sampleAudition[0] * masterRamp, extraRight = preview + sampleAudition[1] * masterRamp;
            const float left = mixLeft * masterRamp + extraLeft, right = mixRight * masterRamp + extraRight;
            if (std::isfinite(left) && std::isfinite(right)) {
                masterPeak = std::max(masterPeak, std::max(std::abs(left), std::abs(right)));
                // While the reference is heard, the meter pauses, so it keeps measuring the mix alone. It measures the
                // mix after Master FX even while the mix before them is compared.
                if (!hearReference) masterLoudness.push(afterLeft * masterRamp + extraLeft, afterRight * masterRamp + extraRight);
                masterSpectrum.push(left, right);
                masterStereo.push(left, right);
            }
            for (int c = 0; c < channels; ++c) if (outputs[c]) {
                const float sample = (c == 0 ? left : c == 1 ? right : (left + right) * 0.5f) + clickBuffer[static_cast<std::size_t>(i)];
                outputs[c][i + outputOffset] = std::isfinite(sample) ? alien::softLimit(sample) : 0.0f;
            }
        }
        masterControls.peak.store(masterPeak, std::memory_order_relaxed);
        if (playNow) transportBeat += samples * bpm.load() / (sampleRate * 60.0);
        sessionBeat.store(playNow && modeNow == 1 ? transportBeat : -1.0, std::memory_order_relaxed);
        if (countingIn) countInBeats += samples * beatsPerSample;
        {
            // The playhead is shown where it will be: a loop wraps at the start of the next sample, so a block that
            // ends exactly on the loop's end already reports the loop's start.
            const auto& tl = song->timeline;
            double shown = timelineTick;
            if (tl.loopEnabled && loopArmed && shown + tickEpsilon >= static_cast<double>(tl.loopEnd))
                shown = static_cast<double>(tl.loopStart) + std::max(0.0, shown - static_cast<double>(tl.loopEnd));
            timelinePosition.store(playNow && modeNow == 2 ? static_cast<std::int64_t>(shown) : -1, std::memory_order_relaxed);
        }
        pianoRollPosition.store(static_cast<int>(rolls[0].positionStep() * 1000.0));
        for (std::size_t track = 0; track < blockTracks; ++track) {
            tracks[track].peak.store(peaks[track]);
            sessionTrackPositions[track].store(static_cast<int>(rolls[track].positionStep() * 1000.0));
            const bool loopPlaying = recordedLoopScene[track] >= 0 && audioClipMode[track] && audioPlayers[track].isPlaying();
            if (recordedLoopScene[track] >= 0 && !loopPlaying) recordedLoopScene[track] = -1;
            activePianoRollClip[track].store(loopPlaying ? recordedLoopScene[track]
                : audioClipMode[track] && !audioPlayers[track].isPlaying() ? -1 : rolls[track].activeClipIndex());
        }
        for (auto& output : midiOutputs) output.endBlock();
    }
private:
    // The group buses: their FX and alignment (PluginRuntime::processBuses), then each bus's strip,
    // into the master. A bus that does not exist has no input and stays silent.
    void mixBuses(int samples) noexcept {
        plugins->processBuses(samples);
        for (int b = 0; b < alien::maxBuses; ++b) {
            const auto index = static_cast<std::size_t>(b);
            auto strip = buses[index].snapshot().asTrack();
            strip.solo = soloState.busHeard(b, buses[index].active.load() && strip.solo);
            busMixers[index].setTarget(strip, soloState.any);
            float peak = 0.0f;
            auto& buffer = plugins->buses[index];
            // T1-04 D27: a bus with nothing in it this block, after its FX and alignment, whose fader has
            // finished gliding, would only add zeros to the master and meter nothing. Its key is still silence.
            if (!stemCapture && busMixers[index].settled() && silentBlock(buffer, samples)) {
                plugins->silentBusKey(index, samples);
                buses[index].peak.store(0.0f, std::memory_order_relaxed);
                continue;
            }
            for (int i = 0; i < samples; ++i) {
                float l = buffer.getSample(0, i), r = buffer.getSample(1, i);
                busMixers[index].process(l, r);
                plugins->keyBus(index, i, l, r);   // a sidechain key for the returns' and master's FX
                if (stemCapture) {
                    stemCapture->buses[static_cast<std::size_t>(alien::StemCapture::busBase + b)].setSample(0, i, l);
                    stemCapture->buses[static_cast<std::size_t>(alien::StemCapture::busBase + b)].setSample(1, i, r);
                }
                peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
                plugins->master.addSample(0, i, l); plugins->master.addSample(1, i, r);
            }
            buses[index].peak.store(peak, std::memory_order_relaxed);
        }
    }
    static bool silentBlock(const juce::AudioBuffer<float>& buffer, int samples) noexcept {
        for (int c = 0; c < 2; ++c) {
            const float* data = buffer.getReadPointer(c);
            for (int i = 0; i < samples; ++i) if (data[i] != 0.0f) return false;
        }
        return true;
    }
    void cancelRackRequests() noexcept {
        requestedRackClip.store(alien::rack::RackPlayer::noLaunchRequest);
        sceneRackClip.store(alien::rack::RackPlayer::noLaunchRequest);
        synchronizedRackSource = alien::rack::RackPlayer::noLaunchRequest;
        synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
        for (std::size_t t = 0; t < sessionTracks; ++t) {
            requestedTrackRackClip[t].store(alien::rack::RackPlayer::noLaunchRequest);
            sceneTrackRackClip[t].store(alien::rack::RackPlayer::noLaunchRequest);
        }
    }
    // Renders the Channel Rack and adds each output bus after the track
    // instruments, so a plug-in instrument on a track cannot replace it: buses
    // for Session tracks join that track (and so pass through its effects and
    // mixer strip), the master bus joins the live bus, aligned like the tracks.
    void renderRack(int samples, bool running, bool timelineRunning, bool startSelected) noexcept {
        auto& buses = *rackBuses;
        std::array<float*, alien::rack::RackPlayer::busCount> left{}, right{};
        for (std::size_t b = 0; b < left.size(); ++b) {
            std::fill_n(buses.left[b].begin(), samples, 0.0f);
            std::fill_n(buses.right[b].begin(), samples, 0.0f);
            left[b] = buses.left[b].data(); right[b] = buses.right[b].data();
        }
        if (timelineRunning)
            rackPlayer.processTimeline(*rackSnapshot, rackSamples, true, rackHits.raw(), rackHitCount, songTempo().tempoAt(timelineTick), static_cast<int>(tracksInUse),
                                       samples, left.data(), right.data());
        else
            rackPlayer.processLaunched(*rackSnapshot, rackSamples, running, bpm.load(), static_cast<int>(tracksInUse), samples, left.data(), right.data(),
                                      rackRequestInBlock, launchQuantizationSteps.load(), startSelected,
                                      startSelected ? nullptr : rackLaunchTicks.data(), rackLaunchTickCount, rackSceneDue, rackSceneSample, &rackTrackRequests, &rackTrackSceneDue);
        activeRackClip.store(timelineRunning ? 0 : rackPlayer.playingClip(), std::memory_order_relaxed);
        queuedRackClip.store(timelineRunning ? alien::rack::RackPlayer::noLaunchRequest : rackPlayer.waitingClip(), std::memory_order_relaxed);
        if (!timelineRunning && synchronizedScenePending && synchronizedRackSource != alien::rack::RackPlayer::noLaunchRequest)
            queuedRackClip.store(synchronizedRackSource, std::memory_order_relaxed);
        for (std::size_t t = 0; t < sessionTracks; ++t) {
            activeTrackRackClip[t].store(timelineRunning ? 0 : rackPlayer.playingClip(static_cast<int>(t + 1)), std::memory_order_relaxed);
            const auto queued = synchronizedScenePending && synchronizedTrackRackSources[t + 1] != alien::rack::RackPlayer::noLaunchRequest
                ? synchronizedTrackRackSources[t + 1] : rackPlayer.waitingClip(static_cast<int>(t + 1));
            queuedTrackRackClip[t].store(timelineRunning ? alien::rack::RackPlayer::noLaunchRequest : queued, std::memory_order_relaxed);
        }
        rackStep.store(running ? rackPlayer.currentStep() : -1, std::memory_order_relaxed);
        for (std::size_t t = 0; t < blockTracks; ++t) {
            if(plugins->racks[t].frozen)continue;
            plugins->tracks[t].addFrom(0, 0, left[t], samples);
            plugins->tracks[t].addFrom(1, 0, right[t], samples);
        }
        plugins->live.addFrom(0, 0, left[alien::rack::RackPlayer::masterBus], samples);
        plugins->live.addFrom(1, 0, right[alien::rack::RackPlayer::masterBus], samples);
        // Everything so far waits for the rack's plugin instruments, which then join it in time (T1-09).
        plugins->alignToRackChannels(samples);
        renderRackPlugins(samples);
    }
    // The Channel Rack's plugin instruments (T1-09): each plays this block's notes for its channel, and its output
    // joins the channel's bus (its track, or `live` for the master) with the channel's fader and pan (silent while
    // muted or soloed out), gliding across the block so a fader move never steps.
    static_assert(alien::rack::RackPlayer::maxMidiNotes <= alien::PluginRuntime::rackNotesPerBlock,
                  "a rack channel's instrument takes every note the rack player can give it in one block (T1-04 D9)");
    void renderRackPlugins(int samples) noexcept {
        const auto* notes = rackPlayer.midiNotes();
        const int noteCount = rackPlayer.midiNoteCount();
        const auto& snap = *rackSnapshot;
        for (int c = 0; c < alien::PluginRuntime::maxRackChannels; ++c) {
            if (!plugins->hasRackChannel(c)) continue;
            const auto* out = plugins->processRackChannel(c, samples, [&](auto&& add) {
                for (int n = 0; n < noteCount; ++n)
                    if (const auto& e = notes[n]; e.channel == c) add(e.sample, e.note, e.velocity, e.midiChannel, e.bend, e.pressure, e.slide);
            });
            auto& previous = rackPluginGains[static_cast<std::size_t>(c)];
            if (out == nullptr || c >= snap.channelCount) { previous = {}; continue; }
            const auto& channel = snap.channels[static_cast<std::size_t>(c)];
            const float level = snap.audible(c) ? rackPlayer.channelGain(c) : 0.0f;
            const float angle = (std::clamp(rackPlayer.channelPan(c), -1.0f, 1.0f) + 1.0f) * 0.78539816339744830962f;
            const std::array<float, 2> target{std::cos(angle) * level, std::sin(angle) * level};
            const auto bus = static_cast<std::size_t>(alien::rack::RackPlayer::busFor(channel.output, static_cast<int>(tracksInUse)));   // this block's tracks, as renderBlock read them
            if (bus < sessionTracks && plugins->racks[bus].frozen) continue;   // its sound is in the frozen audio
            auto& into = bus < sessionTracks ? plugins->tracks[bus] : plugins->live;
            const float* in[]{out->getReadPointer(0), out->getReadPointer(1)};
            float* dest[]{into.getWritePointer(0), into.getWritePointer(1)};
            for (std::size_t side = 0; side < 2; ++side) {
                const float step = (target[side] - previous[side]) / static_cast<float>(samples);
                float g = previous[side];
                for (int i = 0; i < samples; ++i) { g += step; dest[side][i] += in[side][i] * g; }
                previous[side] = target[side];
            }
        }
        plugins->rackChannelsDone();
        rackPlayer.clearMidiNotes();
    }
    // --- Live audio input --------------------------------------------------------------
    // An armed or monitoring track meters its input; a monitoring one also plays it, through the
    // track's own effects and fader like anything else on the track. A mono input feeds both sides.
    const float* inputChannel(int index) const noexcept {
        return deviceInputs != nullptr && index >= 0 && index < deviceInputCount ? deviceInputs[index] : nullptr;
    }
    void addTrackInputs(int samples, int offset) noexcept {
        for (std::size_t t = 0; t < blockTracks; ++t) {
            auto& controls = tracks[t];
            if(plugins->racks[t].frozen)continue;
            const bool armed = controls.armed.load(std::memory_order_relaxed);
            const int monitor = controls.monitor.load(std::memory_order_relaxed);
            const bool monitoring = monitor == static_cast<int>(alien::InputMonitor::always)
                || (monitor == static_cast<int>(alien::InputMonitor::automatic) && armed);
            if (!armed && !monitoring) continue;
            const int first = controls.input.load(std::memory_order_relaxed);
            const float* left = inputChannel(first);
            const float* right = controls.stereoInput.load(std::memory_order_relaxed) ? inputChannel(first + 1) : left;
            if (left == nullptr && right == nullptr) continue;
            float peak = 0.0f;
            for (int i = 0; i < samples; ++i) {
                float l = left != nullptr ? left[offset + i] : 0.0f, r = right != nullptr ? right[offset + i] : 0.0f;
                if (!std::isfinite(l)) l = 0.0f;
                if (!std::isfinite(r)) r = 0.0f;
                peak = std::max({peak, std::abs(l), std::abs(r)});
                if (monitoring) { plugins->tracks[t].addSample(0, i, l); plugins->tracks[t].addSample(1, i, r); }
            }
            if (peak > controls.inputPeak.load(std::memory_order_relaxed)) controls.inputPeak.store(peak, std::memory_order_relaxed);
        }
    }
    // A Song-view audio take: every armed track's sink receives the input of the samples whose song
    // position is being recorded (all of them, or only those inside the punch range). Those samples
    // are one run in the block, so each sink gets one append. The take ends by itself at the punch-out.
    // When the loop wraps it goes on as the next pass, and the frame and song position where each pass
    // begins are reported, so the passes become separate takes of the one file.
    void captureSongTake(int samples, int offset) noexcept {
        auto& take = *songTake;
        if (!recording.audioTake.load(std::memory_order_relaxed)
            || recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::recording) return;
        const bool punch = take.punch.load(std::memory_order_relaxed);
        const double punchIn = static_cast<double>(take.punchIn.load(std::memory_order_relaxed));
        const double punchOut = static_cast<double>(take.punchOut.load(std::memory_order_relaxed));
        const bool started = take.frames.load(std::memory_order_relaxed) > 0;
        int first = -1, last = -1, ending = alien::SongTakeCapture::notEnded;
        double previous = songTakeLastTick;
        for (int i = 0; i < samples && ending == alien::SongTakeCapture::notEnded; ++i) {
            const double tick = automationTicks[static_cast<std::size_t>(i)];
            if (tick < 0.0) continue;
            const bool capturing = (started || first >= 0);
            if (capturing && tick + tickEpsilon < previous) {
                // The loop wrapped: the next pass begins with this sample, unless there is no room for one.
                const int pass = take.passes.load(std::memory_order_relaxed);
                if (pass >= alien::SongTakeCapture::maxPasses) { ending = alien::SongTakeCapture::loopWrapped; break; }
                const auto at = take.frames.load(std::memory_order_relaxed) + static_cast<std::uint64_t>(first >= 0 ? i - first : 0);
                take.passFrame[static_cast<std::size_t>(pass)].store(at, std::memory_order_relaxed);
                take.passTick[static_cast<std::size_t>(pass)].store(tick, std::memory_order_relaxed);
                take.passes.store(pass + 1, std::memory_order_relaxed);
            }
            // The playhead jumped ahead (a seek): the take would no longer be one piece.
            if (capturing && tick > previous + timelineRate + 1.0) { ending = alien::SongTakeCapture::jumped; break; }
            previous = tick;
            const bool inside = !punch || (tick + tickEpsilon >= punchIn && tick + tickEpsilon < punchOut);
            if (inside) { if (first < 0) first = i; last = i; }
            else if (capturing) ending = alien::SongTakeCapture::punchedOut;
        }
        songTakeLastTick = previous;
        if (first >= 0) {
            const int count = last - first + 1;
            if (!started) take.firstTick.store(automationTicks[static_cast<std::size_t>(first)], std::memory_order_relaxed);
            for (std::size_t t = 0; t < blockTracks; ++t) {
                auto* sink = take.sinks[t].load(std::memory_order_acquire);
                if (sink == nullptr) continue;
                const int input = tracks[t].input.load(std::memory_order_relaxed);
                const float* left = inputChannel(input);
                const float* right = sink->channels == 2 ? inputChannel(input + 1) : nullptr;
                const float* from[2]{left != nullptr ? left + offset + first : nullptr,
                                     right != nullptr ? right + offset + first : nullptr};
                // A missing channel (the device lost it) records silence instead of shifting the take.
                sink->append(from, sink->channels, count);
            }
            take.frames.fetch_add(static_cast<std::uint64_t>(count), std::memory_order_release);
        }
        if (ending != alien::SongTakeCapture::notEnded) endSongTake(ending);
    }
    void endSongTake(int reason) noexcept {
        songTake->ended.store(reason, std::memory_order_relaxed);
        endRecording();
    }

    // --- Arrangement timeline --------------------------------------------------------
    // Each Session track and each rack lane plays at most one region at a time.
    // A lane remembers which region it started and the tick at which that changes
    // (the region ends, or the next one begins), so the per-sample cost is one
    // comparison per lane; looking regions up costs only at those moments.
    static constexpr int timelineFadeSamples = 64;     // about 1.5 ms: joining or leaving the middle of a waveform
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
        std::int64_t origin{};         // tick at which the clip's audioOffset plays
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
    void letGoOfReplacedAudio(std::uint64_t request) noexcept {
        for (std::size_t t = 0; t < boundSlots; ++t) { clearTrack(t, true); trackLanes[t].boundary = -1.0; }
        stopClipPlayers();
        audioClipMode.fill(false);
        for (std::size_t t = 0; t < sessionTracks; ++t) {
            drumSamplers[t].stop();
            for (int pad = 0; pad < alien::drumPadCount; ++pad)
                drumSamplers[t].setSample(pad, drumKits[t].samples[static_cast<std::size_t>(pad)].load());
        }
        rackPlayer.stop();
        releaseAnswered = request;
        audioReleaseDone.store(request, std::memory_order_release);
    }
    // T1-04 D16, audio thread, only while the transport is stopped (so no Song or Session clip is playing): the
    // controller wants to free audio no edit can bring back. This block has adopted the current Song snapshot
    // and drum pads, so what could still point into it is a clip player or tail left from before the stop, a
    // Song lane, a sounding drum voice or a Channel Rack sample voice. Those are stopped and cleared; synth notes
    // played live are left alone.
    void letGoOfEditedAudio(std::uint64_t request) noexcept {
        for (std::size_t t = 0; t < boundSlots; ++t) {
            const double boundary = trackLanes[t].boundary;
            trackLanes[t] = {};
            trackLanes[t].boundary = boundary;
        }
        stopClipPlayers();
        audioClipMode.fill(false);
        for (std::size_t t = 0; t < sessionTracks; ++t) {
            drumSamplers[t].stop();
            for (int pad = 0; pad < alien::drumPadCount; ++pad)
                drumSamplers[t].setSample(pad, drumKits[t].samples[static_cast<std::size_t>(pad)].load());
        }
        rackPlayer.stop();   // a Channel Rack sample re-decoded in place (no undo step) may still be ringing
        editedAnswered = request;
        editedAudioDone.store(request, std::memory_order_release);
    }
    void stopClipPlayers() noexcept {
        for (auto& player : audioPlayers) player.stop();
        for (auto& player : tailPlayers) player.stop();
        for (auto& tail : tails) tail = {};
    }
    void endTail(std::size_t track, bool hard) noexcept {
        if (!tails[track].active) return;
        if (hard) tailPlayers[track].stop();
        else { tailPlayers[track].release(timelineFadeSamples); tailPlayers[track].cancelPending(); }
        tails[track] = {};
    }
    // The audio region that ends where `region` starts on its track, if a crossfade can continue it.
    const alien::timeline::Region* crossfadePartner(std::size_t track, const alien::timeline::Region& region) const noexcept {
        for (const auto& r : song->timeline.regions)
            if (r.row == region.row && r.end() == region.start && !r.muted && r.fadeOut == 0
                && song->clipFor(r, track).audio != nullptr) return &r;
        return nullptr;
    }
    // Starts a crossfade's outgoing clip part-way through (the song started or jumped inside the crossfade).
    void startTail(std::size_t track, const alien::timeline::Region& region) noexcept {
        const auto* left = crossfadePartner(track, region);
        if (left == nullptr) return;
        const auto* audio = song->clipFor(*left, track).audio;
        if (audio->streamed() && (left->reversed || left->loopSource)) return;   // as startTrackRegion: no reverse/loop streaming
        auto& tail = tails[track];
        tail = {}; tail.active = true; tail.start = static_cast<double>(region.start);
        tail.end = static_cast<double>(region.start + region.crossfade); tail.gain = left->gain; tail.curve = region.crossfadeCurve;
        tail.audio = audio; tail.origin = left->start; tail.audioOffset = left->audioOffset;
        const double frame = tailFrame(tail, left->reversed);
        if (frame < 0.0 || frame >= static_cast<double>(audio->frames)) { tail = {}; return; }
        auto& player = tailPlayers[track];
        player.queue(audio, 1, frame);
        if (!player.launchPendingNow(sampleRate, frame, timelineFadeSamples, left->reversed, left->loopSource,
                                     left->audioOffset * audio->sampleRate) && player.hasPending()) tail.waiting = true;
    }
    double tailFrame(const CrossfadeTail& tail, bool reversed) const noexcept {
        const double seconds = tail.audioOffset + songTempo().secondsBetween(static_cast<double>(tail.origin), timelineTick);
        const double forward = seconds * tail.audio->sampleRate;
        return reversed ? static_cast<double>(tail.audio->frames - 1) - forward : forward;
    }
    // A crossfade ends where its outgoing side is silent; a streamed one that was not ready starts once it is.
    void advanceTail(std::size_t track, double at) noexcept {
        auto& tail = tails[track];
        if (!tail.active) return;
        if (at >= tail.end) { tailPlayers[track].stop(); tail = {}; return; }
        if (!tail.waiting) return;
        auto& player = tailPlayers[track];
        if (!player.hasPending()) { tail.waiting = false; return; }
        if (player.pendingReady() || player.pendingFailed()) {
            player.launchPendingNow(sampleRate, tailFrame(tail, false), timelineFadeSamples);
            if (!player.hasPending()) tail.waiting = false;
        }
    }
    static constexpr double timelinePrefetchSeconds = 0.25;   // how long before a streamed region starts its audio is requested
    static constexpr double timelineLaunchWindow = 1024.0;    // a buffered stream may start this many frames after the point it was asked for
    static constexpr double timelineCatchUpSeconds = 0.1, timelineMaxCatchUpSeconds = 1.6;
    // The region on `row` that covers the playhead, and the tick at which "what plays on this row" next changes.
    // `upcoming`, if given, is the first region on the row that starts after the playhead.
    const alien::timeline::Region* regionNow(int row, double& boundary, const alien::timeline::Region** upcoming = nullptr) const noexcept {
        const alien::timeline::Region* found = nullptr;
        const alien::timeline::Region* next = nullptr;
        const double at = timelineTick + tickEpsilon;
        boundary = std::numeric_limits<double>::infinity();
        for (const auto& r : song->timeline.regions) {
            if (r.row != row) continue;
            if (at >= static_cast<double>(r.start) && at < static_cast<double>(r.end())) {
                found = &r; boundary = std::min(boundary, static_cast<double>(r.end()));
            } else if (static_cast<double>(r.start) > at) {
                boundary = std::min(boundary, static_cast<double>(r.start));
                if (next == nullptr || r.start < next->start) next = &r;
            }
        }
        if (upcoming != nullptr) *upcoming = next;
        return found;
    }
    // T2-05: takes an audio loop capture the controller has stored, and ends one whose transport stopped, whose view
    // changed or that the controller cancelled.
    void adoptSessionLoop() noexcept {
        if (loopTake == nullptr) {
            loopTake = sessionLoop.exchange(nullptr, std::memory_order_acq_rel);
            if (loopTake != nullptr) { loopTake->sinceStart = 0; loopTake->written = 0; loopTake->playing = false; loopTake->finishAt = -1; }
        }
        if (loopTake == nullptr) return;
        const bool valid = loopTake->clip != nullptr && loopTake->track >= 0 && static_cast<std::size_t>(loopTake->track) < boundSlots;
        if (!valid || loopTake->cancelRequested.load(std::memory_order_relaxed) || !playing.load(std::memory_order_relaxed) || patternMode.load() != 1) {
            if (loopTake->overdub()) { endSessionOverdub(false); return; }
            // A loop already playing keeps playing; only the recording ends.
            loopTake->state.store(loopTake->playing && loopTake->written >= loopTake->clip->frames ? alien::SessionLoopCapture::done
                                                                                                    : alien::SessionLoopCapture::cancelled, std::memory_order_release);
            loopTake = nullptr;
        }
    }
    // T2-05: one sample of an audio loop recording: it begins on a launch boundary, writes the track's input (after the
    // latency) until the loop is full, and on the boundary where the loop ends starts playing the clip as a loop.
    void recordSessionLoop(int i, int offset) noexcept {
        if (loopTake->overdub()) { overdubSessionLoop(i, offset); return; }
        auto& take = *loopTake;
        auto& clip = *take.clip;
        if (take.state.load(std::memory_order_relaxed) == alien::SessionLoopCapture::waiting) {
            if (!rolls[0].launchBoundaryDue(take.quantization)) return;
            take.state.store(alien::SessionLoopCapture::recording, std::memory_order_relaxed);
        }
        if (take.sinceStart >= take.latency && take.written < clip.frames) {
            const float* left = inputChannel(take.input);
            const float* right = take.stereo ? inputChannel(take.input + 1) : nullptr;
            const float l = left != nullptr ? left[offset + i] : 0.0f;
            clip.left[take.written] = std::isfinite(l) ? l : 0.0f;
            if (take.stereo) { const float r = right != nullptr ? right[offset + i] : l; clip.right[take.written] = std::isfinite(r) ? r : 0.0f; }
            ++take.written;
        }
        ++take.sinceStart;
        const auto track = static_cast<std::size_t>(take.track);
        if (!take.playing && take.sinceStart >= static_cast<std::int64_t>(clip.frames)) {
            // The loop is as long as it should be: it plays on from here, while the last few frames are still written.
            audioPlayers[track].queue(&clip, take.quantization);
            if (audioPlayers[track].launchPendingNow(sampleRate, 0.0, 0, false, true)) audioClipMode[track] = true;
            recordedLoopScene[track] = take.scene;
            take.playing = true;
        }
        if (take.playing && take.written >= clip.frames) {
            take.state.store(alien::SessionLoopCapture::done, std::memory_order_release);
            loopTake = nullptr;
        }
    }
    // T2-05 overdub: ends the capture. One that did not finish puts the source loop back where the copy was playing.
    void endSessionOverdub(bool finished) noexcept {
        auto& take = *loopTake;
        if (!finished && take.playing && take.track >= 0 && static_cast<std::size_t>(take.track) < sessionTracks)
            audioPlayers[static_cast<std::size_t>(take.track)].replaceActive(take.clip.get(), take.source.get());
        take.state.store(finished ? alien::SessionLoopCapture::done : alien::SessionLoopCapture::cancelled, std::memory_order_release);
        loopTake = nullptr;
    }
    // T2-05 overdub: one sample. On the launch boundary the copy takes the source's place; from then on the input is
    // added to it at the frame heard when it was played (the device latency earlier), for one pass of the loop.
    void overdubSessionLoop(int i, int offset) noexcept {
        auto& take = *loopTake;
        auto& clip = *take.clip;
        auto& player = audioPlayers[static_cast<std::size_t>(take.track)];
        if (take.state.load(std::memory_order_relaxed) == alien::SessionLoopCapture::waiting) {
            if (take.finishRequested.load(std::memory_order_relaxed)) { endSessionOverdub(false); return; }   // before it began
            if (!rolls[0].launchBoundaryDue(take.quantization)) return;
            const double at = player.position();
            if (!player.replaceActive(take.source.get(), &clip) || !(at >= 0.0)) { endSessionOverdub(false); return; }
            take.playing = true;
            take.startFrame = static_cast<std::size_t>(at) % clip.frames;
            take.state.store(alien::SessionLoopCapture::recording, std::memory_order_relaxed);
        }
        if (player.playingClip() != &clip) { endSessionOverdub(false); return; }   // the track moved on
        // Overdub until stopped (part 4): once asked to stop, the input heard up to that moment still arrives for the
        // device latency, so the writing ends that much later. Nothing written yet keeps nothing.
        if (take.continuous && take.finishAt < 0 && take.finishRequested.load(std::memory_order_relaxed))
            take.finishAt = take.sinceStart + take.latency;
        if (take.finishAt >= 0 && take.sinceStart >= take.finishAt) { endSessionOverdub(take.written > 0); return; }
        if (take.sinceStart >= take.latency && (take.continuous || take.written < clip.frames)) {
            const float* left = inputChannel(take.input);
            const float* right = take.stereo ? inputChannel(take.input + 1) : nullptr;
            float l = left != nullptr ? left[offset + i] : 0.0f;
            float r = right != nullptr ? right[offset + i] : l;
            l = std::isfinite(l) ? l : 0.0f; r = std::isfinite(r) ? r : 0.0f;
            const auto frame = (take.startFrame + take.written) % clip.frames;
            if (clip.channels == 2) { clip.left[frame] += l; clip.right[frame] += r; }
            else clip.left[frame] += take.stereo ? 0.5f * (l + r) : l;
            ++take.written;
        }
        ++take.sinceStart;
        if (!take.continuous && take.written >= clip.frames) endSessionOverdub(true);
    }
    // Stops everything a track is playing for the timeline. A hard cut also silences
    // the voices' release tails, as when the playhead jumps somewhere else.
    void clearTrack(std::size_t track, bool hard) noexcept {
        auto send = PatternSend{this, track};
        rolls[track].stop(send);
        endTail(track, hard);
        if (hard) { audioPlayers[track].stop(); trackSynths[track].allSoundOff(); drumSamplers[track].stop(0); }
        else {
            audioPlayers[track].release(timelineFadeSamples);
            if (trackLanes[track].audioWaiting) audioPlayers[track].cancelPending();   // its audio never started
        }
        audioClipMode[track] = false;
        const double boundary = trackLanes[track].boundary;
        trackLanes[track] = {};
        trackLanes[track].boundary = boundary;
    }
    // A track slot leaving use (T1-04 C), in the last block it is processed: its notes end, its clips and rack
    // occurrence stop, and its voices are cut.
    void releaseTrackSlot(std::size_t track) noexcept {
        rolls[track].unload(PatternSend{this, track});
        endTail(track, true); audioPlayers[track].stop(); audioClipMode[track] = false; trackLanes[track] = {};
        trackSynths[track].allSoundOff(); drumSamplers[track].stop();
        if (plugins->hasInstrument(track)) plugins->silence(track);
        const int slot = static_cast<int>(track + 1);   // its rack occurrence stops at the next launch boundary
        if (rackPlayer.playingClip(slot) != 0 || rackPlayer.waitingClip(slot) != alien::rack::RackPlayer::noLaunchRequest)
            requestedTrackRackClip[track].store(0);
        sceneTrackRackClip[track].store(alien::rack::RackPlayer::noLaunchRequest);
    }
    void startTrackRegion(std::size_t track, const alien::timeline::Region& region) noexcept {
        auto send = PatternSend{this, track};
        const auto& clip = song->clipFor(region, track);
        const double into = std::max(0.0, timelineTick - static_cast<double>(region.start));
        auto& lane = trackLanes[track];
        lane.active = true; lane.source = region.source; lane.clip = region.clip; lane.start = region.start; lane.end = region.end();
        lane.offset = region.offset; lane.audioOffset = region.audioOffset; lane.gain = region.gain;
        lane.fadeIn = region.fadeIn; lane.fadeOut = region.fadeOut; lane.loopSource = region.loopSource; lane.reversed = region.reversed; lane.audio = clip.audio;
        lane.fadeInCurve = region.fadeInCurve; lane.fadeOutCurve = region.fadeOutCurve; lane.crossfadeCurve = region.crossfadeCurve;
        lane.crossfade = clip.audio != nullptr ? region.crossfade : 0;
        if (clip.audio != nullptr && region.crossfade > 0 && !tails[track].active && into < static_cast<double>(region.crossfade))
            startTail(track, region);
        if (clip.audio != nullptr) {
            // DiskAudioStream currently reads forward. Older or externally edited projects may
            // nevertheless contain these flags, so keep their audio audible as a forward one-shot
            // until reverse/loop-aware streaming is available.
            const bool reverse = region.reversed && !clip.audio->streamed();
            const bool loopSource = region.loopSource && !clip.audio->streamed();
            lane.reversed = reverse; lane.loopSource = loopSource;
            const double seconds = region.audioOffset
                + songTempo().secondsBetween(static_cast<double>(region.start), static_cast<double>(region.start) + into);
            const double forwardFrame = seconds * clip.audio->sampleRate;
            const double startFrame = reverse ? static_cast<double>(clip.audio->frames - 1) - forwardFrame : forwardFrame;
            if (startFrame >= 0.0 && startFrame < static_cast<double>(clip.audio->frames)) {
                auto& player = audioPlayers[track];
                // A streamed clip asked for ahead of time is ready now; one that is not waits, and
                // starts where the song has got to by then, so it stays in time.
                if (!player.pendingMatches(clip.audio, startFrame, timelineLaunchWindow)) player.queue(clip.audio, 1, startFrame);
                if (!player.launchPendingNow(sampleRate, startFrame, timelineFadeSamples, reverse, loopSource,
                                             region.audioOffset * clip.audio->sampleRate) && player.hasPending()) lane.audioWaiting = true;
            }
            audioClipMode[track] = true;
        } else {
            lane.midi = rolls[track].startAt(*clip.pattern, region.ownsClip() ? -1 : region.source,
                (static_cast<double>(region.offset) + into) / alien::timeline::ticksPerStep, send);
        }
    }
    // Makes the track play what the timeline says belongs at the playhead, changing
    // only what differs from what it is already playing.
    void syncTrack(std::size_t track) noexcept {
        const alien::timeline::Region* upcoming = nullptr;
        syncTrackNow(track, upcoming);
        noteUpcoming(trackLanes[track], track, upcoming);
    }
    // Remembers the next region on a track if its audio streams from disk, so that audio can be requested a moment early.
    void noteUpcoming(TimelineLane& lane, std::size_t track, const alien::timeline::Region* next) noexcept {
        lane.nextAudio = nullptr; lane.prefetchAt = -1.0; lane.prefetched = false;
        if (next == nullptr || next->muted) return;
        const auto& clip = song->clipFor(*next, track);
        if (clip.audio == nullptr || !clip.audio->streamed()) return;
        lane.nextAudio = clip.audio; lane.nextAudioOffset = next->audioOffset;
        lane.prefetchAt = songTempo().tickAfter(static_cast<double>(next->start), -timelinePrefetchSeconds);
    }
    void prefetchNext(std::size_t track) noexcept {
        auto& lane = trackLanes[track];
        lane.prefetched = true;
        const double startFrame = lane.nextAudioOffset * lane.nextAudio->sampleRate;
        if (lane.audioWaiting || startFrame >= static_cast<double>(lane.nextAudio->frames)) return;
        if (!audioPlayers[track].pendingMatches(lane.nextAudio, startFrame)) audioPlayers[track].queue(lane.nextAudio, 1, startFrame);
    }
    // A streamed region whose audio was not buffered when it began. Once the stream is ready the audio starts where
    // the song has got to, so it stays in time. If the song has moved on too far for what was buffered, the stream is
    // asked again for a point just ahead of the song and starts when the song gets there.
    void launchWaiting(std::size_t track) noexcept {
        auto& lane = trackLanes[track];
        auto& player = audioPlayers[track];
        if (!player.hasPending() || lane.audio == nullptr) { lane.audioWaiting = false; return; }
        const double into = std::max(0.0, timelineTick - static_cast<double>(lane.start));
        const double frames = static_cast<double>(lane.audio->frames);
        const double startFrame = (lane.audioOffset
            + songTempo().secondsBetween(static_cast<double>(lane.start), static_cast<double>(lane.start) + into)) * lane.audio->sampleRate;
        if (startFrame >= frames) { player.cancelPending(); lane.audioWaiting = false; return; }
        const double ahead = startFrame - player.pendingStartFrame();
        if (ahead < -0.5) return;                                   // asked for a moment ahead of the song: not due yet
        if (ahead <= timelineLaunchWindow) {
            if (player.pendingReady() || player.pendingFailed()) {
                player.launchPendingNow(sampleRate, startFrame, timelineFadeSamples);
                if (!player.hasPending()) lane.audioWaiting = false;   // started, or the stream failed
            }
            return;
        }
        lane.lead = std::clamp(lane.lead * 2.0, timelineCatchUpSeconds, timelineMaxCatchUpSeconds);
        const double target = startFrame + lane.lead * lane.audio->sampleRate;
        if (target >= frames) { player.cancelPending(); lane.audioWaiting = false; return; }   // the clip would be over by then
        player.queue(lane.audio, 1, target);
    }
    void syncTrackNow(std::size_t track, const alien::timeline::Region*& upcoming) noexcept {
        auto& lane = trackLanes[track];
        const auto* region = regionNow(static_cast<int>(track), lane.boundary, &upcoming);
        if (region != nullptr && region->muted) region = nullptr;
        if (region == nullptr) {
            if (lane.active) clearTrack(track, false);
            return;
        }
        const auto& clip = song->clipFor(*region, track);
        // The same content keeps playing through any edit that does not move it: a region made longer or
        // shorter, or trimmed at the front, is the same sound starting or stopping elsewhere.
        const bool effectiveReversed = region->reversed && (clip.audio == nullptr || !clip.audio->streamed());
        const bool effectiveLoopSource = region->loopSource && (clip.audio == nullptr || !clip.audio->streamed());
        const bool same = lane.active && lane.source == region->source && lane.clip == region->clip && lane.audio == clip.audio
            && lane.reversed == effectiveReversed && lane.loopSource == effectiveLoopSource
            && sameOrigin(lane, *region, clip.audio != nullptr);
        if (same) {
            lane.start = region->start; lane.end = region->end(); lane.offset = region->offset; lane.audioOffset = region->audioOffset;
            lane.gain = region->gain; lane.fadeIn = region->fadeIn; lane.fadeOut = region->fadeOut;
            lane.fadeInCurve = region->fadeInCurve; lane.fadeOutCurve = region->fadeOutCurve; lane.crossfadeCurve = region->crossfadeCurve;
            if (tails[track].active) tails[track].curve = region->crossfadeCurve;
            lane.loopSource = effectiveLoopSource; lane.reversed = effectiveReversed;
            lane.crossfade = clip.audio != nullptr ? region->crossfade : 0;
            if (tails[track].active) {
                if (lane.crossfade == 0 || static_cast<double>(region->start) != tails[track].start) endTail(track, false);
                else tails[track].end = static_cast<double>(region->start + lane.crossfade);
            }
            // Edited notes join the clip that is playing; a different loop length changes what the position means, so that restarts.
            if (lane.midi) {
                auto send = PatternSend{this, track};
                if (clip.pattern->loopSteps == rolls[track].loopLengthSteps()) rolls[track].updatePattern(*clip.pattern, send);
                else { clearTrack(track, false); startTrackRegion(track, *region); }
            }
            return;
        }
        const bool replacesAudio = clip.audio != nullptr;
        // Reaching a crossfade: the clip that is ending plays on, on the tail player, while this one comes in.
        const bool crossing = replacesAudio && region->crossfade > 0 && lane.active && lane.audio != nullptr && !lane.audioWaiting
            && lane.end == region->start && lane.fadeOut == 0 && timelineTick < static_cast<double>(region->start + region->crossfade);
        endTail(track, false);
        if (crossing && audioPlayers[track].handOffActive(tailPlayers[track])) {
            auto& tail = tails[track];
            tail.active = true; tail.start = static_cast<double>(region->start);
            tail.end = static_cast<double>(region->start + region->crossfade); tail.gain = lane.gain; tail.curve = region->crossfadeCurve;
            tail.audio = lane.audio; tail.origin = lane.start; tail.audioOffset = lane.audioOffset;
        }
        if (lane.active || audioPlayers[track].isPlaying()) {
            // A new audio region replaces the old one at once; anything else lets it fade.
            auto send = PatternSend{this, track};
            rolls[track].stop(send);
            if (!replacesAudio) {
                audioPlayers[track].release(timelineFadeSamples);
                if (lane.audioWaiting) audioPlayers[track].cancelPending();
            }
        }
        const double boundary = lane.boundary;
        lane = {}; lane.boundary = boundary;
        audioClipMode[track] = false;
        startTrackRegion(track, *region);
    }
    // Whether `region` places its content where the lane already has it: the same origin, however much of it is shown.
    bool sameOrigin(const TimelineLane& lane, const alien::timeline::Region& region, bool audio) const noexcept {
        if (!audio) return region.start - region.offset == lane.start - lane.offset;
        // The source second at the region's start is where the lane's audio has got to there (within half a tick).
        const auto map = songTempo();
        const double apart = map.secondsBetween(static_cast<double>(lane.start), static_cast<double>(region.start))
            - (region.audioOffset - lane.audioOffset);
        return std::abs(apart) < alien::timeline::secondsForTicks(0.5, map.tempoAt(static_cast<double>(region.start)));
    }
    double rackStepTick(std::int64_t n) const noexcept {
        const double swing = std::clamp(static_cast<double>(rackSnapshot->swing), 0.0, 1.0);
        return static_cast<double>(n) * alien::timeline::ticksPerStep + ((n & 1) != 0 ? swing * 0.5 * alien::timeline::ticksPerStep : 0.0);
    }
    void syncRackLane(int index) noexcept {
        auto& lane = rackLaneState[static_cast<std::size_t>(index)];
        const auto* region = regionNow(alien::timeline::rackRowBase + index, lane.boundary);
        if (region != nullptr && region->muted) region = nullptr;
        if (region == nullptr) { const double boundary = lane.boundary; lane = {}; lane.boundary = boundary; return; }
        const int source = region->rackClip != 0 ? rackSnapshot->indexOfClip(region->rackClip) : region->source;
        if (lane.active && lane.clip == region->id && lane.rackClip == region->rackClip
            && (region->rackClip != 0 || lane.source == source) && region->start - region->offset == lane.start - lane.offset) {
            lane.source = source;
            lane.start = region->start; lane.end = region->end(); lane.offset = region->offset;   // trimmed or stretched, not moved
            return;
        }
        const double boundary = lane.boundary;
        lane = {}; lane.boundary = boundary;
        lane.active = true; lane.source = source; lane.rackClip = region->rackClip; lane.start = region->start; lane.end = region->end();
        lane.offset = region->offset; lane.clip = region->id;
        // The first step whose hit has not happened yet.
        const double content = std::max(0.0, timelineTick - static_cast<double>(region->start)) + static_cast<double>(region->offset);
        lane.nextStep = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::floor(content / alien::timeline::ticksPerStep)) - 1);
        const auto* pattern = rackSnapshot->pattern(lane.source);
        const bool hasNotes = pattern && std::any_of(pattern->notes.begin(), pattern->notes.end(), [](const auto& row) { return row != nullptr; });
        if (hasNotes) {
            while (rackStepTick(lane.nextStep) + alien::timeline::ticksPerStep <= content - 1.0e-6) ++lane.nextStep;
        }
        else while (rackStepTick(lane.nextStep) < content - 1.0e-6) ++lane.nextStep;
    }
    void fireRackSteps(int sample) noexcept {
        for (std::size_t index = 0; index < rackLaneState.size(); ++index) {
            auto& lane = rackLaneState[index];
            const auto id = lane.active ? lane.clip : 0;
            const auto source = lane.active && rackSnapshot->pattern(lane.source) ? rackSnapshot->clips[static_cast<std::size_t>(lane.source)] : 0;
            const auto origin = lane.start - lane.offset;
            const int instance = alien::rack::RackPlayer::launchSlots + static_cast<int>(index);
            if (rackLaneReset[index] || rackInstanceRegion[index] != id || rackInstanceSource[index] != source || rackInstanceOrigin[index] != origin) {
                rackHits[static_cast<std::size_t>(rackHitCount++)] = {sample, -1, 0, 0, 0, instance, true};
                rackLaneReset[index] = false; rackInstanceRegion[index] = id; rackInstanceSource[index] = source; rackInstanceOrigin[index] = origin;
            }
            if (!lane.active) continue;
            const double content = timelineTick - static_cast<double>(lane.start) + static_cast<double>(lane.offset);
            const auto noteEnd = song->timeline.loopEnabled && loopArmed ? std::min(lane.end, song->timeline.loopEnd) : lane.end;
            for (int guard = 0; guard < 4 && content >= rackStepTick(lane.nextStep) - 1.0e-9; ++guard) {
                const double hitTick = static_cast<double>(lane.start - lane.offset) + rackStepTick(lane.nextStep);
                if (hitTick >= static_cast<double>(lane.end)) break;    // swing pushed it past the end of the region
                const auto* pattern = rackSnapshot->pattern(lane.source);
                if (pattern != nullptr && rackHitCount < static_cast<int>(rackHits.size()))
                    rackHits[static_cast<std::size_t>(rackHitCount++)] = {sample, lane.source, static_cast<int>(lane.nextStep % pattern->length),
                        std::max<std::int64_t>(1, static_cast<std::int64_t>(std::ceil((static_cast<double>(noteEnd) - timelineTick) / timelineRate))),
                        timelineTick - hitTick > timelineRate + 1.0e-8
                            ? std::max<std::int64_t>(0, std::llround((timelineTick - hitTick) / timelineRate)) : 0,
                        instance, false, alien::timeline::ticksPerStep / timelineRate, lane.nextStep / pattern->length};
                ++lane.nextStep;
            }
        }
    }
    // Puts the playhead at `tick` and makes every lane catch up there on the next
    // sample. `hard` (the user jumped) silences what was sounding; a loop wrap
    // lets release tails ring.
    void seekTimeline(double tick, bool hard) noexcept {
        if (hard) {
            samplePreview.cancelAligned();
            for (auto& output : midiOutputs) output.reset();
        }
        setTimelineTick(std::max(0.0, tick));
        loopArmed = timelineTick < static_cast<double>(song->timeline.loopEnd);
        for (std::size_t t = 0; t < boundSlots; ++t) { clearTrack(t, hard); trackLanes[t].boundary = -1.0; }   // look again at the new place
        for (auto& lane : rackLaneState) lane = {};
        rackLaneReset.fill(true);
        if (hard) rackPlayer.stop();
    }
    // The timeline changed while the song plays: every lane looks again.
    void resyncTimeline() noexcept {
        loopArmed = timelineTick < static_cast<double>(song->timeline.loopEnd);
        for (auto& lane : trackLanes) lane.boundary = -1.0;
        for (auto& lane : rackLaneState) lane.boundary = -1.0;
    }
    // One sample of the song: wraps at the loop, brings every lane up to date when
    // the playhead reaches one of its boundaries, and advances. False at the end.
    bool timelineSample(int sample) noexcept {
        const auto& tl = song->timeline;
        const double now = timelineTick + tickEpsilon;
        if (tl.loopEnabled && loopArmed && now >= static_cast<double>(tl.loopEnd)) {
            for (auto& output : midiOutputs) output.reset();
            seekTimeline(static_cast<double>(tl.loopStart) + std::max(0.0, timelineTick - static_cast<double>(tl.loopEnd)), false);
        }
        if (timelineTick + tickEpsilon >= std::min(static_cast<double>(tl.length()), timelineStopAt)) return false;
        automationTicks[static_cast<std::size_t>(sample)] = timelineTick;
        const double at = timelineTick + tickEpsilon;
        for (std::size_t t = 0; t < blockTracks; ++t)
            if (at >= trackLanes[t].boundary) syncTrack(t);
        for (int l = 0; l < alien::timeline::rackLanes; ++l)
            if (at >= rackLaneState[static_cast<std::size_t>(l)].boundary) syncRackLane(l);
        for (std::size_t t = 0; t < blockTracks; ++t) {
            auto& lane = trackLanes[t];
            if (lane.audioWaiting) launchWaiting(t);
            advanceTail(t, at);
            if (lane.nextAudio != nullptr && !lane.prefetched && at >= lane.prefetchAt) prefetchNext(t);
        }
        for (std::size_t t = 0; t < blockTracks; ++t)
            if (trackLanes[t].midi) rolls[t].nextSample(PatternSend{this, t});
        fireRackSteps(sample);
        // The playhead is a base plus a whole number of samples at the current rate, not a running
        // sum, so it stays exact however long the song plays.
        const double previous = timelineTick;
        timelineTick = timelineSegmentBase + static_cast<double>(++timelineSegmentSamples) * timelineRate;
        if (timelineTick >= timelineNextTempo) crossTempoChange(previous);
        return true;
    }
    // The playhead passed a tempo change during the last sample. The part of that sample after the
    // change runs at the new tempo and a new segment starts there, so the position stays exact and
    // does not depend on the block size. MIDI clips finish their current sixteenth at the new tempo.
    void crossTempoChange(double previous) noexcept {
        const auto map = songTempo();
        double at = timelineNextTempo;
        double left = std::clamp(1.0 - (at - previous) / timelineRate, 0.0, 1.0);   // of the sample, after the change
        for (int guard = 0; guard < 64; ++guard) {
            const double rate = rateForTempo(map.tempoAt(at));
            const double next = map.nextChange(at);
            if (at + left * rate < next || guard == 63) { setTimelineTick(at + left * rate); break; }
            left -= (next - at) / rate; at = next;
        }
        const double tempo = map.tempoAt(timelineTick);
        for (std::size_t t = 0; t < blockTracks; ++t) if (trackLanes[t].midi) rolls[t].retime(tempo);
    }
    // The song's tempo map: the snapshot's tempo changes after the live project tempo.
    alien::timeline::TempoMap songTempo() const noexcept {
        return {song->timeline.tempoChanges, static_cast<double>(bpm.load())};
    }
    double rateForTempo(double tempo) const noexcept {
        return sampleRate > 0.0 ? tempo * static_cast<double>(alien::timeline::ticksPerBeat) / (sampleRate * 60.0) : 0.0;
    }
    double songRate(double tick) const noexcept { return rateForTempo(songTempo().tempoAt(tick)); }
    // The tempo the click and count-in run at: the song's where the playhead is in the Song view, else the project's.
    double clockTempo(int mode) const noexcept { return mode == 2 ? songTempo().tempoAt(timelineTick) : static_cast<double>(bpm.load()); }
    void setTimelineTick(double tick) noexcept {
        timelineTick = timelineSegmentBase = tick;
        timelineSegmentSamples = 0;
        timelineRate = songRate(tick);
        timelineNextTempo = songTempo().nextChange(tick);
    }
    void stopMidiDrums() noexcept {
        for (std::size_t t=0;t<sessionTracks;++t) if (plugins->hasInstrument(t)) plugins->silence(t,1);
        for (auto& sampler : drumSamplers) for (int channel = 1; channel <= 16; ++channel) sampler.stop(channel + 8);
    }
    // --- Recording --------------------------------------------------------------
    // Where the clip on `track` is right now, moved earlier by the output delay
    // plus the user's offset, as a loop pass and a tick inside the loop.
    alien::RecordPosition recordPositionNow(std::size_t track) const noexcept {
        const auto& roll = rolls[track];
        const int loopTicks = roll.loopLengthSteps() * alien::PianoRollPattern::ticksPerStep;
        const double steps = roll.positionStep();
        const double ticks = steps < 0.0 ? 0.0 : steps * alien::PianoRollPattern::ticksPerStep;
        const double delaySamples = deviceLatencySamples.load(std::memory_order_relaxed)
            + recording.latencyOffsetMs.load(std::memory_order_relaxed) * sampleRate / 1000.0;
        const auto shift = std::llround(delaySamples * alien::ticksPerSample(bpm.load(), sampleRate));
        return alien::recordPosition(roll.cycleCount(), ticks, shift, loopTicks);
    }
    bool validRecordingTarget(int track, int scene) const noexcept {
        return track >= 0 && track < std::clamp(activeTracks.load(std::memory_order_relaxed), 1, static_cast<int>(sessionTracks))
            && scene >= 0 && scene < alien::maxSessionScenes;
    }
    void pushRecordEvent(alien::RecordEventKind kind, int note, float velocity, int channel = 0,
                         const alien::RecordEvent* expression = nullptr) noexcept {
        const int target = recording.targetTrack.load(std::memory_order_relaxed);
        const bool validTarget = target >= 0 && target < static_cast<int>(sessionTracks);
        if (!validTarget && kind != alien::RecordEventKind::end && kind != alien::RecordEventKind::refused) return;
        // A refused take still reports its end so the GUI is never left waiting.
        const auto position = validTarget && static_cast<std::size_t>(target) < boundSlots
            ? recordPositionNow(static_cast<std::size_t>(target)) : alien::RecordPosition{};
        alien::RecordEvent event{kind, static_cast<std::uint8_t>(std::clamp(note, 0, 127)), velocity, position.cycle, position.tick,
                                 recording.take.load(std::memory_order_relaxed), static_cast<std::uint8_t>(std::clamp(channel, 0, 16))};
        if (expression != nullptr) { event.bendCents = expression->bendCents; event.pressure = expression->pressure; event.slide = expression->slide; }
        recording.events.push(event);
    }
    // MIDI-08 part 2: while a MIDI take records with live MPE on, each channel's bend, pressure and slide, sent to the
    // recorder at most once a block for each channel that changed (so a busy controller cannot flood the ring).
    void noteExpressionChange(int channel, int controller, int value) noexcept {
        if (channel < 0 || channel > 15 || !mpeMode.load(std::memory_order_relaxed)) return;
        auto& c = expressionNow[static_cast<std::size_t>(channel + 1)];
        if (controller == 128) c.bendCents = static_cast<std::int16_t>(std::lround((std::clamp(value, 0, 16383) - 8192) * 4800.0 / 8192.0));
        else if (controller == 129) c.pressure = static_cast<std::uint8_t>(std::clamp(value, 0, 127));
        else if (controller == 74) c.slide = static_cast<std::uint8_t>(std::clamp(value, 0, 127));
        else return;
        expressionChanged |= 1u << channel;
    }
    void flushExpressionChanges() noexcept {
        if (expressionChanged == 0) return;
        const auto changed = expressionChanged; expressionChanged = 0;
        if (recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::recording) return;
        const int target = recording.targetTrack.load(std::memory_order_relaxed);
        if (!validRecordingTarget(target, recording.targetScene.load(std::memory_order_relaxed))) return;
        for (int channel = 1; channel <= 16; ++channel)
            if ((changed >> (channel - 1)) & 1u)
                pushRecordEvent(alien::RecordEventKind::expression, 0, 0.0f, channel, &expressionNow[static_cast<std::size_t>(channel)]);
    }
    // Only notes played while the chosen clip is the one actually looping on its
    // track are captured, so they always line up with that clip.
    void captureNote(int note, float velocity, int channel = 0) noexcept {
        if (note < 0 || note > 127 || recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::recording) return;
        const int target = recording.targetTrack.load(std::memory_order_relaxed);
        const int scene = recording.targetScene.load(std::memory_order_relaxed);
        if (!validRecordingTarget(target, scene)) return;
        const auto& roll = rolls[static_cast<std::size_t>(target)];
        if (!roll.isRunning() || roll.activeClipIndex() != scene) return;
        // Loop recording: a note struck after the last pass is not kept (its note-off still goes, to close a held note).
        if (velocity > 0) {
            const int passes = recording.passes.load(std::memory_order_relaxed), first = recording.firstCycle.load(std::memory_order_relaxed);
            if (passes > 0 && (first < 0 || recordPositionNow(static_cast<std::size_t>(target)).cycle >= first + passes)) return;
        }
        pushRecordEvent(velocity > 0 ? alien::RecordEventKind::noteOn : alien::RecordEventKind::noteOff, note, velocity, channel);
    }
    void endRecording() noexcept {
        if (recording.audioTake.load(std::memory_order_relaxed)
            && songTake->ended.load(std::memory_order_relaxed) == alien::SongTakeCapture::notEnded)
            songTake->ended.store(alien::SongTakeCapture::stopped, std::memory_order_relaxed);
        pushRecordEvent(alien::RecordEventKind::end, 0, 0.0f);
        recording.phase.store(alien::RecordControls::idle);
        recording.firstCycle.store(-1, std::memory_order_relaxed);
        recording.targetTrack.store(-1, std::memory_order_relaxed);
        recording.targetScene.store(-1, std::memory_order_relaxed);
    }
    void resetRecordingForDeviceChange() noexcept {
        const bool pending = recording.startRequested.exchange(false);
        recording.stopRequested.store(false, std::memory_order_relaxed);
        if (recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::idle) endRecording();
        else if (pending) {
            pushRecordEvent(alien::RecordEventKind::refused, 0, 0.0f);
            recording.targetTrack.store(-1, std::memory_order_relaxed);
            recording.targetScene.store(-1, std::memory_order_relaxed);
        } else {
            recording.targetTrack.store(-1, std::memory_order_relaxed);
            recording.targetScene.store(-1, std::memory_order_relaxed);
        }
        recording.phase.store(alien::RecordControls::idle, std::memory_order_relaxed);
    }
    void beginRecording() noexcept {
        if (recording.phase.load() != alien::RecordControls::idle) return; // a take is already running
        recording.firstCycle.store(-1, std::memory_order_relaxed);
        const int track = recording.targetTrack.load(), scene = recording.targetScene.load();
        const bool audio = recording.audioTake.load();
        if (audio) {
            // A Song-view take: the song must be what plays, and at least one armed track must have a sink.
            if (patternMode.load() != 2 || !songTake->anySink()) {
                pushRecordEvent(alien::RecordEventKind::refused, 0, 0.0f);
                return;
            }
            songTake->resetReport();
            songTake->latencySamples.store(deviceInputLatencySamples.load() + deviceLatencySamples.load());
            songTakeLastTick = -1.0;
        } else if (!validRecordingTarget(track, scene) || patternMode.load() != 1) {
            pushRecordEvent(alien::RecordEventKind::refused, 0, 0.0f); // tells the GUI the request was refused
            recording.targetTrack.store(-1, std::memory_order_relaxed);
            recording.targetScene.store(-1, std::memory_order_relaxed);
            return;
        }
        const int bars = std::clamp(recording.countInBars.load(), 0, alien::RecordSettings::maxCountInBars);
        if (playing.load()) {
            recording.phase.store(alien::RecordControls::recording);
        } else if (bars > 0) {
            // Counted in the bars of the meter where the song starts recording (4/4 outside the Song view).
            const auto meter = patternMode.load() == 2 ? song->timeline.meterMap().barAt(timelineStart).meter : alien::timeline::Meter{};
            countInBeatQuarters = static_cast<double>(meter.beatTicks()) / alien::timeline::ticksPerBeat;
            countInNumerator = meter.numerator;
            countInBeats = 0; countInTotalBeats = bars * static_cast<double>(meter.barTicks()) / alien::timeline::ticksPerBeat; lastClickBeat = -1;
            recording.phase.store(alien::RecordControls::countIn);
        } else {
            recording.phase.store(alien::RecordControls::recording);
            playing.store(true);
        }
    }
    void handleRecording() noexcept {
        const bool stopAsked = recording.stopRequested.exchange(false);
        const bool startAsked = recording.startRequested.exchange(false);
        // Start first: a stop that arrives in the same block ends the take it just began.
        if (startAsked) beginRecording();
        if (stopAsked && recording.phase.load() != alien::RecordControls::idle) endRecording();
        const int phase = recording.phase.load();
        if (phase == alien::RecordControls::countIn && countInBeats >= countInTotalBeats - 1.0e-6) {
            recording.phase.store(alien::RecordControls::recording);
            lastClickBeat = -1; // the first beat of playback is an accented click
            playing.store(true);
        } else if (phase != alien::RecordControls::idle && patternMode.load() != (recording.audioTake.load() ? 2 : 1)) {
            endRecording(); // the view changed to one that does not play what the take records over
        } else if (phase == alien::RecordControls::recording && !playing.load()) {
            endRecording(); // playback was stopped
        } else if (phase == alien::RecordControls::recording && !recording.audioTake.load(std::memory_order_relaxed)) {
            loopRecordingPass();
        }
    }
    // Loop recording (T2-05): once the clip is looping, note the first pass that starts at its loop's start (the one
    // now, if the clip has only just begun), and end the take when `passes` passes have played.
    void loopRecordingPass() noexcept {
        const int passes = recording.passes.load(std::memory_order_relaxed);
        const int target = recording.targetTrack.load(std::memory_order_relaxed), scene = recording.targetScene.load(std::memory_order_relaxed);
        if (passes <= 0 || !validRecordingTarget(target, scene)) return;
        const auto& roll = rolls[static_cast<std::size_t>(target)];
        if (!roll.isRunning() || roll.activeClipIndex() != scene) return;
        const int cycle = static_cast<int>(roll.cycleCount());
        int first = recording.firstCycle.load(std::memory_order_relaxed);
        if (first < 0) {
            first = roll.positionStep() < 1.0 ? cycle : cycle + 1;
            recording.firstCycle.store(first, std::memory_order_relaxed);
        }
        if (cycle >= first + passes) endRecording();
    }
    int samplesUntilCountInEnds() const noexcept {
        if (recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::countIn) return std::numeric_limits<int>::max();
        const double perSample = clockTempo(patternMode.load()) / (sampleRate * 60.0);
        const double left = countInTotalBeats - countInBeats;
        if (!(perSample > 0.0) || left <= 0.0) return 1;
        return static_cast<int>(std::clamp(std::ceil(left / perSample - 1.0e-9), 1.0, 1.0e9));
    }
    // While a take is in progress the played notes go to the chosen track's own
    // instrument and mixer, so you hear what the recording will sound like.
    void updateMonitorRoute() noexcept {
        const int target = recording.targetTrack.load(std::memory_order_relaxed);
        const int scene = recording.targetScene.load(std::memory_order_relaxed);
        const int wanted = recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::idle
                               && validRecordingTarget(target, scene) ? target : -1;
        if (wanted == monitorTrack) return;
        resetMidiControllers();
        midi.resetAudio([this](int n, float v, int ch) { sendMidi(n, v, ch); }); // releases through the old route
        if (monitorTrack >= 0) releaseMonitor(static_cast<std::size_t>(monitorTrack));
        else if (currentLiveDrumTrack >= 0) releaseMonitor(static_cast<std::size_t>(currentLiveDrumTrack));
        else if (currentLiveRackChannel >= 0) plugins->silenceLiveRack(currentLiveRackChannel);
        else synth.allSoundOff(0);
        monitorTrack = wanted;
    }
    void releaseMonitor(std::size_t track) noexcept {
        midiOutputs[track].reset();
        if (plugins->hasInstrument(track)) { plugins->silence(track, 1); return; }
        if (instrumentModes[track] == 1) { for (int c = 8; c <= 24; ++c) drumSamplers[track].stop(c); return; }
        for (int source = 64; source <= 80; ++source)
            for (int note = 0; note < 128; ++note) trackSynths[track].noteOff(note, source);
    }
    // The note source piano-roll previews play as, apart from the keyboard (64) and MIDI input (65-80), so letting
    // go of a preview never releases a note someone is holding on a keyboard.
    static constexpr int auditionSource = 81;
    void releaseAuditions(std::size_t track) noexcept {
        if (plugins->hasInstrument(track)) { plugins->silence(track, 1); return; }   // a plugin hears previews on channel 1
        for (int note = 0; note < 128; ++note) trackSynths[track].noteOff(note, auditionSource);
    }
    void routeToTrack(std::size_t track, int note, float velocity, int source) noexcept {
        const int pluginChannel = source == 64 || source == auditionSource ? 1 : source - 64;
        dispatchTrackNote(track, note, velocity, velocity > 0, source, pluginChannel);
    }
    void dispatchTrackNote(std::size_t track, int note, float velocity, bool on, int source, int pluginChannel) noexcept {
        if (track >= sessionTracks) return;
        if (note < 0) { midiOutputs[track].reset(); return; }
        // A track can freeze while it has external notes held. Suppress new
        // note-ons for frozen content, but still forward matching note-offs.
        if (plugins->racks[track].frozen && on) return;
        sendExternalTrackNote(track, note, velocity, on, plugins->sampleOffset);
        if (plugins->hasInstrument(track)) { plugins->note(track, note, velocity, on, pluginChannel); return; }
        if (instrumentModes[track] == 1) { if (velocity > 0) drumSamplers[track].noteOn(note, velocity, source - 56); return; }
        if (on) trackSynths[track].noteOn(note, velocity, source);
        else trackSynths[track].noteOff(note, source);
    }
    // Computer-keyboard and mouse piano notes.
    void captureLive(int note, float velocity, int source) noexcept {
        if (note > 127 || source < 0 || source >= alien::capture::sourceCount) return;
        capturedNotes.push({captureBlockStart, static_cast<float>(bpm.load(std::memory_order_relaxed)),
                            note < 0 ? 0.0f : std::max(0.0f, velocity), static_cast<std::int16_t>(note < 0 ? -1 : note),
                            static_cast<std::uint8_t>(source)});
    }
    // INTEL-01: the pitch classes Play in key snaps to now (0: play notes as they are).
    std::uint16_t liveKeyMask() const noexcept {
        const auto mode = static_cast<alien::music::KeyLock>(liveKeyMode.load(std::memory_order_relaxed));
        if (mode == alien::music::KeyLock::off) return 0;
        if (mode == alien::music::KeyLock::chord && patternMode.load(std::memory_order_relaxed) == 2 && song != nullptr)
            if (const auto* chord = song->timeline.chordAt(static_cast<std::int64_t>(timelineTick)))
                return alien::music::chordClasses(chord->root, chord->quality);
        return liveScaleMask.load(std::memory_order_relaxed);
    }
    void keyboardNote(int note, float velocity) noexcept {
        note = liveKeyLock->map(note, velocity, 0, liveKeyMask());   // INTEL-01 Play in key
        if (arpeggiate(note, velocity, keyboardRepeatSource)) return;
        if (velocity > 0.0f) noteRepeat.press(note, velocity, keyboardRepeatSource, repeatBlockBeat);   // MIDI-07
        else noteRepeat.release(note, keyboardRepeatSource);
        playKeyboardNote(note, velocity);
    }
    // INTEL-01 arpeggiator: true when it took the live note. While it is on it holds every press (nothing sounds until
    // its grid line); a release of a key it holds is its own business. A key pressed before it was turned on is not
    // its, so that key's release still plays.
    bool arpeggiate(int note, float velocity, int source) noexcept {
        if (velocity > 0.0f) {
            if (arpRate.load(std::memory_order_relaxed) <= 0) return false;
            arpeggiator.press(note, velocity, source);
            return true;
        }
        return arpeggiator.release(note, source);
    }
    void playKeyboardNote(int note, float velocity) noexcept {
        captureNote(note, velocity);
        captureLive(note, velocity, alien::capture::typingSource);
        if (monitorTrack >= 0) { routeToTrack(static_cast<std::size_t>(monitorTrack), note, velocity, 64); return; }
        if (currentLiveDrumTrack >= 0) { routeToTrack(static_cast<std::size_t>(currentLiveDrumTrack), note, velocity, 64); return; }
        if (currentLiveRackChannel >= 0) { liveRackNote(note, velocity, 1); return; }
        if (velocity > 0) synth.noteOn(note, velocity);
        else synth.noteOff(note);
    }

    void sendMidi(int note, float velocity, int channel) noexcept {
        note = liveKeyLock->map(note, velocity, channel, liveKeyMask());   // INTEL-01 Play in key (releases end the snapped pitch)
        if (note >= 0 && arpeggiate(note, velocity, channel)) return;
        if (note < 0) { noteRepeat.releaseAll(channel); arpeggiator.releaseAll(channel); }   // MIDI-07, arpeggiator
        else if (velocity > 0.0f) noteRepeat.press(note, velocity, channel, repeatBlockBeat);
        else noteRepeat.release(note, channel);
        playMidiNote(note, velocity, channel);
    }
    void playMidiNote(int note, float velocity, int channel) noexcept {
        captureNote(note, velocity, channel);
        captureLive(note, velocity, channel);
        if (monitorTrack >= 0) {
            if (note < 0) releaseMonitor(static_cast<std::size_t>(monitorTrack));
            else routeToTrack(static_cast<std::size_t>(monitorTrack), note, velocity, 64 + channel);
            return;
        }
        if (currentLiveDrumTrack >= 0 && plugins->hasInstrument(static_cast<std::size_t>(currentLiveDrumTrack))) {
            const auto track = static_cast<std::size_t>(currentLiveDrumTrack);
            if (note < 0) plugins->silence(track,channel);
            if (note >= 0) routeToTrack(track, note, velocity, 64 + channel);
            return;
        }
        if (currentLiveDrumTrack >= 0) {
            const auto track = static_cast<std::size_t>(currentLiveDrumTrack);
            if (note < 0) releaseMonitor(track);
            else routeToTrack(track, note, velocity, 64 + channel);
            return;
        }
        if (currentLiveRackChannel >= 0) {
            if (note < 0) {   // a hard silence on that MIDI channel (CC 120)
                plugins->liveRack(currentLiveRackChannel, juce::MidiMessage::allNotesOff(channel));
                plugins->liveRack(currentLiveRackChannel, juce::MidiMessage::allSoundOff(channel));
            } else liveRackNote(note, velocity, channel);
            return;
        }
        const int source = channel + 8; // Reserve source channels 2..5 for four Session tracks.
        if (note < 0) synth.allSoundOff(source);
        else if (velocity > 0) synth.noteOn(note, velocity, source);
        else synth.noteOff(note, source);
    }
    void sendMidiControl(int channel,int controller,int value) noexcept {
        const int midiChannel=channel+1;
        auto apply=[&](std::size_t track) {
            sendExternalTrackControl(track, controller, value, plugins->sampleOffset);
            if(plugins->hasInstrument(track)) {
                if(controller==128) plugins->pitchWheel(track,midiChannel,value);
                else if(controller==129) plugins->channelPressure(track,midiChannel,value);   // MIDI-08
                else plugins->controller(track,midiChannel,controller,value);
            } else if(instrumentModes[track]==0) {
                if(controller==128) trackSynths[track].setPitchWheel(channel+65,value);
                else if(controller==1) trackSynths[track].setModulation(channel+65,value);
                else if(controller==129) trackSynths[track].setPressure(channel+65,value);   // MIDI-08
                else if(controller==74) trackSynths[track].setSlide(channel+65,value);
            }
        };
        if(monitorTrack>=0) {apply(static_cast<std::size_t>(monitorTrack));return;}
        if(currentLiveDrumTrack>=0) {apply(static_cast<std::size_t>(currentLiveDrumTrack));return;}
        if(currentLiveRackChannel>=0) {
            if(midiChannel<1||midiChannel>16) return;
            if(controller==128) plugins->liveRack(currentLiveRackChannel,juce::MidiMessage::pitchWheel(midiChannel,std::clamp(value,0,16383)));
            else if(controller==129) plugins->liveRack(currentLiveRackChannel,juce::MidiMessage::channelPressureChange(midiChannel,std::clamp(value,0,127)));
            else if(controller>=0&&controller<128&&value>=0&&value<128) plugins->liveRack(currentLiveRackChannel,juce::MidiMessage::controllerEvent(midiChannel,controller,value));
            return;
        }
        if(controller==128) synth.setPitchWheel(channel+9,value);
        else if(controller==1) synth.setModulation(channel+9,value);
        else if(controller==129) synth.setPressure(channel+9,value);   // MIDI-08
        else if(controller==74) synth.setSlide(channel+9,value);
    }
    void resetMidiControllers() noexcept {
        for(int channel=0;channel<16;++channel) {
            synth.setPitchWheel(channel+9,8192); synth.setModulation(channel+9,0);
            synth.setPressure(channel+9,0); synth.setSlide(channel+9,64);   // MIDI-08
            for(std::size_t track=0;track<sessionTracks;++track) {
                trackSynths[track].setPitchWheel(channel+65,8192);
                trackSynths[track].setModulation(channel+65,0);
                trackSynths[track].setPressure(channel+65,0); trackSynths[track].setSlide(channel+65,64);
                if(plugins->hasInstrument(track)) {
                    plugins->pitchWheel(track,channel+1,8192);
                    plugins->controller(track,channel+1,1,0);
                    plugins->controller(track,channel+1,64,0);
                }
            }
        }
        if(currentLiveRackChannel>=0) for(int channel=1;channel<=16;++channel) {
            plugins->liveRack(currentLiveRackChannel,juce::MidiMessage::pitchWheel(channel,8192));
            plugins->liveRack(currentLiveRackChannel,juce::MidiMessage::controllerEvent(channel,1,0));
            plugins->liveRack(currentLiveRackChannel,juce::MidiMessage::controllerEvent(channel,64,0));
        }
    }
    void liveRackNote(int note, float velocity, int channel) noexcept {
        if (note < 0 || note > 127 || channel < 1 || channel > 16) return;
        plugins->liveRack(currentLiveRackChannel, velocity > 0.0f ? juce::MidiMessage::noteOn(channel, note, velocity) : juce::MidiMessage::noteOff(channel, note));
    }
    void sendExternalTrackNote(std::size_t track, int note, float velocity, bool on, int sampleOffset) noexcept {
        if (track >= sessionTracks) return;
        auto& pipe = midiOutputs[track];
        if (!tracks[track].midiOutputActive.load(std::memory_order_acquire)) return;
        const int channel = tracks[track].midiChannel.load(std::memory_order_relaxed);
        if (note < 0) { pipe.reset(); return; }
        if (note > 127 || channel < 1 || channel > 16 || !pipe.enabled()) return;
        const auto status = static_cast<std::uint8_t>((on ? 0x90 : 0x80) | (channel - 1));
        const auto level = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(std::clamp(velocity, 0.0f, 1.0f) * 127.0f)), 0, 127));
        pipe.push(status, static_cast<std::uint8_t>(note), on ? level : 0, sampleOffset,
                  tracks[track].midiOffsetMs.load(std::memory_order_relaxed));
    }
    void sendExternalTrackControl(std::size_t track, int controller, int value, int sampleOffset) noexcept {
        if (track >= sessionTracks || !tracks[track].midiOutputActive.load(std::memory_order_acquire)) return;
        auto& pipe = midiOutputs[track];
        if (!pipe.enabled()) return;
        const int channel = tracks[track].midiChannel.load(std::memory_order_relaxed);
        if (channel < 1 || channel > 16) return;
        const auto offset = tracks[track].midiOffsetMs.load(std::memory_order_relaxed);
        if (controller == 128 && value >= 0 && value <= 16383)
            pipe.push(static_cast<std::uint8_t>(0xe0 | (channel - 1)), static_cast<std::uint8_t>(value & 0x7f),
                      static_cast<std::uint8_t>((value >> 7) & 0x7f), sampleOffset, offset);
        else if (controller == 129 && value >= 0 && value <= 127)
            pipe.push(static_cast<std::uint8_t>(0xd0 | (channel - 1)), static_cast<std::uint8_t>(value), 0, sampleOffset, offset);
        else if (controller >= 0 && controller <= 127 && value >= 0 && value <= 127)
            pipe.push(static_cast<std::uint8_t>(0xb0 | (channel - 1)), static_cast<std::uint8_t>(controller),
                      static_cast<std::uint8_t>(value), sampleOffset, offset);
    }
    // Where a track's clip sends its notes. MIDI-08 part 2: a note recorded with MPE expression comes with an
    // expression voice and plays on a synth channel of its own (see PianoRollScheduler).
    struct PatternSend {
        ToneEngine* engine; std::size_t track;
        void operator()(int n, float v, bool on) const noexcept { engine->sendPattern(track, n, v, on); }
        void operator()(int n, float v, bool on, int voice, alien::NoteExpression::Value x) const noexcept {
            engine->sendExpressivePattern(track, n, v, on, voice, x);
        }
    };
    // MIDI-08 part 3: a plug-in instrument gets an expressive clip note MPE-style, on a MIDI channel of its own
    // (pluginExpressionChannel + voice, 3..16; the clip's other notes stay on channel 2), with a 48-semitone bend
    // range and its bend, pressure and slide (CC 74) sent before the note and, once a block, whenever they change.
    void sendPluginExpression(std::size_t track, int voice, alien::NoteExpression::Value value, bool force) noexcept {
        if (voice < 0 || voice >= pluginExpressionVoices) return;
        const int channel = pluginExpressionChannel + voice;
        auto finite = [](double x) { return std::isfinite(x) ? x : 0.0; };
        const int bend = std::clamp(static_cast<int>(std::lround(8192.0 + finite(value.bendSemitones) / 48.0 * 8192.0)), 0, 16383);
        const int pressure = std::clamp(static_cast<int>(std::lround(finite(value.pressure) * 127.0)), 0, 127);
        const int slide = std::clamp(static_cast<int>(std::lround(64.0 + finite(value.slide) * 63.0)), 0, 127);
        auto& sent = pluginExpressionSent[track][static_cast<std::size_t>(voice)];
        if (force || bend != sent.bend) plugins->pitchWheel(track, channel, bend);
        if (force || pressure != sent.pressure) plugins->channelPressure(track, channel, pressure);
        if (force || slide != sent.slide) plugins->controller(track, channel, 74, slide);
        sent = {bend, pressure, slide};
    }
    void sendExpressivePattern(std::size_t track, int note, float velocity, bool on, int voice,
                               alien::NoteExpression::Value value) noexcept {
        if (!plugins->racks[track].frozen && plugins->hasInstrument(track) && voice >= 0 && voice < pluginExpressionVoices) {
            const int channel = pluginExpressionChannel + voice;
            sendExternalTrackNote(track, note, velocity, on, plugins->sampleOffset);
            if (on) {
                // Pitch-bend range (RPN 0) of 48 semitones on the note's channel, then the null RPN.
                plugins->controller(track, channel, 101, 0); plugins->controller(track, channel, 100, 0);
                plugins->controller(track, channel, 6, 48); plugins->controller(track, channel, 38, 0);
                plugins->controller(track, channel, 101, 127); plugins->controller(track, channel, 100, 127);
                sendPluginExpression(track, voice, value, true);
                plugins->note(track, note, velocity, true, channel);
            } else plugins->note(track, note, 0.0f, false, channel);
            return;
        }
        // The drum sampler, and a plug-in note past the 14 MPE channels, play the note as before, without its expression.
        if (plugins->racks[track].frozen || plugins->hasInstrument(track) || instrumentModes[track] != 0
            || voice < 0 || voice >= alien::SynthEngine::expressionChannels) { sendPattern(track, note, velocity, on); return; }
        const int channel = alien::SynthEngine::expressionChannel + voice;
        sendExternalTrackNote(track, note, velocity, on, plugins->sampleOffset);
        if (on) {
            trackSynths[track].setExpression(channel, value.bendSemitones, value.pressure, value.slide);
            trackSynths[track].noteOn(note, velocity, channel);
        } else trackSynths[track].noteOff(note, channel);
    }
    // Once a block: each note playing with its expression takes its value at the playhead.
    void updatePatternExpression(std::size_t track) noexcept {
        if (rolls[track].expressionVoicesInUse() == 0) return;
        if (!plugins->racks[track].frozen && plugins->hasInstrument(track)) {
            rolls[track].expression([this, track](int voice, alien::NoteExpression::Value x) { sendPluginExpression(track, voice, x, false); });
            return;
        }
        auto& voices = trackSynths[track];
        rolls[track].expression([&voices](int voice, alien::NoteExpression::Value x) {
            voices.setExpression(alien::SynthEngine::expressionChannel + voice, x.bendSemitones, x.pressure, x.slide);
        });
    }
    void sendPattern(std::size_t track, int note, float velocity, bool on) noexcept {
        if (plugins->racks[track].frozen && on) return;
        const int source = static_cast<int>(track) + 2;
        dispatchTrackNote(track, note, velocity, on, source, 2);
    }
    void allSoundOff(bool stopRack = true) noexcept {
        for (auto& output : midiOutputs) output.reset();
        factoryPresetPreview.reset(); samplePreview.stop();
        synth.allSoundOff();
        if (stopRack) rackPlayer.stop();

        for (std::size_t t=0;t<sessionTracks;++t) if (plugins->hasInstrument(t))
            plugins->silence(t);
        if (currentLiveRackChannel >= 0) plugins->silenceLiveRack(currentLiveRackChannel);   // notes played into it live
        for (auto& voice : trackSynths) voice.allSoundOff();
        for (auto& sampler : drumSamplers) sampler.stop();
        for (auto& track : tracks) track.peak.store(0.0f);
    }
    void discardPendingNotes() noexcept {
        NoteQueue::Event event{};
        for (int n = 0; n < 256 && notes.pop(event); ++n) {}
        notes.panic.store(false);
        for (auto& queue : drumAuditions) {
            for (int n = 0; n < 256 && queue.pop(event); ++n) {}
            queue.panic.store(false);
        }
    }
    void resetTransport() noexcept {
        transportBeat = 0;
        setTimelineTick(timelineStart); loopArmed = false; timelinePosition.store(-1);
        for (auto& lane : trackLanes) lane = {};
        for (auto& lane : rackLaneState) lane = {};
        for (auto& player : tailPlayers) player.stop();
        for (auto& tail : tails) tail = {};
        clock.reset(); wasPlaying = false; currentStep.store(-1); pianoRollPosition.store(-1000);
        activeStepPitch = -1;
        synchronizedScenePending = false;
        synchronizedSceneTracksQueued = 0;
        synchronizedRackSource = alien::rack::RackPlayer::noLaunchRequest; sessionRackGrid = 0;
        synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
        rackLaneReset.fill(true);
        for (std::size_t track = 0; track < sessionTracks; ++track) {
            activePianoRollClip[track].store(-1);
            sessionTrackPositions[track].store(-1000);
        }
    }
    // Immutable snapshot owned by arrangementMailbox; only the audio thread moves it.
    const alien::ArrangementPlayback* song = arrangementMailbox.current();
    static constexpr double tickEpsilon = 1.0e-7;   // slack for comparing the playhead with whole-tick boundaries
    double timelineStopAt = std::numeric_limits<double>::max();
    double timelineTick{}, timelineStart{}, transportBeat{};   // the playhead, and where the next play begins (ticks)
    double timelineSegmentBase{}, timelineRate{};
    double timelineNextTempo{std::numeric_limits<double>::infinity()};   // the next tempo change after the playhead              // playhead = base + samples * rate since the last jump or tempo change
    std::int64_t timelineSegmentSamples{};
    bool loopArmed{};   // the playhead is before the loop's end, so reaching it wraps (starting past it plays on)
    std::array<TimelineLane, sessionTracks> trackLanes{};
    std::array<TimelineLane, alien::timeline::rackLanes> rackLaneState{};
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
    alien::SynthEngine synth; // Live keyboard and legacy step sequencer.
    FixedHeapArray<alien::SynthEngine, sessionTracks> trackSynths;
    FixedHeapArray<alien::TrackMixer, sessionTracks> trackMixers;
    std::array<alien::TrackMixer, alien::maxReturns> returnMixers{};
    std::array<alien::TrackMixer, alien::maxBuses> busMixers{};
    std::array<int, sessionTracks> trackOutputs{};   // this block: -1 the master, else the bus
    alien::SoloState soloState;
    // Each track's send to each return: its glided level, and (for this block) whether it is taken before the fader.
    FixedHeapArray<std::array<alien::SendRamp, alien::maxReturns>, sessionTracks> sendRamps;
    std::array<std::array<bool, alien::maxReturns>, sessionTracks> sendPre{};
    std::array<bool, alien::maxReturns> returnActive{};   // this block: which returns exist
    float masterRamp{1.0f}, masterRampCoefficient{1.0f};
    FixedHeapArray<alien::DrumSampler, sessionTracks> drumSamplers;
    std::array<int, sessionTracks> instrumentModes{};
    int currentLiveDrumTrack{-1};
    int currentLiveRackChannel{-1};   // audio thread: liveRackChannel as applied
    alien::MetronomeClick click;
    std::unique_ptr<alien::music::LiveKeyLock> liveKeyLock = std::make_unique<alien::music::LiveKeyLock>();   // heap: 2 KB
    // MIDI-07 Note repeat: the held live notes, and the beat clock their repeats follow.
    static constexpr int keyboardRepeatSource = 100;
    alien::NoteRepeat noteRepeat;
    alien::Arpeggiator arpeggiator;   // INTEL-01
    double repeatBlockBeat{}, repeatFreeBeat{};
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
    int monitorTrack{-1}; // track whose instrument plays live input during a take, or -1
    alien::StepClock clock;
    struct RackBuses {
        std::array<std::array<float, alien::PluginRuntime::blockSize>, alien::rack::RackPlayer::busCount> left{}, right{};
    };
    std::unique_ptr<RackBuses> rackBuses = std::make_unique<RackBuses>();
    alien::rack::RackPlayer rackPlayer{rackMailbox.current()->channelCount};   // the default project's channels
    const alien::rack::Snapshot* rackSnapshot = rackMailbox.current();
    alien::DiskAudioStreamService diskStreams;
    SlotStore<alien::PianoRollScheduler, sessionTracks> rolls;   // reserved with a slot; the callback reads slots below boundSlots
    FixedHeapArray<alien::SessionAudioPlayer, sessionTracks> audioPlayers;
    FixedHeapArray<alien::SessionAudioPlayer, sessionTracks> tailPlayers;   // a crossfade's outgoing clip
    FixedHeapArray<CrossfadeTail, sessionTracks> tails;   // on the heap: tests keep whole engines on the stack
    const float* const* deviceInputs{};   // this callback's enabled input channels, in order (null offline)
    int deviceInputCount{};
    std::array<bool, sessionTracks> audioClipMode{};
    double sampleRate{44100.0};
    double captureClock{}, captureBlockStart{};   // audio thread only; see capturedNotes
    bool wasPlaying{};
    int wasMode{};
    bool synchronizedScenePending{};
    std::uint64_t synchronizedSceneTracksQueued{};   // a bit per track slot
    std::size_t tracksInUse{}, blockTracks{};   // audio thread: renderBlock (no slot is in use before the first block)
    std::atomic<std::size_t> reservedSlots{};   // control thread: slots whose voices and note state exist (setActiveTracks)
    std::size_t boundSlots{};                   // audio thread: slots adopted (players bound, note state readable)
    std::uint64_t releaseAnswered{};            // audio thread: the last audioReleaseRequest answered
    std::uint64_t editedAnswered{};             // audio thread: the last editedAudioRequest answered (D16)
    static_assert(sessionTracks <= 64, "Scene launch tracking uses a 64-bit mask");
    int synchronizedSceneQuantizationSteps{16};
    int activeStepPitch{-1};
};

