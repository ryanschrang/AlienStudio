// ToneEngine's larger methods, moved out of ToneEngine.h unchanged so that each file including the header no
// longer compiles them (short accessors stay inline in the header). Built into the app, AlienDeviceTiming and
// AlienCore; see ALIEN_TONE_ENGINE_TESTS in CMakeLists.txt.
#include "ToneEngine.h"
#include "UserSynthPatchControls.h"
#include "MtcSync.h"
#include "LiveSlices.h"
#include "CallbackStages.h"

bool ToneEngine::prepareTracks(int tracks) noexcept {
    const auto count = static_cast<std::size_t>(std::clamp(tracks, 1, static_cast<int>(sessionTracks)));
    try {
        for (auto t = reservedSlots.load(std::memory_order_acquire); t < count; ++t) {
            taps.reserve(static_cast<std::size_t>(alien::trackPreTap(static_cast<int>(t))));
            taps.reserve(static_cast<std::size_t>(alien::trackPostTap(static_cast<int>(t))));
        }
        plugins->reserveTracks(count);
        for (auto t = reservedSlots.load(std::memory_order_acquire); t < count; ++t) {
            diskStreams.reserve(t * 2); diskStreams.reserve(t * 2 + 1);
            diskStreams.reserve(sessionTracks * 2 + t * 2); diskStreams.reserve(sessionTracks * 2 + t * 2 + 1);
            pianoRollNotes.reserve(t); pianoRollLaunches.reserve(t); rolls.reserve(t);
            midiFxChains.reserve(t); midiFx.reserve(t); trackGrooves.reserve(t);
            drumKits[t];   // the mailbox creates it
            auto& voices = trackSynths.reserve(t); voices.setTuning(&tuning); voices.prepare(sampleRate);
            drumSamplers.reserve(t).prepare(sampleRate);
            trackMixers.reserve(t).prepare(sampleRate, true);
            reservedSlots.store(t + 1, std::memory_order_release);
        }
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

bool ToneEngine::setActiveTracks(int tracks) {
    const int clamped = std::clamp(tracks, 1, static_cast<int>(sessionTracks));
    const bool ready = prepareTracks(clamped);
    activeTracks.store(ready ? clamped : preparedTracks());
    return ready;
}

ToneEngine::ToneEngine() {
    plugins->reserveNoTracks();
    taps.reserve(alien::resamplingTap);
    for (int bus = 0; bus < alien::maxBuses; ++bus) taps.reserve(static_cast<std::size_t>(alien::busTapBase + bus));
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
        midiClipCcLast[t] = -1;
    }
    // Like a new project: returns A-D.
    for (int r = 0; r < alien::defaultReturns; ++r) returns[static_cast<std::size_t>(r)].active.store(true, std::memory_order_relaxed);
    synth.setTuning(&tuning);
    rackPlayer.setTuning(&tuning);
    arrangementMailbox.beforePublish = [this](const alien::ArrangementPlayback& snapshot) { reserveLiveStretch(snapshot); };
    timelineSeek.prepare = [this](std::int64_t tick) {
        askedForTick = tick;
        for (const auto& open : openWindows)
            if (const auto window = open.window.lock()) holdAt(*window, open, alien::StreamWindow::Held::askedFor, tick);
    };
}

// Message thread. Keeps what a region plays at `tick`, or at its start when that is later, loaded in its window.
void ToneEngine::holdAt(alien::StreamWindow& window, const OpenWindow& open, alien::StreamWindow::Held which, std::int64_t tick) {
    if (tick >= open.placed.end()) return;
    const auto at = std::max<std::int64_t>(tick, open.placed.start);
    window.hold(which, alien::liveWindowFrame(open.clip, open.placed, static_cast<double>(at)), open.placed.reversed);
}

// Message thread. A stretcher for each track row that has a Live Stretch region in the snapshot, and one for its crossfade tail.
// A disk window for each live-warped region of a streamed clip, Live Re-Pitch included.
void ToneEngine::reserveLiveStretch(const alien::ArrangementPlayback& snapshot) {
    // An offline render's song may be a copy of the one that is playing; it opens windows of its own.
    if (streamWindows.isDeterministic()) snapshot.streamWindows.clear();
    std::vector<OpenWindow> nowOpen;
    const auto playhead = static_cast<double>(timelinePosition.load());
    for (const auto& region : snapshot.timeline.regions) {
        if (!region.liveWarp() || region.row < 0 || static_cast<std::size_t>(region.row) >= sessionTracks) continue;
        const auto row = static_cast<std::size_t>(region.row);
        const auto flavour = stretchFlavourOf(region.warpMode);
        if (region.liveStretch()) for (auto* slots : {&laneStretch, &tailStretch}) {
            if ((*slots)[flavour][row].load(std::memory_order_acquire) != nullptr) continue;
            auto made = std::make_unique<alien::LiveStretcher>();
            made->prepare(sampleRate, static_cast<alien::StretchFlavour>(flavour));
            if (!made->prepared()) continue;
            (*slots)[flavour][row].store(made.get(), std::memory_order_release);
            stretchStore.push_back(std::move(made));
        }
        // A streamed clip is read through a window the service keeps loaded around the stretcher's position.
        const auto& content = snapshot.clipFor(region, row);
        if (content.audio == nullptr || !content.audio->streamed()) continue;
        if (snapshot.windowFor(region.id) == nullptr) {
            std::shared_ptr<alien::StreamWindow> window;
            for (const auto& open : openWindows)
                if (open.region == region.id && open.file.lock() == content.audio->streamSource) { window = open.window.lock(); break; }
            if (window == nullptr) {   // it loads where the region plays next: at the playhead when that is inside it, else at its start
                const double tick = std::clamp(playhead, static_cast<double>(region.start), static_cast<double>(region.end()));
                window = streamWindows.open(content.audio->streamSource, alien::liveWindowFrame(*content.audio, region, tick), region.reversed);
            }
            if (window != nullptr) {
                const auto at = std::lower_bound(snapshot.streamWindows.begin(), snapshot.streamWindows.end(), region.id,
                                                 [](const auto& entry, std::uint32_t id) { return entry.first < id; });
                snapshot.streamWindows.insert(at, {region.id, std::move(window)});
            }
        }
        for (const auto& [id, window] : snapshot.streamWindows)
            if (id == region.id) {
                nowOpen.push_back({id, content.audio->streamSource, window, region, *content.audio});
                // PARITY-16: where Play or the last jump goes, and where the loop wraps to, are loaded before they are needed.
                holdAt(*window, nowOpen.back(), alien::StreamWindow::Held::askedFor, askedForTick);
                if (snapshot.timeline.loopEnabled && region.start < snapshot.timeline.loopEnd)
                    holdAt(*window, nowOpen.back(), alien::StreamWindow::Held::loopStart, snapshot.timeline.loopStart);
            }
    }
    openWindows = std::move(nowOpen);
}

// Audio thread. What a live-read region plays at `tick`: re-pitched by resampling, cut into slices or grains, or stretched
// by the track's stretcher.
std::array<float, 2> ToneEngine::liveSample(std::size_t track, bool tail, const alien::SessionAudioClip& clip,
                                            const alien::timeline::Region& region, double tick) noexcept {
    if (region.liveSlice()) {   // WARP-04: no state and nothing to prepare
        if (!clip.streamed())
            return alien::liveSliceSample(clip, region, songTempo(), tick, [&clip](double frame) noexcept { return alien::memoryFrame(clip, frame); });
        auto* window = song->windowFor(region.id);
        if (window == nullptr) return {};
        return alien::liveSliceSample(clip, region, songTempo(), tick,
            [&clip, &region, window](double frame) noexcept { return alien::streamedFrame(*window, clip, frame, region.reversed); });
    }
    if (!region.liveStretch()) {
        if (!clip.streamed()) return alien::liveRepitchSample(clip, region, tick);
        auto* window = song->windowFor(region.id);
        return window == nullptr ? std::array<float, 2>{} : alien::streamedRepitchSample(*window, clip, region, tick);
    }
    if (clip.frames == 0 || track >= sessionTracks) return {};
    auto* stretcher = (tail ? tailStretch : laneStretch)[stretchFlavourOf(region.warpMode)][track].load(std::memory_order_acquire);
    if (stretcher == nullptr) return {};
    stretcher->setSemitones(static_cast<float>(region.transpose + region.detune / 100.0));   // WARP-04; allocates nothing
    if (clip.streamed()) {
        auto* window = song->windowFor(region.id);
        if (window == nullptr) return {};
        const auto map = [&clip, &region](double t) noexcept { return alien::liveSourceFrame(clip, region, t); };
        if (region.reversed) return stretcher->pullFrom(alien::ReversedSource<alien::StreamWindow>{*window, static_cast<std::int64_t>(clip.frames)}, tick, map);
        return stretcher->pullFrom(*window, tick, map);
    }
    const float* left = clip.left.data();
    const float* right = clip.channels == 2 ? clip.right.data() : left;
    const auto map = [&clip, &region](double t) noexcept { return alien::liveSourceFrame(clip, region, t); };
    const auto frames = static_cast<std::int64_t>(clip.frames);
    if (region.reversed) {   // WARP-04
        alien::PointerSource forward{left, right, frames};
        return stretcher->pullFrom(alien::ReversedSource<alien::PointerSource>{forward, frames}, tick, map);
    }
    return stretcher->pull(left, right, frames, tick, map);
}

void ToneEngine::resetLiveStretch(std::size_t track, bool tail) noexcept {
    if (track >= sessionTracks) return;
    for (std::size_t f = 0; f < stretchFlavours; ++f)
        if (auto* stretcher = (tail ? tailStretch : laneStretch)[f][track].load(std::memory_order_acquire)) stretcher->reset();
}

void ToneEngine::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    plugins->hardware.deviceBlock = std::max(0, device->getCurrentBufferSizeSamples());
    prepare(device->getCurrentSampleRate());
    const auto activeOutputs = device->getActiveOutputChannels();
    std::uint64_t outputMask{};
    for (int channel = 0; channel < alien::physicalOutputLimit; ++channel)
        if (activeOutputs[channel]) outputMask |= std::uint64_t{1} << channel;
    cueOutput.activeChannels.store(outputMask);
    deviceLatencySamples.store(std::max(0, device->getOutputLatencyInSamples()));
    deviceInputLatencySamples.store(std::max(0, device->getInputLatencyInSamples()));
}

void ToneEngine::prepare(double rate) {
    // A device restart may arrive while a take is active or still pending.
    // Complete/refuse it before resetting transport state so the controller
    // cannot remain attached to a take the audio thread has forgotten.
    resetRecordingForDeviceChange();
    sampleRate = std::isfinite(rate) && rate > 0 ? rate : 44100.0;
    plugins->prepare(sampleRate);
    std::fill(tickHistory.begin(), tickHistory.end(), -1.0);
    plugins->hardware.midi = {&ToneEngine::hardwareMidiState, &ToneEngine::hardwareMidiNote, this};
    for (auto& buffer : clipBuffers) buffer.setSize(2, alien::PluginRuntime::blockSize);
    for (auto& buffer : padRouteBuffers) { buffer.setSize(2, alien::PluginRuntime::blockSize); buffer.clear(); }
    for (auto& buffer : padSendBuffers) { buffer.setSize(2, alien::PluginRuntime::blockSize); buffer.clear(); }
    padRouteUsed.fill(false); padSendUsed.fill(false);
    if (stemCapture) stemCapture->prepare(*plugins);
    for (std::size_t track = 0; track < boundSlots; ++track)   // only adopted slots have note state
        rolls[track].stop(PatternSend{this, track});
    stopClipPlayers();
    audioClipMode.fill(false);
    for (auto& stretcher : stretchStore) stretcher->prepare(sampleRate);   // WARP-04: at the device's rate
    synth.prepare(sampleRate);
    factoryPresetPreview.prepare(sampleRate); samplePreview.prepare(sampleRate); masterLoudness.prepare(sampleRate); masterCompare.prepare(sampleRate); masterStereo.prepare(sampleRate);
    for (std::size_t t = 0; t < readySlots(); ++t) { trackSynths[t].prepare(sampleRate); drumSamplers[t].prepare(sampleRate); }
    rackPlayer.prepare(sampleRate); rackStep.store(-1);
    for (std::size_t t = 0; t < readySlots(); ++t) trackMixers[t].prepare(sampleRate, true);   // PARITY-26: tracks have a delay line
    for (auto& mixer : returnMixers) mixer.prepare(sampleRate);
    for (auto& mixer : busMixers) mixer.prepare(sampleRate);
    for (auto& trackSends : sendRamps) for (auto& ramp : trackSends) ramp.prepare(sampleRate);
    static_assert(alien::automation::maxMasterVolume == alien::maxMasterGain, "a master volume lane reaches as far as the master fader");
    masterRampCoefficient = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * 0.005)));
    masterRamp = alien::sanitizedMasterGain(masterControls.gain.load()); // no fade-in on start
    click.prepare(sampleRate);
    monitorTrack = -1; lastClickBeat = -1; countInBeats = 0; countInTotalBeats = 0;
    resetMidiInput();
    discardPendingNotes();
    resetTransport();
}

void ToneEngine::audioDeviceStopped() {
    cueOutput.activeChannels.store(0);
    talkback.setEngaged(false, 0);
    if (auto* take = capture.load()) take->done.store(true);
    if (auto* sink = bounce.load()) sink->done.store(true);   // the export hears the device go: what it holds is not the song
    resetRecordingForDeviceChange();
    plugins->hardware.inputCount.store(0); plugins->hardware.outputCount.store(0);
    for (std::size_t track = 0; track < boundSlots; ++track)   // only adopted slots have note state
        rolls[track].stop(PatternSend{this, track});
    stopClipPlayers();
    audioClipMode.fill(false);
    allSoundOff(); discardPendingNotes(); resetTransport();
    resetMidiInput();
}

// The input pipe's reset (a device change, a route change) also lets go of every mapped pad and button.
void ToneEngine::resetMidiInput() noexcept {
    midi.resetAudio([this](int n, float v, int ch) { sendMidi(n, v, ch); });
    controllerEvents.push({});
    controllerMappings.releaseHeldNotes();
    talkback.setEngaged(false, 0);
}

void ToneEngine::audioDeviceIOCallbackWithContext(const float* const* inputs, int inputChannels, float* const* outputs, int channels, int samples, const juce::AudioIODeviceCallbackContext&) {
    plugins->callbackDeadline.begin(samples, sampleRate);   // first: everything below spends the same callback
    juce::ScopedNoDenormals noDenormals;
    if (auto* take = capture.load(std::memory_order_acquire)) take->append(inputs,inputChannels,samples);
    deviceInputs = inputs; deviceInputCount = inputs != nullptr ? std::max(0, inputChannels) : 0;
    auto& hardware = plugins->hardware;
    hardware.inputs = inputs; hardware.outputs = outputs;
    hardware.inputCount.store(deviceInputCount, std::memory_order_relaxed);
    hardware.outputCount.store(outputs != nullptr ? std::max(0, channels) : 0, std::memory_order_relaxed);
    callbackStartMs = clockMs();
    callbackSamples = samples;
    for (int offset = 0; offset < samples;) {
        // A block boundary falls exactly where a count-in ends, so playback starts on that very sample.
        const int count = std::min({alien::PluginRuntime::blockSize, samples - offset, samplesUntilCountInEnds()});
        hardware.newBlock();
        hardware.offset = offset;
        renderBlock(outputs, channels, count, offset);
        offset += count;
    }
}

// A live event is heard against the audio that was playing when it was made, so it is placed that far before this
// slice. The age is held to two callbacks (at least 10 ms) so a stalled device cannot drag a note far back.
void ToneEngine::setLiveArrival(double arrivalMs, int sliceOffset) noexcept {
    liveAgeSamples = 0.0;
    if (!(arrivalMs > 0.0) || !(sampleRate > 0.0)) return;
    const double before = std::max(0.0, callbackStartMs - arrivalMs) * sampleRate / 1000.0;
    liveAgeSamples = sliceOffset + std::min(before, std::max(2.0 * callbackSamples, sampleRate / 100.0));
}

void ToneEngine::renderBlock(float* const* outputs, int channels, int samples, int outputOffset) {
    ALIEN_STAGE_BEGIN();
    // Read before this block takes anything from its mailboxes: whatever the controller published before
    // asking is then what this block adopts (T1-04 D5).
    const auto releaseAsked = audioReleaseRequest.load(std::memory_order_acquire);
    const auto editedAsked = editedAudioRequest.load(std::memory_order_acquire);
    // Clear every device buffer for this slice. Master assigns front L/R (or mono);
    // cue / direct outs / hardware devices add afterwards. Surround speakers past L/R
    // stay silent until multichannel buses feed them (C3).
    for (int c = 0; c < channels; ++c)
        if (outputs[c]) std::fill_n(outputs[c] + outputOffset, samples, 0.0f);
    // Slots reserved since the last block are adopted now (pointers only): their players get their stream
    // voices, and their note state may be read. A slot not yet adopted is never processed.
    for (const auto reserved = reservedSlots.load(std::memory_order_acquire); boundSlots < reserved; ++boundSlots) {
        const auto t = boundSlots;
        audioPlayers[t].bind(diskStreams.voice(t * 2), diskStreams.voice(t * 2 + 1));
        tailPlayers[t].bind(diskStreams.voice(sessionTracks * 2 + t * 2), diskStreams.voice(sessionTracks * 2 + t * 2 + 1));
    }
    // Sample time, not the wall clock of this slice: a callback split into slices stays evenly spaced.
    const double midiBlockStart = callbackStartMs + (sampleRate > 0.0 ? outputOffset * 1000.0 / sampleRate : 0.0);
    for (auto& output : midiOutputs) output.beginBlock(sampleRate, midiBlockStart);
    consumeExternalSync(clockMs());
    followLinkSession();
    captureBlockStart = captureClock;   // captureLive counts back from here to when the note arrived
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
    const bool previouslyPlaying = wasPlaying;
    bool playNow = playing.load();
    if (arrangementPreparing.load(std::memory_order_acquire)) { playing.store(false); playNow = false; }
    const int modeNow = patternMode.load();
    referenceMailbox.consume();
    referencePlayer.begin(referenceMailbox.current(), playNow, modeNow == 2 ? songTempo().secondsBetween(0.0, timelineTick) : -1.0, sampleRate);
    if (modeNow == 2) {
        // A loop wraps at the start of the next sample, so a block that starts on the loop's end is at its start.
        double tick = timelineTick;
        const auto& tl = song->timeline;
        if (playNow && tl.loopEnabled && loopArmed && tick + tickEpsilon >= static_cast<double>(tl.loopEnd))
            tick = static_cast<double>(tl.loopStart) + std::max(0.0, tick - static_cast<double>(tl.loopEnd));
        const auto bar = tl.meterMap().barAt(tick);
        plugins->begin(samples, clockTempo(2), playNow, tick / alien::timeline::ticksPerBeat,
                       songTempo().secondsBetween(0.0, tick), bar.meter.numerator, bar.meter.denominator,
                       static_cast<double>(bar.start) / alien::timeline::ticksPerBeat);
    }
    else plugins->begin(samples, bpm.load(), playNow, transportBeat);
    plugins->useTracks(blockTracks);
    for (auto t = inUse; t < tracksInUse; ++t) { releaseTrackSlot(t); tracks[t].load.store(0.0f, std::memory_order_relaxed); plugins->trackLoad[t].store(0.0f, std::memory_order_relaxed); }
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
        // Loaded ahead of Play from the snapshot this one replaces: asked for again below.
        if (modeNow == 2 && !(playNow && wasPlaying && wasMode == 2))
            for (std::size_t track = 0; track < boundSlots; ++track) audioPlayers[track].forgetPending();
        if (modeNow == 2 && playNow && wasPlaying && wasMode == 2) {
            for (std::size_t track = 0; track < boundSlots; ++track) {
                auto& tail = tails[track];
                if (tail.liveWarp == nullptr) continue;
                const auto* region = song->timeline.find(tail.liveWarp->id);
                if (region == nullptr || !region->liveWarp() || region->muted
                    || region->row != static_cast<int>(track) || region->end() != tail.start) {
                    endTail(track, true);
                    continue;
                }
                tail.liveWarp = region;
                tail.offset = region->offset; tail.volume.set(region->volumeEnvelope, region->volumeLoop); tail.pan.set(region->panEnvelope, region->panLoop);
                tail.audio = song->clipFor(*region, track).audio;
                if (tail.audio == nullptr) endTail(track, true);
            }
            resyncTimeline();
        }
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
        synchronizedSceneTracksQueued.reset();
        synchronizedSceneQuantizationSteps = launchQuantizationSteps.load();
        synchronizedRackSource = sceneRackClip.exchange(alien::rack::RackPlayer::noLaunchRequest);
        for (std::size_t t = 0; t < sessionTracks; ++t)
            synchronizedTrackRackSources[t + 1] = sceneTrackRackClip[t].exchange(alien::rack::RackPlayer::noLaunchRequest);
    }
    bool stoppedLocate = false;   // PARITY-19: the Song was moved while stopped
    if (modeNow == 2) {
        // A requested position is where the song starts when it next plays, or
        // where it jumps to if it already is.
        const bool begins = playNow && (!wasPlaying || wasMode != modeNow);
        const auto stopAt = timelineEnd.load(std::memory_order_relaxed);
        timelineStopAt = stopAt >= 0 ? static_cast<double>(stopAt) : std::numeric_limits<double>::max();
        // A real-time export's start is applied when the transport begins; a click on the ruler during it does not move the song.
        const auto asked = timelineSeek.exchange(-1);
        const auto request = bounce.load(std::memory_order_relaxed) != nullptr && wasPlaying ? std::int64_t{-1} : asked;
        if (request >= 0) timelineStart = static_cast<double>(std::min<std::int64_t>(request, alien::timeline::maxLength));
        // A Link correction moves the playhead only: where the Song starts stays where the user left it.
        const bool linked = linkSeekTick >= 0.0 && playNow;
        const double target = linked ? linkSeekTick : timelineStart;
        if (begins) { loadAtPlayPosition(target); seekTimeline(target, true, true); }
        else if (playNow && (request >= 0 || linked)) seekTimeline(target, true);
        else if (request >= 0) { setTimelineTick(timelineStart); stoppedLocate = true; }
        if (!playNow) loadAtPlayPosition(timelineStart);
    }
    {
        // Plug-ins are told of the loop once this block's starts and jumps have armed it or not. A stopped Song
        // reports the loop it has switched on.
        bool looping = false;
        juce::Optional<juce::AudioPlayHead::LoopPoints> loop;
        if (modeNow == 2 && song->timeline.loopEnabled) {
            looping = !playNow || loopArmed;
            loop = juce::AudioPlayHead::LoopPoints{static_cast<double>(song->timeline.loopStart) / alien::timeline::ticksPerBeat,
                                                   static_cast<double>(song->timeline.loopEnd) / alien::timeline::ticksPerBeat};
        }
        const bool recordingNow = recording.phase.load(std::memory_order_relaxed) == alien::RecordControls::recording
            || (loopTake != nullptr && loopTake->state.load(std::memory_order_relaxed) == alien::SessionLoopCapture::recording);
        plugins->loopAndRecording(looping, loop, recordingNow);
    }
    const bool transportStarted = playNow && !previouslyPlaying;
    const bool transportStopped = previouslyPlaying && !playNow;
    wasPlaying = playNow; wasMode = modeNow;
    {
        alien::Patch live = alien::presets[static_cast<std::size_t>(juce::jlimit(0, alien::presetCount - 1, preset.load()))];
        liveCustomPatch.consume(live);
        synth.setPatch(liveSound.applied(live));
    }
    // Offline renders have no device mask and include direct tracks in the stereo mix.
    auto* const bounceSink = bounce.load(std::memory_order_acquire);
    // The export's file begins with the first block of playback and runs on through the tail after the song ends, when
    // the transport has stopped but the effects and voices still ring: the idle blocks before it are not the song.
    if (bounceSink == nullptr) bounceStarted = false; else if (playNow) bounceStarted = true;
    const auto activeOutputs = bounceSink != nullptr ? std::uint64_t{0} : cueOutput.activeChannels.load(std::memory_order_relaxed);
    const int cueTarget = cueOutput.target.load(std::memory_order_relaxed);
    const int cueChannel = alien::hardwareCallbackChannel(activeOutputs, cueTarget);
    const bool cueAvailable = cueChannel >= 0 && cueChannel + 1 < channels
        && outputs[cueChannel] != nullptr && outputs[cueChannel + 1] != nullptr;
    const auto pflTracks = cueAvailable && !stemCapture ? cueOutput.pflTracks.load(std::memory_order_relaxed) : alien::TrackMask{};
    constexpr int noDirectOutput = -1, unavailableDirectOutput = -2;
    std::array<int, sessionTracks> directOutputs{};
    std::uint64_t directChannels{};
    soloState = {};
    for (std::size_t t = 0; t < blockTracks; ++t) {
        const int output = tracks[t].output.load();
        trackOutputs[t] = output >= 0 && output < alien::maxBuses && buses[static_cast<std::size_t>(output)].active.load() ? output : -1;
        directOutputs[t] = noDirectOutput;
        if (activeOutputs != 0 && alien::isHardwareTrackOutput(output)) {
            const int channel = alien::hardwareCallbackChannel(activeOutputs, -output);
            if (channel >= 0 && channel + 1 < channels && outputs[channel] && outputs[channel + 1]) {
                directOutputs[t] = channel;
                directChannels |= std::uint64_t{3} << channel;
            } else {
                directOutputs[t] = unavailableDirectOutput;
            }
        }
        soloState.addTrack(trackOutputs[t], tracks[t].solo.load());
    }
    // Which returns exist this block. A missing one takes no send and is not mixed.
    for (std::size_t r = 0; r < static_cast<std::size_t>(alien::maxReturns); ++r) {
        returnActive[r] = returns[r].active.load();
        plugins->setReturnActive(static_cast<int>(r), returnActive[r]);
    }
    for (int b = 0; b < alien::maxBuses; ++b)
        soloState.addBus(b, buses[static_cast<std::size_t>(b)].active.load() && buses[static_cast<std::size_t>(b)].solo.load());
    // ROADMAP 7.2: the order the buses run in (sources before the bus they feed), where each one goes and how
    // long each waits, and what solo keeps audible once buses feed buses.
    alien::bus_routing::Flags busActive{};
    for (std::size_t b = 0; b < busActive.size(); ++b) busActive[b] = buses[b].active.load();
    busPlan = plugins->busPlan(busActive);
    soloState.resolveNesting(busPlan.output);
    prepareTaps(samples);
    const bool anySolo = soloState.any;
    std::array<float, sessionTracks> peaks{};
    // T1-04 D23: each track's controls are read once per block, here, and the mix below uses this
    // copy instead of reading every atomic again for every sample.
    const float crossfade = crossfadePosition.load(std::memory_order_relaxed);
    std::array<alien::VcaSettings, alien::maxVcas> blockVcas;
    for (std::size_t v = 0; v < blockVcas.size(); ++v) blockVcas[v] = vcas[v].snapshot();
    // Dim solo: what a solo leaves out plays at this gain instead of being silenced.
    const float soloDim = std::clamp(cueOutput.soloDim.load(std::memory_order_relaxed), 0.0f, 1.0f);
    std::array<float, sessionTracks> trackDim;
    trackDim.fill(1.0f);
    double earliestDelayMs = 0.0;
    for (std::size_t t = 0; t < blockTracks; ++t)
        earliestDelayMs = std::min(earliestDelayMs, static_cast<double>(tracks[t].delayMs.load(std::memory_order_relaxed)));
    for (std::size_t t = 0; t < blockTracks; ++t) {
        auto& settings = blockSettings[t];
        settings = tracks[t].snapshot();
        alien::applyVca(blockVcas, settings.vca, settings.gain, settings.mute);
        if (modeNow == 1)
            settings.gain *= alien::crossfadeGain(tracks[t].crossfadeSide.load(std::memory_order_relaxed), crossfade);
        const bool heard = soloState.trackHeard(trackOutputs[t], settings.solo);
        if (!heard && soloDim > 0.0f) { trackDim[t] = soloDim; settings.gain *= soloDim; }
        settings.solo = heard || soloDim > 0.0f;
        auto& rack=plugins->racks[t];
        if(rack.frozen!=settings.frozen()) {
            trackSynths[t].allSoundOff();drumSamplers[t].stop();
            if(!settings.frozen())plugins->silence(t);
            rack.frozen=settings.frozen();
        }
        // A drum or string preset plays with the track's drum or string settings (a copy on the stack, no allocation).
        // PARITY-15: a saved user patch on the track replaces the factory preset (copied from its slot, no allocation).
        alien::Patch trackPatch = alien::presets[static_cast<std::size_t>(std::clamp(settings.preset, 0, alien::presetCount - 1))];
        tracks[t].customPatch->consume(trackPatch);
        // PARITY-15: the Song's synth lanes move their settings, once a block. A lane being written plays the control.
        bool synthLanes = false;
        if (modeNow == 2 && playNow && settings.instrument == 0) {
            const std::uint32_t writing = automationWriting[t].load(std::memory_order_relaxed);
            for (const auto& lane : song->timeline.automationLanes) {
                if (lane.track != static_cast<int>(t) || !lane.enabled) continue;
                const auto* control = alien::user_synth::controlFor(alien::automation::synthKey(lane.parameter));
                if (control == nullptr) continue;
                synthLanes = true;
                if (lane.points.empty() || ((writing >> static_cast<unsigned>(lane.parameter)) & 1u)) continue;
                alien::user_synth::setControlPosition(*control, trackPatch,
                    lane.valueAt(timelineTick, alien::user_synth::controlPosition(*control, trackPatch)));
            }
        }
        const auto shaped = settings.strings.applied(settings.drum.applied(trackPatch));
        if (synthLanes) trackSynths[t].updateAuditionPatch(shaped);   // held notes follow too
        else trackSynths[t].setPatch(shaped);
        trackMixers[t].setTarget(settings, anySolo);
        // PARITY-26: a negative delay holds every other track back by the earliest one, so the mix stays aligned.
        trackMixers[t].setDelay(static_cast<int>(std::lround((static_cast<double>(settings.delayMs) - earliestDelayMs) * 0.001 * sampleRate)));
        // A pre-fader send skips the fader but not mute or solo; a post-fader one hears all three.
        const float gate = settings.mute || (anySolo && !settings.solo) ? 0.0f : trackDim[t];
        for (std::size_t r = 0; r < static_cast<std::size_t>(alien::maxReturns); ++r) {
            sendPre[t][r] = settings.sendPre[r];
            sendRamps[t][r].setTarget(returnActive[r] ? settings.send[r] * (settings.sendPre[r] ? gate : 1.0f) : 0.0f);
        }
        if (instrumentModes[t] != settings.instrument) {
            trackSynths[t].allSoundOff(); drumSamplers[t].stop();
            instrumentModes[t] = settings.instrument;
        }
        for (int pad = 0; pad < alien::drumPadCount; ++pad) {
            drumSamplers[t].setSample(pad, drumKits.ready(t).samples[static_cast<std::size_t>(pad)].load());
            drumSamplers[t].setPad(pad, drumKits.ready(t).pads[static_cast<std::size_t>(pad)].load());
        }
    }
    const double clockStartBeat = modeNow == 2 ? timelineTick / alien::timeline::ticksPerBeat : transportBeat;
    if (transportStarted) {
        const auto startStatus = midiClockContinuePending ? std::uint8_t{0xfb} : std::uint8_t{0xfa};
        midiClockContinuePending = false;
        midiClockOutput.startAt(clockStartBeat);
        midiTimecodeOutput.stop();   // the next sample sends a fresh locate
        for (std::size_t t = 0; t < blockTracks; ++t)
            if (blockSettings[t].midiOut.sendClock) midiOutputs[t].pushRealtime(startStatus);
    } else if (transportStopped) {
        midiClockOutput.stop();
        for (std::size_t t = 0; t < blockTracks; ++t)
            if (blockSettings[t].midiOut.sendClock) midiOutputs[t].pushRealtime(0xfc);
    }
    if (releaseAsked != releaseAnswered) letGoOfReplacedAudio(releaseAsked);
    if (editedAsked != editedAnswered && !playNow) letGoOfEditedAudio(editedAsked);
    const int requestedRoute = std::clamp(liveDrumTrack.load(), -1, static_cast<int>(sessionTracks) - 1);
    const int route = requestedRoute;
    const int rackRoute = route >= 0 ? -1 : std::clamp(liveRackChannel.load(), -1, alien::PluginRuntime::maxRackChannels - 1);
    if (route != currentLiveDrumTrack || rackRoute != currentLiveRackChannel) {
        // The old destination hears its note-offs (and controller resets) before the new one takes over.
        resetMidiControllers();
        resetMidiInput();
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
    TimedNoteQueue::Event event{};
    const bool panic = notes.panic.exchange(false);
    factoryPresetPreview.beginBlock(panic); samplePreview.beginBlock(panic);
    // Bound work per callback even if the producer keeps publishing.
    for (int n = 0; n < 256 && notes.pop(event); ++n) {
        setLiveArrival(event.arrivalMs, outputOffset);
        if (!panic) keyboardNote(event.note, event.velocity);
    }
    for (int n = 0; n < 64 && chordPads.pop(event); ++n) {   // REQ-40 chord pads
        setLiveArrival(event.arrivalMs, outputOffset);
        if (!panic) takeChordNote(event.note, event.velocity, 0, 1, true);
    }
    liveAgeSamples = 0.0;
    if (chordPads.panic.exchange(false))
        liveChords->releaseRoute(0, [this](int note, float v, int route, int source) noexcept { emitChordNote(note, v, route, source); });
    {   // Piano-roll key previews, on the edited track's instrument.
        NoteQueue::Event preview{};
        for (int n = 0; n < 64 && trackAuditions.pop(preview); ++n) {
            const int track = preview.note >> 8, note = preview.note & 0x7f;
            if (!panic && track >= 0 && track < static_cast<int>(blockTracks))
                routeToTrack(static_cast<std::size_t>(track), note, preview.velocity, auditionSource);
        }
        if (trackAuditions.panic.exchange(false))
            for (std::size_t track = 0; track < readySlots(); ++track) releaseAuditions(track);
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
        synchronizedSceneTracksQueued.reset();
        synchronizedSceneLaunch.store(false);
        activeStepPitch = -1;
        allSoundOff(); cancelRackRequests(); midi.requestReset();
        noteRepeat.releaseAll();
        arpeggiator.reset();
        liveChords->reset();
        if (modeNow == 2) resetTransport();
    }
    for (std::size_t t = 0; t < readySlots(); ++t) {
        NoteQueue::Event hit{};
        for (int n = 0; n < 256 && drumAuditions[t].pop(hit); ++n)
            if (hit.velocity <= 0.0f) drumSamplers[t].noteOff(hit.note, 1);
            else if (!panic && t < blockTracks && !plugins->racks[t].frozen && instrumentModes[t] == 1)
                drumSamplers[t].noteOn(hit.note, hit.velocity, 1);
        if (drumAuditions[t].panic.exchange(false)) drumSamplers[t].stop(1);
    }
    {   // MIDI-08: the built-in synths follow MPE pressure, slide and the wide bend range while it is on.
        const bool mpeNow = mpeMode.load(std::memory_order_relaxed);
        synth.setMpe(mpeNow);
        for (std::size_t t = 0; t < readySlots(); ++t) trackSynths[t].setMpe(mpeNow);
    }
    midi.processRoutedWithToken([this, outputOffset](int n, float v, int ch, std::uint8_t source) {
            setLiveArrival(midi.eventArrivalMs(), outputOffset);
            playMidiInputNote(n, v, ch, source);
            liveAgeSamples = 0.0;
        },
        [this, outputOffset](int channel, int controller, int value, std::uint8_t source, alien::MidiInputPipe::Token token) {
            if (channel < 0) {
                djMidi.reset();
                controllerEvents.push({});   // a reset: held mapped buttons count as released
                controllerMappings.releaseHeldNotes();
                talkback.setEngaged(false, 0);
                stopMidiDrums(); resetMidiControllers();
                expressionNow.fill({}); expressionChanged = 0;   // MIDI-08 part 2
                return;
            }
            if (djMidi.takeControl(channel, controller, value)) return;   // DJ-06
            // Routed MIDI controls follow the same track filter as notes.
            bool routed = false, hasListeners = false;
            for (std::size_t t = 0; t < readySlots(); ++t) {
                const auto& controls = tracks[t];
                const bool listens = controls.armed.load(std::memory_order_relaxed)
                    || controls.monitor.load(std::memory_order_relaxed) == static_cast<int>(alien::InputMonitor::always);
                hasListeners = hasListeners || listens;
                const int selectedSource = controls.midiInputSource.load(std::memory_order_relaxed);
                const int selectedChannel = controls.midiInputChannel.load(std::memory_order_relaxed);
                if (!listens || (selectedSource >= 0 && selectedSource != source)
                    || (selectedChannel != 0 && selectedChannel != channel + 1)) continue;
                routed = true;
                sendExternalTrackControl(t, controller, value, plugins->sampleOffset);
                if (plugins->hasInstrument(t)) {
                    if (controller == 128) plugins->pitchWheel(t, channel + 1, value);
                    else if (controller == 129) plugins->channelPressure(t, channel + 1, value);
                    else plugins->controller(t, channel + 1, controller, value);
                } else if (instrumentModes[t] == 0) {
                    if (controller == 128) trackSynths[t].setPitchWheel(channel + 65, value);
                    else if (controller == 1) trackSynths[t].setModulation(channel + 65, value);
                    else if (controller == 129) trackSynths[t].setPressure(channel + 65, value);
                    else if (controller == 74) trackSynths[t].setSlide(channel + 65, value);
                    else if (controller == 7) trackSynths[t].setVolume(channel + 65, value);   // PARITY-06
                    else if (controller == 11) trackSynths[t].setExpressionLevel(channel + 65, value);
                    else if (controller == 64) trackSynths[t].setSustain(channel + 65, value);
                }
            }
            if (!routed && !hasListeners) sendMidiControl(channel, controller, value);
            noteExpressionChange(channel, controller, value);   // MIDI-08 part 2
            bool mapped = false;
            if(controller<128) {
                talkback.processMidi(channel, controller, value, false, false, deviceInputCount);
                mapped = controllerMappings.processCC(channel, controller, value);   // P0 WS-3: a mapped control moved
                if (mapped)
                    controllerEvents.push({static_cast<std::int16_t>(channel * 128 + controller), static_cast<std::int16_t>(value),
                                           source, token});
            }
            if (!mapped) {   // a knob that drives something else is not part of the performance
                setLiveArrival(midi.eventArrivalMs(), outputOffset);
                captureSongControl(channel + 1, controller, value, source);
                liveAgeSamples = 0.0;
            }
        },
        [this](int channel, int note, bool on) noexcept {   // P0 WS-3 part 5: a pad mapped to a target is taken, not played
            if (djMidi.takeNote(channel, note, on)) return true;   // DJ-06: the DJ window's pads come first
            const bool talkbackBound = talkback.midiSource.load(std::memory_order_relaxed) == 1
                && talkback.midiChannel.load(std::memory_order_relaxed) == channel
                && talkback.midiControl.load(std::memory_order_relaxed) == note;
            if (talkbackBound) talkback.processMidi(channel, note, on ? 127 : 0, true, on, deviceInputCount);
            const auto outcome = controllerMappings.processNote(channel, note, on);
            if (outcome.releaseCode >= 0) controllerEvents.push({static_cast<std::int16_t>(outcome.releaseCode), 0});
            if (outcome.code >= 0) controllerEvents.push({static_cast<std::int16_t>(outcome.code), static_cast<std::int16_t>(on ? 127 : 0)});
            return outcome.consumed || talkbackBound;
        },
        [this](int status, int data1, int data2, std::uint8_t source) noexcept {
            routeLiveChannelVoice(status, data1, data2, source);
        });
    flushExpressionChanges();   // MIDI-08 part 2
    // REQ-35: the strummed notes of held chords that fall due in this block.
    liveChords->advance(samples, [this](int note, float v, int route, int source) noexcept { emitChordNote(note, v, route, source); });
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
    // PARITY-09: adopt each track's MIDI FX chain, then let its time-based devices act on this block's beats, before
    // the clip notes of the block are played into it.
    const double fxBeatEnd = repeatBlockBeat + (sampleRate > 0.0 ? samples * clockTempo(modeNow) / (sampleRate * 60.0) : 0.0);
    for (std::size_t track = 0; track < blockTracks; ++track) {
        auto& fx = midiFx[track];
        const auto emit = [this, track](int n, float v, bool on) noexcept { sendPatternDirect(track, n, v, on); };
        const int keyNow = projectKey.load(std::memory_order_relaxed);   // REQ-33
        fx.setScale({true, keyNow / 16, static_cast<alien::ScaleType>(keyNow % 16)});
        if (const auto* chain = midiFxChains.ready(track).consume()) fx.adopt(*chain, emit);
        if (const auto* groove = trackGrooves.ready(track).consume()) rolls[track].trackGroove = *groove;   // MIDI-05
        // The Song's lanes for this track's effects, read where the song is at the start of the block (like plugin
        // parameter lanes). Only the numbers change, so nothing sounding is cut; with no lane playing the chain
        // goes back to the numbers the person set.
        bool laneNumbers = false;
        if (modeNow == 2 && playNow && !song->timeline.midiFxLanes.empty()) {
            auto effective = fx.base();
            for (const auto& lane : song->timeline.midiFxLanes) {
                if (lane.track != static_cast<int>(track) || !lane.enabled || lane.points.empty()) continue;
                const int index = effective.indexOfId(lane.device);
                if (index < 0) continue;
                auto& device = effective.devices[static_cast<std::size_t>(index)];
                const auto& kind = alien::midifx::info(device.kind);
                if (lane.param >= kind.params) continue;
                const auto& parameter = kind.param[static_cast<std::size_t>(lane.param)];
                float& number = device.param[static_cast<std::size_t>(lane.param)];
                number = alien::midifx::paramFromNormalized(parameter, lane.valueAt(timelineTick, alien::midifx::paramToNormalized(parameter, number)));
                laneNumbers = true;
            }
            if (laneNumbers) { fx.configure(effective, emit); fx.automated = true; }
        }
        if (!laneNumbers && fx.automated) { fx.configure(fx.base(), emit); fx.automated = false; }
        if (fx.active()) fx.advance(repeatBlockBeat, fxBeatEnd, emit);
    }
    for (std::size_t track = 0; track < blockTracks; ++track) {
        const alien::SessionClipLaunch* launch = modeNow != 2 ? pianoRollLaunches.ready(track).consume() : nullptr;
        if (launch != nullptr
            && !(launch->keepPlaying && launch->audio != nullptr && !audioPlayers[track].hasPending()
                 && audioPlayers[track].playingClip() == launch->audio)) {   // T2-05: an overdub plays on
            const int quantization = synchronizedScenePending
                ? synchronizedSceneQuantizationSteps
                : launch->quantization >= 0 ? launch->quantization : launchQuantizationSteps.load();
            const int clipIndex = launch->clipIndex == -2
                ? requestedPianoRollClip[track].load() : launch->clipIndex;
            rolls[track].queuePattern(launch->pattern, clipIndex,
                synchronizedScenePending, quantization, launch->legato);
            audioPlayers[track].queue(launch->audio, quantization);
            audioLegatoPending[track] = launch->legato;
            audioLoopPending[track] = launch->audio != nullptr && launch->loop;
            recordedLoopScene[track] = -1;
            if (synchronizedScenePending)
                synchronizedSceneTracksQueued.set(track);
        }
        rolls[track].barSteps = sessionBarSteps.load(std::memory_order_relaxed);
        if (modeNow == 2)
            rolls[track].setTiming(sampleRate, clockTempo(2));   // the timeline starts and stops each clip itself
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
    bool timecodeWanted = false;
    for (std::size_t t = 0; t < blockTracks; ++t) timecodeWanted = timecodeWanted || blockSettings[t].midiOut.sendTimecode;
    if (!timecodeWanted || !playNow) midiTimecodeOutput.stop();
    if (timecodeWanted && stoppedLocate)
        midiTimecodeOutput.locate(songTempo().secondsBetween(0.0, timelineStart),
            [this](const std::uint8_t* bytes, std::size_t size) noexcept {
                for (std::size_t t = 0; t < blockTracks; ++t)
                    if (blockSettings[t].midiOut.sendTimecode) midiOutputs[t].pushMtc(bytes, size);
            });
    ALIEN_STAGE(setup);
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
        if (playNow) {
            const double beat = modeNow == 2
                ? (automationTicks[static_cast<std::size_t>(i)] >= 0.0
                    ? automationTicks[static_cast<std::size_t>(i)] / alien::timeline::ticksPerBeat
                    : timelineTick / alien::timeline::ticksPerBeat)
                : beatBase + i * beatsPerSample;
            midiClockOutput.processBeat(beat, i, [this](int offset) noexcept {
                for (std::size_t t = 0; t < blockTracks; ++t)
                    if (blockSettings[t].midiOut.sendClock) midiOutputs[t].pushRealtime(0xf8, offset);
            });
            if (timecodeWanted) {
                const double seconds = modeNow == 2
                    ? songTempo().secondsBetween(0.0, beat * alien::timeline::ticksPerBeat)
                    : beat * 60.0 / bpm.load(std::memory_order_relaxed);
                midiTimecodeOutput.process(seconds, [this, i](const std::uint8_t* bytes, std::size_t size) noexcept {
                    for (std::size_t t = 0; t < blockTracks; ++t)
                        if (blockSettings[t].midiOut.sendTimecode) midiOutputs[t].pushMtc(bytes, size, i);
                });
            }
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
            bool synchronizedAudioReady = true;
            if (synchronizedScenePending)
                for (std::size_t track = 0; track < blockTracks; ++track)
                    synchronizedAudioReady = synchronizedAudioReady && (!audioPlayers[track].pendingIsAudio()
                        || audioPlayers[track].pendingReady() || audioPlayers[track].pendingFailed());
            if (synchronizedScenePending && synchronizedAudioReady
                && alien::allSetBelow(synchronizedSceneTracksQueued, inUse)
                && rolls[0].launchBoundaryDue(synchronizedSceneQuantizationSteps)) {
                rackSceneDue = synchronizedRackSource; rackSceneSample = i;
                rackTrackSceneDue = synchronizedTrackRackSources; rackTrackSceneDue[0] = rackSceneDue;
                synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
                synchronizedRackSource = alien::rack::RackPlayer::noLaunchRequest;
                for (std::size_t track = 0; track < blockTracks; ++track)
                    rolls[track].launchPendingNow(PatternSend{this, track});
                for (std::size_t track = 0; track < blockTracks; ++track) {
                    const bool isAudioClip = audioPlayers[track].pendingIsAudio();
                    const double legato = audioLegatoPending[track] ? audioPlayers[track].legatoFrame() : 0.0;
                    if (audioPlayers[track].launchPendingNow(sampleRate, legato, 0, false, audioLoopPending[track]))
                        audioClipMode[track] = isAudioClip;
                }
                synchronizedScenePending = false;
                synchronizedSceneTracksQueued.reset();
                sceneStartBeat.store(transportBeat + i * bpm.load() / (sampleRate * 60.0), std::memory_order_relaxed);
                sceneStarts.fetch_add(1, std::memory_order_release);
            }
            for (std::size_t track = 0; track < blockTracks; ++track) {
                if (!synchronizedScenePending && audioPlayers[track].hasPending()
                    && rolls[track].launchBoundaryDue(audioPlayers[track].pendingQuantizationSteps())) {
                    const bool isAudioClip = audioPlayers[track].pendingIsAudio();
                    const double legato = audioLegatoPending[track] ? audioPlayers[track].legatoFrame() : 0.0;
                    if (audioPlayers[track].launchPendingNow(sampleRate, legato, 0, false, audioLoopPending[track])) audioClipMode[track] = isAudioClip;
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
                    auto& extras = drumExtras; extras.clear();
                    const auto drum = drums.nextSample(&extras, [this, track, i](std::size_t pad, float left, float right) {
                        return plugins->capturePad(track, pad, i, left, right);
                    });
                    plugins->tracks[track].setSample(0,i,voice + drum[0]);
                    plugins->tracks[track].setSample(1,i,voice + drum[1]);
                    // Pads with an output of their own play on that track (this one if it is not there); pads with sends feed
                    // the returns ahead of the fader, silenced by this track's mute and solo.
                    for (int k = 0; k < extras.routedCount; ++k) {
                        const auto at = static_cast<std::size_t>(k);
                        const auto target = static_cast<std::size_t>(extras.routedTrack[at] - 1);
                        if (target < blockTracks && target != track && !plugins->racks[target].frozen) {
                            padRouteBuffers[target].addSample(0, i, extras.routedL[at]); padRouteBuffers[target].addSample(1, i, extras.routedR[at]);
                            padRouteUsed[target] = true;
                        } else {
                            plugins->tracks[track].addSample(0, i, extras.routedL[at]); plugins->tracks[track].addSample(1, i, extras.routedR[at]);
                        }
                    }
                    if (extras.anySend && !(blockSettings[track].mute || (anySolo && !blockSettings[track].solo)))
                        for (std::size_t k = 0; k < padSendBuffers.size(); ++k)
                            if (returnActive[k] && (extras.sendL[k] != 0.0f || extras.sendR[k] != 0.0f)) {
                                padSendBuffers[k].addSample(0, i, extras.sendL[k] * trackDim[track]); padSendBuffers[k].addSample(1, i, extras.sendR[k] * trackDim[track]);
                                padSendUsed[k] = true;
                            }
                }
            }
            // D23: a track with no clip and no crossfade tail playing has nothing to fade or mix.
            // D28: its clip lane was cleared at the start of the block, so it is left as it is (a lane
            // nothing was written to is also skipped when it is added to the track below).
            auto& lane = trackLanes[track];
            if (playNow && (modeNow == 1 || modeNow == 2)
                && (audioPlayers[track].isPlaying() || lane.liveWarp != nullptr || tails[track].active)) {
                auto sample = lane.liveWarp != nullptr ? liveSample(track, false, *lane.audio, *lane.liveWarp, timelineTick)
                                                       : audioPlayers[track].nextSample();
                if (lane.liveFadeLeft > 0) {
                    const float fade = static_cast<float>(timelineFadeSamples - --lane.liveFadeLeft) / timelineFadeSamples;
                    sample[0] *= fade; sample[1] *= fade;
                }
                const double into = std::max(0.0, timelineTick - static_cast<double>(lane.start));
                const double remaining = std::max(0.0, static_cast<double>(lane.end) - timelineTick);
                const double content = static_cast<double>(lane.offset) + into;
                double editGain = lane.gain * lane.volume.at(content, 1.0);
                if (lane.fadeIn > 0) editGain *= alien::timeline::fadeGain(lane.fadeInCurve, into / static_cast<double>(lane.fadeIn));
                if (lane.fadeOut > 0) editGain *= alien::timeline::fadeGain(lane.fadeOutCurve, remaining / static_cast<double>(lane.fadeOut));
                if (lane.crossfade > 0) editGain *= alien::timeline::fadeGain(lane.crossfadeCurve, into / static_cast<double>(lane.crossfade));
                const float level = static_cast<float>(editGain) * audioClipLevel;
                const float pan = static_cast<float>(lane.pan.at(content, 0.0));
                float clipLeft = sample[0] * level * (1.0f - std::max(0.0f, pan)), clipRight = sample[1] * level * (1.0f + std::min(0.0f, pan));
                if (const auto& tail = tails[track]; tail.active) {
                    const auto out = tail.liveWarp != nullptr ? liveSample(track, true, *tail.audio, *tail.liveWarp, timelineTick)
                                                             : tailPlayers[track].nextSample();
                    const double tailContent = static_cast<double>(tail.offset) + (timelineTick - static_cast<double>(tail.origin));
                    const float tailPan = static_cast<float>(tail.pan.at(tailContent, 0.0));
                    const float tailLevel = static_cast<float>(tail.gain * tail.volume.at(tailContent, 1.0)
                        * fadeOutGain(tail.curve, (timelineTick - tail.start) / (tail.end - tail.start))) * audioClipLevel;
                    clipLeft += out[0] * tailLevel * (1.0f - std::max(0.0f, tailPan));
                    clipRight += out[1] * tailLevel * (1.0f + std::min(0.0f, tailPan));
                }
                clipBuffers[track].setSample(0,i,clipLeft);
                clipBuffers[track].setSample(1,i,clipRight);
            }
        }
    }
    for (int i = 0; i < samples; ++i)
        tickHistory[(tickClock + static_cast<std::uint64_t>(i)) % tickHistorySize] = automationTicks[static_cast<std::size_t>(i)];
    ALIEN_STAGE(sources);
    // Delay compensation: everything past a latent plugin works on audio from that much earlier, and reads its lanes there.
    const auto tempoMap = songTempo();
    const auto stages = modeNow == 2 ? plugins->stageLatency(busPlan) : alien::PluginRuntime::StageLatency{};
    plugins->beginAutomationBlock();
    // Plugin parameter and rack macro automation (Song), set from where the song is at the start of the block.
    if (modeNow == 2 && (!song->timeline.parameterLanes.empty() || !song->macros.empty()))
        for (int i = 0; i < samples; ++i)
            if (automationTicks[static_cast<std::size_t>(i)] >= 0.0) {
                const auto tickFor = [&](const alien::automation::ParameterTarget& target) {
                    return automationTickAt(i, plugins->inputLatency(target, busPlan, stages), tempoMap);
                };
                plugins->applyParameterAutomation(song->timeline.parameterLanes, tickFor,
                    [this](const alien::automation::ParameterLane& lane) { return parameterLaneWriting(lane.target); });
                plugins->applyMacroAutomation(song->macros, tickFor,
                    [this](const alien::automation::MacroLane& lane) { return macroLaneWriting(lane.track, lane.macro); });
                break;
            }
    // Macro LFOs (PARITY-34 part 1): the knob's value moved by the LFO, once per block, in every view. A macro a Song
    // lane is playing takes the lane's value instead. The LFO's clocks run only while an LFO is on.
    // A macro a Song lane plays is left to the lane. Declared out here: stepped devices ask again later in the block.
    const auto playedByLane = [&](const alien::automation::MacroLfoPlayback& m) {
        return modeNow == 2 && std::any_of(song->macros.begin(), song->macros.end(), [&](const alien::automation::MacroPlayback& p) {
            return p.lane.enabled && !p.lane.points.empty() && p.lane.track == m.track && p.lane.macro == m.macro; });
    };
    if (song != nullptr && !song->lfos.empty() && sampleRate > 0.0) {
        const double block = samples / sampleRate;
        // PARITY-34 part 2: each follower's level moves toward the peak its track had in the block before.
        const auto followers = std::min(song->lfos.size(), followerLevels.size());
        for (std::size_t i = 0; i < followers; ++i) {
            const auto& f = song->lfos[i];
            const auto source = static_cast<std::size_t>(std::max(f.source, 0));
            followerLevels[i] = f.follower.on && f.source >= 0 && source < lastTrackPeaks.size()
                ? f.follower.follow(followerLevels[i], lastTrackPeaks[source], block) : 0.0f;
        }
        // REQ-29: each note envelope moves one block on, from the keys its track has down.
        std::size_t envelopes = 0;
        for (const auto& f : song->lfos) {
            if (!f.envelope.on || envelopes >= envelopeLevels.size()) continue;
            const auto source = static_cast<std::size_t>(std::max(f.envelopeSource, 0));
            envelopeLevels[envelopes] = f.envelopeSource >= 0 && source < noteGates.size()
                ? f.envelope.advance(envelopeStates[envelopes], noteGates[source].starts, noteGates[source].held(), block) : 0.0f;
            ++envelopes;
        }
        plugins->applyMacroLfos(song->lfos, lfoSeconds, lfoBeats, playedByLane, followerLevels.data(), followers, envelopeLevels.data(), envelopes);
        // T1-04 D41: the devices an audio-rate LFO moves step through this block; everything else keeps it whole.
        plugins->stepAudioRateLfos(song->lfos, lfoSeconds, lfoBeats, clockTempo(modeNow), playedByLane,
                                   followerLevels.data(), followers, envelopeLevels.data(), envelopes);
        lfoSeconds += block;
        lfoBeats += block * clockTempo(modeNow) / 60.0;
    }
    // PARITY-18: MIDI clip CC envelopes, once per block at the block's first song tick, before instruments.
    // sampleOffset 0 so the CC sits at the front of the block's MIDI (notes already queued during the sample loop).
    if (playNow && modeNow == 2) {
        const double at = automationTicks[0] >= 0.0 ? automationTicks[0] : timelineTick;
        const int restoreOffset = plugins->sampleOffset;
        plugins->sampleOffset = 0;
        for (std::size_t t = 0; t < blockTracks; ++t) {
            const auto& lane = trackLanes[t];
            if (!lane.active || lane.audio != nullptr) continue;
            const double content = static_cast<double>(lane.offset) + std::max(0.0, at - static_cast<double>(lane.start));
            applyMidiClipCc(t, content);
        }
        plugins->sampleOffset = restoreOffset;
    }
    ALIEN_STAGE(modulation);
    plugins->instruments(samples);
    ALIEN_STAGE(instruments);
    for (std::size_t t = 0; t < blockTracks; ++t)
        for (int c = 0; c < 2; ++c) plugins->tracks[t].addFrom(c,0,clipBuffers[t],c,0,samples);
    for (auto& chain : plugins->padChains) {
        const int address = chain->address - alien::PluginRuntime::padBase;
        const auto track = static_cast<std::size_t>(address / alien::drumPadCount);
        if (track >= blockTracks || plugins->racks[track].frozen || instrumentModes[track] != 1) continue;
        const auto& pad = drumSamplers[track].padSettings(static_cast<std::size_t>(address % alien::drumPadCount));
        plugins->processPad(*chain, pad.inserts, samples);
        const auto other = static_cast<std::size_t>(pad.output - 1);
        const auto destination = other < blockTracks && !plugins->racks[other].frozen ? other : track;
        for (int c = 0; c < 2; ++c) plugins->tracks[destination].addFrom(c, 0, chain->buffer, c, 0, samples);
        if (blockSettings[track].mute || (anySolo && !blockSettings[track].solo)) continue;
        for (std::size_t k = 0; k < pad.send.size(); ++k) {
            if (!returnActive[k] || pad.send[k] <= 0.0f) continue;
            for (int c = 0; c < 2; ++c) plugins->returns[k].addFrom(c, 0, chain->buffer, c, 0, samples, pad.send[k] * trackDim[track]);
        }
    }
    for (std::size_t t = 0; t < blockTracks; ++t)
        if (padRouteUsed[t]) {
            for (int c = 0; c < 2; ++c) plugins->tracks[t].addFrom(c, 0, padRouteBuffers[t], c, 0, samples);
            padRouteBuffers[t].clear(); padRouteUsed[t] = false;
        }
    // T1-07: a MIDI clip's volume and pan envelopes act on what its track's instrument plays, ahead of the effects,
    // ramped across the block. A gap in the playing Song holds the level (release tails stay where the envelope left
    // them); once the Song is not playing it returns to unity over half a second.
    {
        const bool inSong = playNow && modeNow == 2;
        const float back = sampleRate > 0.0 ? static_cast<float>(samples / (sampleRate * 0.5)) : 1.0f;
        for (std::size_t t = 0; t < blockTracks; ++t) {
            const auto& lane = trackLanes[t];
            auto& held = midiEnvelopeGains[t];
            float left = held.left, right = held.right;
            bool jump = false;
            if (inSong && lane.active) {
                left = right = 1.0f;
                if (lane.audio == nullptr) {
                    const double content = static_cast<double>(lane.offset) + std::max(0.0, timelineTick - static_cast<double>(lane.start));
                    const float volume = static_cast<float>(lane.volume.at(content, 1.0)), pan = static_cast<float>(lane.pan.at(content, 0.0));
                    left = volume * (1.0f - std::max(0.0f, pan)); right = volume * (1.0f + std::min(0.0f, pan));
                }
                jump = held.from != lane.start;
                held.from = lane.start;
            } else if (!inSong) {
                left = std::min(1.0f, left + back); right = std::min(1.0f, right + back);
                held.from = -1;
                midiClipCcLast[t] = -1;
            }
            if (held.left != 1.0f || held.right != 1.0f || left != 1.0f || right != 1.0f) {
                plugins->tracks[t].applyGainRamp(0, 0, samples, jump ? left : held.left, left);
                plugins->tracks[t].applyGainRamp(1, 0, samples, jump ? right : held.right, right);
            }
            held.left = left; held.right = right;
        }
    }
    for (std::size_t k = 0; k < padSendBuffers.size(); ++k)
        if (padSendUsed[k]) {
            for (int c = 0; c < 2; ++c) plugins->returns[k].addFrom(c, 0, padSendBuffers[k], c, 0, samples);
            padSendBuffers[k].clear(); padSendUsed[k] = false;
        }
    addTrackInputs(samples, outputOffset);
    if (modeNow == 2) captureSongTake(samples, outputOffset);
    applyChannelAutomation(modeNow == 2 && playNow && samples > 0 ? automationTicks[0] : -1.0);
    renderRack(samples, playNow && (modeNow == 3 || modeNow == 1), rackTimelineBlock, modeNow == 3);
    for (std::size_t t = 0; t < blockTracks; ++t) tapStoreBuffer(alien::trackPreTap(static_cast<int>(t)), plugins->tracks[t], samples);
    ALIEN_STAGE(padsAndClips);
    plugins->effectsAndAlign(samples);
    ALIEN_STAGE(trackEffects);
    for (std::size_t t = 0; t < blockTracks; ++t) tracks[t].load.store(plugins->trackLoad[t].load(std::memory_order_relaxed), std::memory_order_relaxed);
    alien::forEachSet(pflTracks, [&](std::size_t track) {
        if (track >= inUse) return;
        for (int c = 0; c < 2; ++c) {
            auto* destination = outputs[cueChannel + c] + outputOffset;
            const auto* source = plugins->tracks[track].getReadPointer(c);
            for (int i = 0; i < samples; ++i)
                if (std::isfinite(source[i])) destination[i] += source[i];
        }
    });
    for (std::size_t t = 0; t < blockTracks; ++t) tapStoreBuffer(alien::trackPostTap(static_cast<int>(t)), plugins->tracks[t], samples);
    deviceAudition.process(plugins->tracks, blockTracks, samples, sampleRate);   // after the taps: a recording never takes it
    // Each mixer lane is read at the position of the audio its fader has in this block's first sample.
    mixStages = stages;
    mixAutomationLanes = &song->timeline.mixLanes;
    for (std::size_t r = 0; r < static_cast<std::size_t>(alien::maxReturns); ++r) {
        auto strip = returns[r].snapshot().asTrack();
        mixAutomationTick = automationTickAt(0, stages.returns + plugins->returnLatency(), tempoMap);
        strip.gain = mixAutomated(alien::automation::MixStage::returnTrack, static_cast<int>(r), alien::automation::Parameter::volume, strip.gain);
        strip.pan = mixAutomated(alien::automation::MixStage::returnTrack, static_cast<int>(r), alien::automation::Parameter::pan, strip.pan);
        strip.mute = mixMuted(alien::automation::MixStage::returnTrack, static_cast<int>(r), strip.mute);
        returnMixers[r].setTarget(strip, false);
    }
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
    // REQ-27: a track with inserts after its fader is faded as a whole block first, then those inserts run, and
    // the mix below takes what leaves them. It is never left out: the inserts may still ring.
    std::array<bool, sessionTracks> postInserts{};
    for (std::size_t t = 0; t < blockTracks; ++t) {
        postInserts[t] = alien::PluginRuntime::postFaderCount(plugins->racks[t]) > 0 && plugins->preFader[t].getNumSamples() >= samples;
        if (!postInserts[t] && !stemCapture && !laneAutomated[t] && !sending[t] && trackMixers[t].settled()
            && silentBlock(plugins->tracks[t], samples)) plugins->silentPostFaderKey(t, samples);
        else mixedTracks[mixedCount++] = t;
    }
    // The settings a track's fader has at sample `i`: the block's, or with its automation lanes applied.
    // Delay compensation hands the faders audio from that many samples ago, so their lanes are read there too.
    // Without this a plugin's latency runs automation early, and a frozen track, with none, plays differently.
    const auto settingsAt = [&](std::size_t t, int i, alien::TrackSettings& automatedSettings, bool& automated,
                                std::array<bool, alien::maxReturns>& automatedSends, bool& muteLane) -> const alien::TrackSettings& {
        if (modeNow != 2 || automationTicks[static_cast<std::size_t>(i)] < 0.0 || !laneAutomated[t]) return blockSettings[t];
        const double automationTick = automationTickAt(i, stages.faders, tempoMap);
        automatedSettings = blockSettings[t];
        auto& settings = automatedSettings;
        const std::uint32_t writing = automationWriting[t].load(std::memory_order_relaxed);
        for (const auto& lane : song->timeline.automationLanes) {
            if (lane.track != static_cast<int>(t) || !lane.enabled || lane.points.empty()) continue;
            if ((writing >> static_cast<unsigned>(lane.parameter)) & 1u) continue;   // being written: play the control
            const int send = alien::automation::sendIndex(lane.parameter);
            if (send >= 0) {
                settings.send[static_cast<std::size_t>(send)] = lane.valueAt(automationTick, settings.send[static_cast<std::size_t>(send)]);
                automatedSends[static_cast<std::size_t>(send)] = true;
            } else if (lane.parameter == alien::automation::Parameter::volume) {
                automated = true; settings.gain = lane.valueAt(automationTick, settings.gain) * trackDim[t];
            } else if (lane.parameter == alien::automation::Parameter::pan) {
                automated = true; settings.pan = lane.valueAt(automationTick, settings.pan);
            } else if (lane.parameter == alien::automation::Parameter::mute) {
                // The lane stands in for the track's own mute; a muted VCA still silences it.
                muteLane = true;
                settings.mute = lane.valueAt(automationTick, 0.0f) >= 0.5f;
                float unused = 1.0f;
                alien::applyVca(blockVcas, settings.vca, unused, settings.mute);
            }
        }
        return settings;
    };
    for (std::size_t t = 0; t < blockTracks; ++t) {
        if (!postInserts[t]) continue;
        for (int c = 0; c < 2; ++c) plugins->preFader[t].copyFrom(c, 0, plugins->tracks[t], c, 0, samples);
        for (int i = 0; i < samples; ++i) {
            float l = plugins->tracks[t].getSample(0,i), r = plugins->tracks[t].getSample(1,i);
            alien::TrackSettings automatedSettings;
            bool automated = false, muteLane = false;
            std::array<bool, alien::maxReturns> automatedSends{};
            const auto& settings = settingsAt(t, i, automatedSettings, automated, automatedSends, muteLane);
            if (automated) trackMixers[t].processAutomated(l, r, settings, anySolo);
            else { if (muteLane) trackMixers[t].setTarget(settings, anySolo); trackMixers[t].process(l,r); }   // a mute glides
            plugins->tracks[t].setSample(0,i,l); plugins->tracks[t].setSample(1,i,r);
        }
        plugins->runPostFader(t, samples);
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
            const bool faded = postInserts[t];   // its fader and post-fader inserts ran above
            const float preLeft = faded ? plugins->preFader[t].getSample(0,i) : l, preRight = faded ? plugins->preFader[t].getSample(1,i) : r;
            alien::TrackSettings automatedSettings;
            bool automated = false, muteLane = false;
            std::array<bool, alien::maxReturns> automatedSends{};
            const auto& settings = settingsAt(t, i, automatedSettings, automated, automatedSends, muteLane);
            if (!faded) {
                if (automated) trackMixers[t].processAutomated(l, r, settings, anySolo);
                else { if (muteLane) trackMixers[t].setTarget(settings, anySolo); trackMixers[t].process(l,r); }
            }
            plugins->keyPostFader(t, i, l, r);   // a sidechain key for the buses', returns' and master's FX
            if (stemCapture) { stemCapture->buses[t].setSample(0,i,stemCapture->freezeTrack==static_cast<int>(t)?preLeft:l); stemCapture->buses[t].setSample(1,i,stemCapture->freezeTrack==static_cast<int>(t)?preRight:r); }
            peaks[t] = std::max(peaks[t], std::max(std::abs(l), std::abs(r)));
            if (const int bus = trackOutputs[t]; bus >= 0) {
                plugins->buses[static_cast<std::size_t>(bus)].addSample(0, i, l);
                plugins->buses[static_cast<std::size_t>(bus)].addSample(1, i, r);
            } else if (const int direct = directOutputs[t]; direct >= 0) {
                if (std::isfinite(l)) outputs[direct][i + outputOffset] += l;
                if (std::isfinite(r)) outputs[direct + 1][i + outputOffset] += r;
            } else if (direct == noDirectOutput) {
                left += l; right += r;
            }
            if (!sending[t]) continue;
            for (std::size_t k = 0; k < static_cast<std::size_t>(alien::maxReturns); ++k) {
                const float gate = !sendPre[t][k] ? 1.0f : settings.mute || (anySolo && !settings.solo) ? 0.0f : trackDim[t];
                const float level = automatedSends[k] ? sendRamps[t][k].automated(returnActive[k] ? settings.send[k] * gate : 0.0f) : sendRamps[t][k].next();
                if (level == 0.0f || !returnActive[k]) continue;
                plugins->returns[k].addSample(0, i, (sendPre[t][k] ? preLeft : l) * level);
                plugins->returns[k].addSample(1, i, (sendPre[t][k] ? preRight : r) * level);
            }
        }
        plugins->master.setSample(0,i,left); plugins->master.setSample(1,i,right);
    }
    ALIEN_STAGE(mixer);
    mixBuses(samples);
    ALIEN_STAGE(buses);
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
    for (std::size_t k = 0; k < static_cast<std::size_t>(alien::maxReturns); ++k) {
        returns[k].peak.store(returnPeaks[k], std::memory_order_relaxed);
        lastTrackPeaks[static_cast<std::size_t>(alien::maxSessionTracks) + k] = returnPeaks[k];   // PARITY-34 part 5
    }
    ALIEN_STAGE(returns);
    if (stemCapture) stemCapture->alignDry(samples,plugins->busLatency(),plugins->returnLatency());
    masterCompare.capture(plugins->master.getReadPointer(0), plugins->master.getReadPointer(1), samples);
    plugins->processMaster(samples);
    mixAutomationTick = automationTickAt(0, stages.master + plugins->rackLatency(plugins->racks[alien::PluginRuntime::masterIndex]), tempoMap);
    const float masterTarget = mixMuted(alien::automation::MixStage::master, 0, false) ? 0.0f
        : alien::sanitizedMasterGain(mixAutomated(alien::automation::MixStage::master, 0, alien::automation::Parameter::volume,
                                                  masterControls.gain.load(std::memory_order_relaxed)));
    float masterPeak = 0.0f;
    const bool hearReference = referenceListening.load(std::memory_order_relaxed);
    const bool cueOnMain = cueTarget == alien::cueOnMain;
    const bool sharedCue = cueAvailable && (directChannels & (std::uint64_t{1} << cueChannel)) != 0;
    // Talkback: while held, dim the monitor mix and inject the device mic into the cue/monitor path.
    // Exports (bounce) never hear talkback or its dim. Offline/bounce paths leave bounceSink set.
    const float* talkbackLeft = nullptr;
    const float* talkbackRight = nullptr;
    if (bounceSink == nullptr && talkback.engaged.load(std::memory_order_relaxed)) {
        const int first = talkback.inputFirst.load(std::memory_order_relaxed);
        talkbackLeft = inputChannel(first, outputOffset);
        talkbackRight = talkback.stereoInput.load(std::memory_order_relaxed) ? inputChannel(first + 1, outputOffset) : talkbackLeft;
        if (talkbackLeft == nullptr && talkbackRight == nullptr)
            talkback.setEngaged(false, 0);
    }
    const bool talkbackLive = bounceSink == nullptr && talkback.engaged.load(std::memory_order_relaxed)
        && (talkbackLeft != nullptr || talkbackRight != nullptr);
    const float talkbackDim = talkbackLive
        ? std::clamp(talkback.dimGain.load(std::memory_order_relaxed), 0.0f, 1.0f) : 1.0f;
    const bool talkbackOnCue = talkbackLive && cueAvailable;
    const bool talkbackOnMain = talkbackLive && !cueAvailable; // cue Off: hear talkback on Main
    const float monitorTarget = cueOutput.monitorMute.load(std::memory_order_relaxed) ? 0.0f
        : cueOutput.monitorDim.load(std::memory_order_relaxed) ? alien::monitorDimGain : 1.0f;
    const bool monitorMono = cueOutput.monitorMono.load(std::memory_order_relaxed);
    // Speaker sets: the second pair, when the device has it open. The two sets cross over, so a switch does not click.
    const int altChannel = alien::hardwareCallbackChannel(activeOutputs, cueOutput.altPair.load(std::memory_order_relaxed));
    const bool altAvailable = altChannel >= 0 && altChannel + 1 < channels
        && outputs[altChannel] != nullptr && outputs[altChannel + 1] != nullptr;
    const float altTarget = altAvailable && cueOutput.altSpeakers.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
    // A pair that direct tracks or Cue also play on is limited once, after everything on it is summed.
    const bool altLimitedLater = altAvailable
        && ((directChannels & (std::uint64_t{1} << altChannel)) != 0 || (cueAvailable && cueChannel == altChannel));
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
        tapStore(alien::resamplingTap, i, compared[0] * masterRamp, compared[1] * masterRamp);   // Resampling hears the mix, not the reference
        const float mixLeft = hearReference ? reference[0] : compared[0];
        const float mixRight = hearReference ? reference[1] : compared[1];
        const float extraLeft = preview + sampleAudition[0] * masterRamp, extraRight = preview + sampleAudition[1] * masterRamp;
        float tbL = 0.0f, tbR = 0.0f;
        if (talkbackLive) {
            tbL = talkbackLeft != nullptr ? talkbackLeft[i] : 0.0f;
            tbR = talkbackRight != nullptr ? talkbackRight[i] : tbL;
            if (!std::isfinite(tbL)) tbL = 0.0f;
            if (!std::isfinite(tbR)) tbR = 0.0f;
        }
        // Dim the whole monitor mix; talkback mic is added after so it stays audible.
        const bool talkbackToMain = talkbackOnMain || (talkbackLive && cueOnMain);
        const float left = (mixLeft * masterRamp + (cueOnMain ? extraLeft : 0.0f)) * talkbackDim
            + (talkbackToMain ? tbL : 0.0f);
        const float right = (mixRight * masterRamp + (cueOnMain ? extraRight : 0.0f)) * talkbackDim
            + (talkbackToMain ? tbR : 0.0f);
        if (std::isfinite(left) && std::isfinite(right)) {
            masterPeak = std::max(masterPeak, std::max(std::abs(left), std::abs(right)));
            // While the reference is heard, the meter pauses, so it keeps measuring the mix alone. It measures the
            // mix after Master FX even while the mix before them is compared.
            if (!hearReference) masterLoudness.push(afterLeft * masterRamp + (cueOnMain ? extraLeft : 0.0f),
                                                    afterRight * masterRamp + (cueOnMain ? extraRight : 0.0f));
            masterSpectrum.push(left, right);
            masterStereo.push(left, right);
        }
        if (bounceSink != nullptr) {   // the mix alone, limited as the outputs are
            const float l = compared[0] * masterRamp, r = compared[1] * masterRamp;
            (*bounceBlock)[0][static_cast<std::size_t>(i)] = std::isfinite(l) ? alien::softLimit(l) : 0.0f;
            (*bounceBlock)[1][static_cast<std::size_t>(i)] = std::isfinite(r) ? alien::softLimit(r) : 0.0f;
        }
        const float clickSample = clickBuffer[static_cast<std::size_t>(i)];
        // Control Room Mono, Dim and Mute act on what the main speakers get, after the meters and the bounce.
        // An export never hears them.
        monitorRamp += masterRampCoefficient * (monitorTarget - monitorRamp);
        if (std::abs(monitorRamp - monitorTarget) < 1.0e-6f) monitorRamp = monitorTarget;
        float mainLeft = left, mainRight = right;
        if (monitorMono) mainLeft = mainRight = 0.5f * (left + right);
        altRamp += masterRampCoefficient * (altTarget - altRamp);
        // A float glide up to 1 stalls up to 3e-5 short of it, which would leave a trace on the main speakers.
        if (std::abs(altRamp - altTarget) < 1.0e-4f) altRamp = altTarget;
        const float monitorClick = cueOnMain ? clickSample * monitorRamp : 0.0f;
        if (altAvailable && altRamp > 0.0f) {
            for (int c = 0; c < 2; ++c) {
                const float sample = ((c == 0 ? mainLeft : mainRight) * monitorRamp + monitorClick) * altRamp;
                auto& out = outputs[altChannel + c][i + outputOffset];
                if (std::isfinite(sample)) out += sample;
                if (!altLimitedLater) out = std::isfinite(out) ? alien::softLimit(out) : 0.0f;
            }
        }
        const float mainLevel = monitorRamp * (1.0f - altRamp);
        mainLeft *= mainLevel; mainRight *= mainLevel;
        const float mainClick = monitorClick * (1.0f - altRamp);
        // C3 surround monitor: the mix is still stereo. Front L/R of the chosen discrete layout
        // carry it; remaining layout speakers stay silent (cleared above). Atmos is deferred.
        const auto monitorLayout = surroundMonitor.get();
        const int layoutChannels = alien::channel_layout::channelCount(monitorLayout);
        const bool layoutReady = alien::channel_layout::layoutOutputsActive(activeOutputs, monitorLayout)
            && layoutChannels <= channels;
        if (layoutReady && monitorLayout == alien::channel_layout::Id::mono) {
            const int dest = alien::channel_layout::callbackChannel(activeOutputs, monitorLayout, 0);
            if (dest >= 0 && dest < channels && outputs[dest]) {
                const float sample = 0.5f * (mainLeft + mainRight) + mainClick;
                outputs[dest][i + outputOffset] = std::isfinite(sample) ? alien::softLimit(sample) : 0.0f;
            }
        } else {
            const int leftIndex = layoutReady
                ? alien::channel_layout::callbackChannel(activeOutputs, monitorLayout, 0) : 0;
            const int rightIndex = layoutReady
                ? alien::channel_layout::callbackChannel(activeOutputs, monitorLayout, 1) : 1;
            if (leftIndex >= 0 && leftIndex < channels && outputs[leftIndex]) {
                const float sample = mainLeft + mainClick;
                outputs[leftIndex][i + outputOffset] = std::isfinite(sample) ? alien::softLimit(sample) : 0.0f;
            }
            if (rightIndex >= 0 && rightIndex < channels && outputs[rightIndex]) {
                const float sample = mainRight + mainClick;
                outputs[rightIndex][i + outputOffset] = std::isfinite(sample) ? alien::softLimit(sample) : 0.0f;
            }
        }
        if (cueAvailable) {
            for (int c = 0; c < 2; ++c) {
                auto& out = outputs[cueChannel + c][i + outputOffset];
                const float previewAndClick = (c == 0 ? extraLeft : extraRight) + clickSample
                    + (talkbackOnCue ? (c == 0 ? tbL : tbR) : 0.0f);
                if (std::isfinite(previewAndClick)) out += previewAndClick;
                if (!sharedCue) out = std::isfinite(out) ? alien::softLimit(out) : 0.0f;
            }
        }
    }
    if (bounceSink != nullptr && bounceStarted) {
        const float* const mix[]{(*bounceBlock)[0].data(), (*bounceBlock)[1].data()};
        bounceSink->append(mix, 2, samples);
    }
    // Limit each direct output once, after all tracks and any shared Cue have been summed.
    while (directChannels != 0) {
        const int channel = std::countr_zero(directChannels);
        directChannels &= directChannels - 1;
        auto* output = outputs[channel] + outputOffset;
        for (int i = 0; i < samples; ++i)
            output[i] = std::isfinite(output[i]) ? alien::softLimit(output[i]) : 0.0f;
    }
    masterControls.peak.store(masterPeak, std::memory_order_relaxed);
    lastTrackPeaks[static_cast<std::size_t>(alien::maxSessionTracks + alien::maxReturns)] = masterPeak;
    tickClock += static_cast<std::uint64_t>(samples);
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
        if (track < lastTrackPeaks.size()) lastTrackPeaks[track] = peaks[track];
        sessionTrackPositions[track].store(static_cast<int>(rolls[track].positionStep() * 1000.0));
        const bool loopPlaying = recordedLoopScene[track] >= 0 && audioClipMode[track] && audioPlayers[track].isPlaying();
        if (recordedLoopScene[track] >= 0 && !loopPlaying) recordedLoopScene[track] = -1;
        activePianoRollClip[track].store(loopPlaying ? recordedLoopScene[track]
            : audioClipMode[track] && !audioPlayers[track].isPlaying() ? -1 : rolls[track].activeClipIndex());
    }
    for (auto& output : midiOutputs) output.endBlock();
    tapPosition += static_cast<std::uint64_t>(samples);
    ALIEN_STAGE(master);
}

double ToneEngine::automationTickAt(int sample, int lag, const alien::timeline::TempoMap& tempo) const noexcept {
    const double now = tickHistory[(tickClock + static_cast<std::uint64_t>(sample)) % tickHistorySize];
    if (now < 0.0 || lag <= 0) return now;
    const auto at = tickClock + static_cast<std::uint64_t>(sample);
    if (static_cast<std::size_t>(lag) < tickHistorySize - alien::PluginRuntime::blockSize && at >= static_cast<std::uint64_t>(lag)) {
        const double then = tickHistory[(at - static_cast<std::uint64_t>(lag)) % tickHistorySize];
        if (then >= 0.0) return then;
    }
    // Before playback began: the same distance back by tempo.
    return std::max(0.0, tempo.tickAfter(now, -lag / sampleRate));
}

void ToneEngine::mixBuses(int samples) noexcept {
    plugins->alignBypassingBuses(samples, busPlan);
    // Sources first: a bus feeding another has been mixed into that one's feed before the other runs.
    for (int k = 0; k < alien::maxBuses; ++k) {
        const int b = busPlan.order[static_cast<std::size_t>(k)];
        const auto index = static_cast<std::size_t>(b);
        plugins->processBus(b, samples, busPlan);
        auto strip = buses[index].snapshot().asTrack();
        // Its lanes are behind this bus's own FX and whatever it waits for.
        mixAutomationTick = automationTickAt(0, mixStages.faders + busPlan.outputLatency[index] + busPlan.outputDelay[index], songTempo());
        strip.gain = mixAutomated(alien::automation::MixStage::bus, b, alien::automation::Parameter::volume, strip.gain);   // PARITY-33 part 5
        strip.pan = mixAutomated(alien::automation::MixStage::bus, b, alien::automation::Parameter::pan, strip.pan);
        strip.mute = mixMuted(alien::automation::MixStage::bus, b, strip.mute);
        {   // ROADMAP 7.2: a bus that follows a VCA fader is scaled and muted by it (the bus's own settings are untouched)
            const int vca = buses[index].vca.load(std::memory_order_relaxed);
            if (vca >= 0 && vca < alien::maxVcas) alien::applyVca(vcas[static_cast<std::size_t>(vca)].snapshot(), strip.gain, strip.mute);
        }
        // Under dim solo every bus stays open: the tracks left out were already turned down.
        strip.solo = cueOutput.soloDim.load(std::memory_order_relaxed) > 0.0f
            || soloState.busHeard(b, buses[index].active.load() && strip.solo);
        busMixers[index].setTarget(strip, soloState.any);
        float peak = 0.0f;
        auto& buffer = plugins->buses[index];
        const int destination = busPlan.output[index];
        auto& into = destination >= 0 ? plugins->busFeed[static_cast<std::size_t>(destination)] : plugins->master;
        // T1-04 D27: a bus with nothing in it this block, after its FX and alignment, whose fader has
        // finished gliding, would only add zeros to its destination and meter nothing. Its key is still silence.
        if (!stemCapture && busMixers[index].settled() && silentBlock(buffer, samples)) {
            plugins->silentBusKey(index, samples);
            for (int i = 0; i < samples; ++i) tapStore(alien::busTapBase + b, i, 0.0f, 0.0f);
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
            tapStore(alien::busTapBase + b, i, l, r);
            into.addSample(0, i, l); into.addSample(1, i, r);
        }
        buses[index].peak.store(peak, std::memory_order_relaxed);
    }
}

bool ToneEngine::silentBlock(const juce::AudioBuffer<float>& buffer, int samples) noexcept {
    for (int c = 0; c < 2; ++c) {
        const float* data = buffer.getReadPointer(c);
        for (int i = 0; i < samples; ++i) if (data[i] != 0.0f) return false;
    }
    return true;
}

void ToneEngine::cancelRackRequests() noexcept {
    requestedRackClip.store(alien::rack::RackPlayer::noLaunchRequest);
    sceneRackClip.store(alien::rack::RackPlayer::noLaunchRequest);
    synchronizedRackSource = alien::rack::RackPlayer::noLaunchRequest;
    synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
    for (std::size_t t = 0; t < sessionTracks; ++t) {
        requestedTrackRackClip[t].store(alien::rack::RackPlayer::noLaunchRequest);
        sceneTrackRackClip[t].store(alien::rack::RackPlayer::noLaunchRequest);
    }
}

// PARITY-33: the Song's Channel Rack lanes, once per block; the rack's own smoothing glides between blocks. A lane being
// written plays the channel's own control. With no tick (not playing the Song) every channel goes back to its controls.
void ToneEngine::applyChannelAutomation(double tick) noexcept {
    rackPlayer.clearAutomation();
    if (tick < 0.0 || song == nullptr) return;
    std::array<std::uint64_t, alien::automation::channelParameters> writing{};
    for (std::size_t p = 0; p < writing.size(); ++p) writing[p] = channelWriting[p].load(std::memory_order_relaxed);
    for (const auto& channel : song->channelLanes) {
        const auto& lane = channel.lane;
        auto* into = rackPlayer.automationFor(channel.slot);
        if (into == nullptr || !lane.enabled || lane.points.empty()) continue;
        if ((writing[static_cast<std::size_t>(alien::automation::channelParameter(lane.parameter))] >> static_cast<unsigned>(channel.slot)) & 1u) continue;
        const float value = lane.valueAt(tick, 0.0f);
        if (lane.parameter == alien::automation::Parameter::volume) { into->hasVolume = true; into->volume = std::clamp(value, 0.0f, 1.0f); }
        else if (lane.parameter == alien::automation::Parameter::pan) { into->hasPan = true; into->pan = std::clamp(value, -1.0f, 1.0f); }
        else { into->hasMute = true; into->muted = value >= 0.5f; }
    }
}

void ToneEngine::renderRack(int samples, bool running, bool timelineRunning, bool startSelected) noexcept {
    auto& buses = *rackBuses;
    std::array<float*, alien::rack::RackPlayer::busCount> left{}, right{};
    for (std::size_t b = 0; b < left.size(); ++b) {
        std::fill_n(buses.left[b].begin(), samples, 0.0f);
        std::fill_n(buses.right[b].begin(), samples, 0.0f);
        left[b] = buses.left[b].data(); right[b] = buses.right[b].data();
    }
    if (timelineRunning)
        rackPlayer.processTimeline(*rackSnapshot, rackSamples, true, rackHits.raw(), rackHitCount, clockTempo(2), static_cast<int>(tracksInUse),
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

void ToneEngine::renderRackPlugins(int samples) noexcept {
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
        const float level = rackPlayer.audible(snap, c) ? rackPlayer.channelGain(c) : 0.0f;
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

void ToneEngine::addTrackInputs(int samples, int offset) noexcept {
    for (std::size_t t = 0; t < blockTracks; ++t) {
        auto& controls = tracks[t];
        if(plugins->racks[t].frozen)continue;
        const bool armed = controls.armed.load(std::memory_order_relaxed);
        const int monitor = controls.monitor.load(std::memory_order_relaxed);
        const bool monitoring = monitor == static_cast<int>(alien::InputMonitor::always)
            || (monitor == static_cast<int>(alien::InputMonitor::automatic) && armed);
        if (!armed && !monitoring) continue;
        const int first = controls.input.load(std::memory_order_relaxed);
        const float* left = inputChannel(first, offset);
        const float* right = controls.stereoInput.load(std::memory_order_relaxed) ? inputChannel(first + 1, offset) : left;
        if (left == nullptr && right == nullptr) continue;
        // Internal audio is already in the mix, and heard again it would feed back: it is metered and recorded, never monitored.
        const bool heard = monitoring && !alien::isInternalInput(first);
        float peak = 0.0f;
        for (int i = 0; i < samples; ++i) {
            float l = left != nullptr ? left[i] : 0.0f, r = right != nullptr ? right[i] : 0.0f;
            if (!std::isfinite(l)) l = 0.0f;
            if (!std::isfinite(r)) r = 0.0f;
            peak = std::max({peak, std::abs(l), std::abs(r)});
            if (heard) { plugins->tracks[t].addSample(0, i, l); plugins->tracks[t].addSample(1, i, r); }
        }
        if (peak > controls.inputPeak.load(std::memory_order_relaxed)) controls.inputPeak.store(peak, std::memory_order_relaxed);
    }
}

// Which internal taps something is recording from this block, and what each one's recording reads: the
// ring, tapDelay samples back. A tap that was not wanted last block starts from silence, never from
// what it held the last time it was used.
void ToneEngine::prepareTaps(int samples) noexcept {
    tapWanted.fill(false);
    const auto want = [this](int input) { if (const int tap = alien::internalTapOf(input); tap >= 0 && taps.reserved(static_cast<std::size_t>(tap))) tapWanted[static_cast<std::size_t>(tap)] = true; };
    for (std::size_t t = 0; t < blockTracks; ++t)
        if (tracks[t].armed.load(std::memory_order_relaxed) && !plugins->racks[t].frozen) want(tracks[t].input.load(std::memory_order_relaxed));
    if (loopTake != nullptr) want(loopTake->input);
    if (recording.audioTake.load(std::memory_order_relaxed))
        for (std::size_t t = 0; t < blockTracks; ++t)
            if (songTake->sinks[t].load(std::memory_order_acquire) != nullptr) want(tracks[t].input.load(std::memory_order_relaxed));
    const int count = std::min(samples, tapViewLength);
    for (int tap = 0; tap < alien::internalTapCount; ++tap) {
        const auto index = static_cast<std::size_t>(tap);
        if (!tapWanted[index]) { tapWasWanted[index] = false; continue; }
        if (!tapWasWanted[index]) {
            for (auto& side : taps[index].ring) side.fill(0.0f);
            tapWasWanted[index] = true;
        }
        for (int side = 0; side < 2; ++side) {
            const auto& ring = taps[index].ring[static_cast<std::size_t>(side)];
            auto& view = taps[index].view[static_cast<std::size_t>(side)];
            for (int i = 0; i < count; ++i)
                view[static_cast<std::size_t>(i)] = ring[static_cast<std::size_t>((tapPosition + static_cast<std::uint64_t>(i) + tapRing - tapDelay) & (tapRing - 1))];
        }
    }
}

void ToneEngine::captureSongTake(int samples, int offset) noexcept {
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
            const float* left = inputChannel(input, offset);
            const float* right = sink->channels == 2 ? inputChannel(input + 1, offset) : nullptr;
            const float* from[2]{left != nullptr ? left + first : nullptr,
                                 right != nullptr ? right + first : nullptr};
            // A missing channel (the device lost it) records silence instead of shifting the take.
            sink->append(from, sink->channels, count);
        }
        take.frames.fetch_add(static_cast<std::uint64_t>(count), std::memory_order_release);
    }
    if (ending != alien::SongTakeCapture::notEnded) endSongTake(ending);
}

void ToneEngine::endSongTake(int reason) noexcept {
    songTake->ended.store(reason, std::memory_order_relaxed);
    endRecording();
}

void ToneEngine::letGoOfReplacedAudio(std::uint64_t request) noexcept {
    for (std::size_t t = 0; t < boundSlots; ++t) { clearTrack(t, true); trackLanes[t].boundary = -1.0; }
    stopClipPlayers();
    audioClipMode.fill(false);
    for (std::size_t t = 0; t < readySlots(); ++t) {
        drumSamplers[t].stop();
        for (int pad = 0; pad < alien::drumPadCount; ++pad) {
            drumSamplers[t].setSample(pad, drumKits.ready(t).samples[static_cast<std::size_t>(pad)].load());
            drumSamplers[t].setPad(pad, drumKits.ready(t).pads[static_cast<std::size_t>(pad)].load());
        }
    }
    rackPlayer.stop();
    releaseAnswered = request;
    audioReleaseDone.store(request, std::memory_order_release);
}

void ToneEngine::letGoOfEditedAudio(std::uint64_t request) noexcept {
    for (std::size_t t = 0; t < boundSlots; ++t) {
        const double boundary = trackLanes[t].boundary;
        trackLanes[t] = {};
        trackLanes[t].boundary = boundary;
    }
    stopClipPlayers();
    audioClipMode.fill(false);
    for (std::size_t t = 0; t < readySlots(); ++t) {
        drumSamplers[t].stop();
        for (int pad = 0; pad < alien::drumPadCount; ++pad) {
            drumSamplers[t].setSample(pad, drumKits.ready(t).samples[static_cast<std::size_t>(pad)].load());
            drumSamplers[t].setPad(pad, drumKits.ready(t).pads[static_cast<std::size_t>(pad)].load());
        }
    }
    rackPlayer.stop();   // a Channel Rack sample re-decoded in place (no undo step) may still be ringing
    editedAnswered = request;
    editedAudioDone.store(request, std::memory_order_release);
}

void ToneEngine::stopClipPlayers() noexcept {
    for (auto& player : audioPlayers) player.stop();
    for (auto& player : tailPlayers) player.stop();
    for (auto& tail : tails) tail = {};
}

void ToneEngine::endTail(std::size_t track, bool hard) noexcept {
    if (!tails[track].active) return;
    if (hard) tailPlayers[track].stop();
    else { tailPlayers[track].release(timelineFadeSamples); tailPlayers[track].cancelPending(); }
    tails[track] = {};
}

const alien::timeline::Region* ToneEngine::crossfadePartner(std::size_t track, const alien::timeline::Region& region) const noexcept {
    // Timeline boundaries are on integer ticks. One tick before this region finds an adjacent predecessor.
    const auto* left = arrangementMailbox.regionsAt(region.row, static_cast<double>(region.start) - 1.0).current;
    if (left != nullptr && left->end() == region.start && !left->muted && left->fadeOut == 0
        && song->clipFor(*left, track).audio != nullptr) return left;
    return nullptr;
}

void ToneEngine::startTail(std::size_t track, const alien::timeline::Region& region) noexcept {
    const auto* left = crossfadePartner(track, region);
    if (left == nullptr || left->araRendered) return;
    const auto* audio = song->clipFor(*left, track).audio;
    if (audio->streamed() && !left->liveWarp() && (left->reversed || left->loopSource)) return;   // as startTrackRegion: not from a published song
    auto& tail = tails[track];
    tail = {}; tail.active = true; tail.start = static_cast<double>(region.start);
    tail.end = static_cast<double>(region.start + region.crossfade); tail.gain = left->gain; tail.curve = region.crossfadeCurve;
    tail.audio = audio; tail.origin = left->start; tail.audioOffset = left->audioOffset;
    tail.offset = left->offset; tail.volume.set(left->volumeEnvelope, left->volumeLoop); tail.pan.set(left->panEnvelope, left->panLoop);
    if (left->liveWarp()) {
        if (audio->streamed() && song->windowFor(left->id) == nullptr) { tail = {}; return; }
        tailPlayers[track].stop();
        tail.liveWarp = left;
        resetLiveStretch(track, true);
        return;
    }
    const double frame = tailFrame(tail, left->reversed, left->loopSource);
    if (frame < 0.0 || frame >= static_cast<double>(audio->frames)) { tail = {}; return; }
    auto& player = tailPlayers[track];
    player.queue(audio, 1, frame);
    if (!player.launchPendingNow(sampleRate, frame, timelineFadeSamples, left->reversed, left->loopSource,
                                 left->audioOffset * audio->sampleRate) && player.hasPending()) tail.waiting = true;
}

// Where in its source a region is, `forward` frames after the source's start (its audio offset included). A looped
// region joined after its first time round starts inside the loop.
static double playedFrame(const alien::SessionAudioClip& clip, double forward, double audioOffset, bool reversed, bool looped) noexcept {
    const double frames = static_cast<double>(clip.frames);
    const double loopStart = std::clamp(audioOffset * clip.sampleRate, 0.0, std::max(0.0, frames - 1.0));
    return alien::playedSourceFrame(forward, frames, loopStart, reversed, looped, [](double a, double b) { return std::fmod(a, b); });
}

double ToneEngine::tailFrame(const CrossfadeTail& tail, bool reversed, bool looped) const noexcept {
    const double seconds = tail.audioOffset + songTempo().secondsBetween(static_cast<double>(tail.origin), timelineTick);
    const double forward = seconds * tail.audio->sampleRate;
    return playedFrame(*tail.audio, forward, tail.audioOffset, reversed, looped);
}

void ToneEngine::advanceTail(std::size_t track, double at) noexcept {
    auto& tail = tails[track];
    if (!tail.active) return;
    if (at >= tail.end) { tailPlayers[track].stop(); tail = {}; return; }
    if (!tail.waiting) return;
    auto& player = tailPlayers[track];
    if (!player.hasPending()) { tail.waiting = false; return; }
    if (player.pendingReady() || player.pendingFailed()) {
        player.launchPendingNow(sampleRate, tailFrame(tail, false, false), timelineFadeSamples);
        if (!player.hasPending()) tail.waiting = false;
    }
}

const alien::timeline::Region* ToneEngine::regionNow(int row, double& boundary, const alien::timeline::Region** upcoming) const noexcept {
    const auto regions = arrangementMailbox.regionsAt(row, timelineTick + tickEpsilon);
    boundary = std::numeric_limits<double>::infinity();
    if (regions.current != nullptr) boundary = static_cast<double>(regions.current->end());
    else if (regions.upcoming != nullptr) boundary = static_cast<double>(regions.upcoming->start);
    if (upcoming != nullptr) *upcoming = regions.upcoming;
    return regions.current;
}

void ToneEngine::adoptSessionLoop() noexcept {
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

void ToneEngine::recordSessionLoop(int i, int offset) noexcept {
    if (loopTake->overdub()) { overdubSessionLoop(i, offset); return; }
    auto& take = *loopTake;
    auto& clip = *take.clip;
    if (take.state.load(std::memory_order_relaxed) == alien::SessionLoopCapture::waiting) {
        if (!rolls[0].launchBoundaryDue(take.quantization)) return;
        take.state.store(alien::SessionLoopCapture::recording, std::memory_order_relaxed);
    }
    if (take.sinceStart >= take.latency && take.written < clip.frames) {
        const float* left = inputChannel(take.input, offset);
        const float* right = take.stereo ? inputChannel(take.input + 1, offset) : nullptr;
        const float l = left != nullptr ? left[i] : 0.0f;
        clip.left[take.written] = std::isfinite(l) ? l : 0.0f;
        if (take.stereo) { const float r = right != nullptr ? right[i] : l; clip.right[take.written] = std::isfinite(r) ? r : 0.0f; }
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

void ToneEngine::endSessionOverdub(bool finished) noexcept {
    auto& take = *loopTake;
    if (!finished && take.playing && take.track >= 0 && static_cast<std::size_t>(take.track) < sessionTracks)
        audioPlayers[static_cast<std::size_t>(take.track)].replaceActive(take.clip.get(), take.source.get());
    take.state.store(finished ? alien::SessionLoopCapture::done : alien::SessionLoopCapture::cancelled, std::memory_order_release);
    loopTake = nullptr;
}

void ToneEngine::overdubSessionLoop(int i, int offset) noexcept {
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
        const float* left = inputChannel(take.input, offset);
        const float* right = take.stereo ? inputChannel(take.input + 1, offset) : nullptr;
        float l = left != nullptr ? left[i] : 0.0f;
        float r = right != nullptr ? right[i] : l;
        l = std::isfinite(l) ? l : 0.0f; r = std::isfinite(r) ? r : 0.0f;
        const auto frame = (take.startFrame + take.written) % clip.frames;
        if (clip.channels == 2) { clip.left[frame] += l; clip.right[frame] += r; }
        else clip.left[frame] += take.stereo ? 0.5f * (l + r) : l;
        ++take.written;
    }
    ++take.sinceStart;
    if (!take.continuous && take.written >= clip.frames) endSessionOverdub(true);
}

void ToneEngine::clearTrack(std::size_t track, bool hard, bool keepTail, bool keepQueued) noexcept {
    auto send = PatternSend{this, track};
    rolls[track].stop(send);
    followSounding[track].clear();
    restoreMidiClipCc(track);
    if (!keepTail) endTail(track, hard);
    if (hard) { flushMidiFx(track); if (!keepQueued || audioPlayers[track].isPlaying()) audioPlayers[track].stop(); trackSynths[track].allSoundOff(); drumSamplers[track].stop(0); noteGates[track].clear(); }
    else {
        audioPlayers[track].release(timelineFadeSamples);
        if (trackLanes[track].audioWaiting) audioPlayers[track].cancelPending();   // its audio never started
    }
    audioClipMode[track] = false;
    const double boundary = trackLanes[track].boundary;
    trackLanes[track] = {};
    trackLanes[track].boundary = boundary;
}

void ToneEngine::releaseTrackSlot(std::size_t track) noexcept {
    rolls[track].unload(PatternSend{this, track});
    followSounding[track].clear();
    flushMidiFx(track);
    endTail(track, true); audioPlayers[track].stop(); audioClipMode[track] = false; trackLanes[track] = {};
    trackSynths[track].allSoundOff(); drumSamplers[track].stop();
    if (plugins->hasInstrument(track)) plugins->silence(track);
    noteGates[track].clear();
    const int slot = static_cast<int>(track + 1);   // its rack occurrence stops at the next launch boundary
    if (rackPlayer.playingClip(slot) != 0 || rackPlayer.waitingClip(slot) != alien::rack::RackPlayer::noLaunchRequest)
        requestedTrackRackClip[track].store(0);
    sceneTrackRackClip[track].store(alien::rack::RackPlayer::noLaunchRequest);
}

void ToneEngine::startTrackRegion(std::size_t track, const alien::timeline::Region& region) noexcept {
    auto send = PatternSend{this, track};
    const auto& clip = song->clipFor(region, track);
    const double into = std::max(0.0, timelineTick - static_cast<double>(region.start));
    auto& lane = trackLanes[track];
    lane.active = true; lane.source = region.source; lane.clip = region.clip; lane.start = region.start; lane.end = region.end();
    lane.offset = region.offset; lane.audioOffset = region.audioOffset; lane.gain = region.gain;
    lane.volume.set(region.volumeEnvelope, region.volumeLoop); lane.pan.set(region.panEnvelope, region.panLoop);
    restoreMidiClipCc(track);
    lane.velocity.set(region.velocityEnvelope, region.velocityLoop); lane.cc.set(region.ccEnvelope, region.ccLoop);
    lane.ccController = region.ccController;
    lane.fadeIn = region.fadeIn; lane.fadeOut = region.fadeOut; lane.loopSource = region.loopSource; lane.reversed = region.reversed; lane.audio = clip.audio;
    lane.fadeInCurve = region.fadeInCurve; lane.fadeOutCurve = region.fadeOutCurve; lane.crossfadeCurve = region.crossfadeCurve;
    lane.crossfade = clip.audio != nullptr ? region.crossfade : 0;
    if (clip.audio != nullptr && region.crossfade > 0 && !tails[track].active && into < static_cast<double>(region.crossfade))
        startTail(track, region);
    if (region.liveWarp()) {
        audioPlayers[track].stop();
        if (clip.audio != nullptr && (!clip.audio->streamed() || song->windowFor(region.id) != nullptr)) {
            lane.liveWarp = &region;
            lane.liveFadeLeft = timelineFadeSamples;
            resetLiveStretch(track, false);
        }
        audioClipMode[track] = true;
        return;
    }
    if (clip.audio != nullptr) {
        // The stream service reads forward. A published song gives a reversed or looped disk clip a stand-in that is
        // already in playing order (StreamedClipView.h), with the flags cleared; a snapshot without one plays forward once.
        const bool reverse = region.reversed && !clip.audio->streamed();
        const bool loopSource = region.loopSource && !clip.audio->streamed();
        lane.reversed = reverse; lane.loopSource = loopSource;
        const double seconds = region.audioOffset
            + songTempo().secondsBetween(static_cast<double>(region.start), static_cast<double>(region.start) + into);
        const double forwardFrame = seconds * clip.audio->sampleRate;
        const double startFrame = playedFrame(*clip.audio, forwardFrame, region.audioOffset, reverse, loopSource);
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
            (static_cast<double>(region.offset) + into) / alien::timeline::ticksPerStep, send, lane.cc.count == 0);
    }
}

void ToneEngine::syncTrack(std::size_t track) noexcept {
    const alien::timeline::Region* upcoming = nullptr;
    syncTrackNow(track, upcoming);
    noteUpcoming(trackLanes[track], track, upcoming);
}

void ToneEngine::noteUpcoming(TimelineLane& lane, std::size_t track, const alien::timeline::Region* next) noexcept {
    lane.nextAudio = nullptr; lane.prefetchAt = -1.0; lane.prefetched = false;
    if (next == nullptr || next->muted || next->araRendered) return;
    const auto& clip = song->clipFor(*next, track);
    if (next->liveWarp()) {   // its disk window goes to where it starts, unless it is still being heard
        if (clip.audio != nullptr && clip.audio->streamed() && next != lane.liveWarp && next != tails[track].liveWarp)
            if (auto* window = song->windowFor(next->id))
                window->want(alien::liveWindowFrame(*clip.audio, *next, static_cast<double>(next->start)), next->reversed);
        return;
    }
    if (clip.audio == nullptr || !clip.audio->streamed()) return;
    lane.nextAudio = clip.audio; lane.nextAudioOffset = next->audioOffset;
    lane.prefetchAt = songTempo().tickAfter(static_cast<double>(next->start), -timelinePrefetchSeconds);
}

void ToneEngine::prefetchNext(std::size_t track) noexcept {
    auto& lane = trackLanes[track];
    lane.prefetched = true;
    const double startFrame = lane.nextAudioOffset * lane.nextAudio->sampleRate;
    if (lane.audioWaiting || startFrame >= static_cast<double>(lane.nextAudio->frames)) return;
    if (!audioPlayers[track].pendingMatches(lane.nextAudio, startFrame)) audioPlayers[track].queue(lane.nextAudio, 1, startFrame);
}

void ToneEngine::launchWaiting(std::size_t track) noexcept {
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

void ToneEngine::syncTrackNow(std::size_t track, const alien::timeline::Region*& upcoming) noexcept {
    auto& lane = trackLanes[track];
    const auto* region = regionNow(static_cast<int>(track), lane.boundary, &upcoming);
    // An ARA plug-in renders this one, so the engine stays silent for it. The engine's own side of a crossfade into it
    // is still the engine's to play (PLUG-01).
    const auto* rendered = region != nullptr && region->araRendered && !region->muted ? region : nullptr;
    if (region != nullptr && (region->muted || region->araRendered)) region = nullptr;
    if (region == nullptr) {
        fadeIntoRendered(track, rendered);
        return;
    }
    const auto& clip = song->clipFor(*region, track);
    // The same content keeps playing through any edit that does not move it: a region made longer or
    // shorter, or trimmed at the front, is the same sound starting or stopping elsewhere.
    // A live-warped streamed clip reads backwards and round its loop itself (its window follows), as startTrackRegion sets it.
    const bool whole = clip.audio == nullptr || !clip.audio->streamed() || region->liveWarp();
    const bool effectiveReversed = region->reversed && whole;
    const bool effectiveLoopSource = region->loopSource && whole;
    const bool same = lane.active && lane.source == region->source && lane.clip == region->clip && lane.audio == clip.audio
        && lane.reversed == effectiveReversed && lane.loopSource == effectiveLoopSource
        && (lane.liveWarp != nullptr) == region->liveWarp()
        && sameOrigin(lane, *region, clip.audio != nullptr);
    if (same) {
        if (lane.liveWarp != nullptr) lane.liveWarp = region;
        lane.start = region->start; lane.end = region->end(); lane.offset = region->offset; lane.audioOffset = region->audioOffset;
        lane.gain = region->gain; lane.fadeIn = region->fadeIn; lane.fadeOut = region->fadeOut;
        lane.volume.set(region->volumeEnvelope, region->volumeLoop); lane.pan.set(region->panEnvelope, region->panLoop);
        if (region->ccEnvelope.empty() || region->ccController != lane.ccController) restoreMidiClipCc(track);
        lane.velocity.set(region->velocityEnvelope, region->velocityLoop); lane.cc.set(region->ccEnvelope, region->ccLoop);
        lane.ccController = region->ccController;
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
            rolls[track].setSourceCcEnabled(lane.cc.count == 0, send);
            if (clip.pattern->loopSteps == rolls[track].loopLengthSteps()) rolls[track].updatePattern(*clip.pattern, send);
            else { clearTrack(track, false); startTrackRegion(track, *region); }
        }
        return;
    }
    const bool replacesAudio = clip.audio != nullptr;
    // Reaching a crossfade: the clip that is ending plays on, on the tail player, while this one comes in.
    const bool crossing = replacesAudio && crossesInto(lane, *region);
    endTail(track, false);
    if (crossing && audioPlayers[track].handOffActive(tailPlayers[track])) continueAsTail(track, lane, *region);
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

bool ToneEngine::crossesInto(const TimelineLane& lane, const alien::timeline::Region& next) const noexcept {
    return next.crossfade > 0 && lane.active && lane.audio != nullptr && !lane.audioWaiting && lane.end == next.start
        && lane.fadeOut == 0 && timelineTick < static_cast<double>(next.start + next.crossfade);
}

void ToneEngine::continueAsTail(std::size_t track, const TimelineLane& from, const alien::timeline::Region& next) noexcept {
    auto& tail = tails[track];
    tail.active = true; tail.start = static_cast<double>(next.start);
    tail.end = static_cast<double>(next.start + next.crossfade); tail.gain = from.gain; tail.curve = next.crossfadeCurve;
    tail.audio = from.audio; tail.origin = from.start; tail.audioOffset = from.audioOffset;
    tail.offset = from.offset; tail.volume = from.volume; tail.pan = from.pan;
}

void ToneEngine::fadeIntoRendered(std::size_t track, const alien::timeline::Region* next) noexcept {
    auto& lane = trackLanes[track];
    auto& tail = tails[track];
    const bool fading = next != nullptr && next->crossfade > 0
        && timelineTick < static_cast<double>(next->start + next->crossfade);
    if (lane.active) {
        const bool crossing = next != nullptr && crossesInto(lane, *next);
        endTail(track, false);
        const bool handedOff = crossing && audioPlayers[track].handOffActive(tailPlayers[track]);
        if (handedOff) continueAsTail(track, lane, *next);   // before the lane is cleared: it reads it
        clearTrack(track, false, handedOff);
        if (!handedOff && fading) startTail(track, *next);
        return;
    }
    if (tail.active) {   // carry on, unless the edit took the crossfade away
        if (fading && static_cast<double>(next->start) == tail.start) {
            tail.end = static_cast<double>(next->start + next->crossfade); tail.curve = next->crossfadeCurve;
        } else endTail(track, false);
    } else if (fading) startTail(track, *next);
}

bool ToneEngine::sameOrigin(const TimelineLane& lane, const alien::timeline::Region& region, bool audio) const noexcept {
    if (!audio || region.liveWarp()) return region.start - region.offset == lane.start - lane.offset;
    // The source second at the region's start is where the lane's audio has got to there (within half a tick).
    const auto map = songTempo();
    const double apart = map.secondsBetween(static_cast<double>(lane.start), static_cast<double>(region.start))
        - (region.audioOffset - lane.audioOffset);
    return std::abs(apart) < alien::timeline::secondsForTicks(0.5, map.tempoAt(static_cast<double>(region.start)));
}

double ToneEngine::rackStepTick(std::int64_t n) const noexcept {
    const double swing = std::clamp(static_cast<double>(rackSnapshot->swing), 0.0, 1.0);
    return static_cast<double>(n) * alien::timeline::ticksPerStep + ((n & 1) != 0 ? swing * 0.5 * alien::timeline::ticksPerStep : 0.0);
}

void ToneEngine::syncRackLane(int index) noexcept {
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

void ToneEngine::fireRackSteps(int sample) noexcept {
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

// Audio thread. Stopped, or as Play begins: asks the disk for what each track plays first at `tick` (a long clip, or
// a warped clip's cache), so it is there when the transport starts instead of arriving late and fading in.
void ToneEngine::loadAtPlayPosition(double tick) noexcept {
    for (std::size_t t = 0; t < blockTracks; ++t) {
        auto& player = audioPlayers[t];
        if (player.isPlaying()) continue;
        const auto* region = arrangementMailbox.regionsAt(static_cast<int>(t), tick + tickEpsilon).current;
        if (region != nullptr && !region->muted && !region->araRendered && !region->liveWarp()) {
            const auto* audio = song->clipFor(*region, t).audio;
            if (audio != nullptr && audio->streamed()) {
                const double into = std::max(0.0, tick - static_cast<double>(region->start));
                const double frame = audio->sampleRate * (region->audioOffset
                    + songTempo().secondsBetween(static_cast<double>(region->start), static_cast<double>(region->start) + into));
                if (frame >= 0.0 && frame < static_cast<double>(audio->frames)) {
                    if (!player.pendingMatches(audio, frame, 0.5)) player.queue(audio, 1, frame);
                    continue;
                }
            }
        }
        if (player.hasPending()) player.forgetPending();
    }
}

void ToneEngine::seekTimeline(double tick, bool hard, bool keepQueued) noexcept {
    if (hard) {
        samplePreview.cancelAligned();
        for (auto& output : midiOutputs) output.reset();
    }
    setTimelineTick(std::max(0.0, tick));
    loopArmed = syncSource.load(std::memory_order_relaxed) != alien::SyncSource::mtc
        && timelineTick < static_cast<double>(song->timeline.loopEnd);
    for (std::size_t t = 0; t < boundSlots; ++t) { clearTrack(t, hard, false, keepQueued); trackLanes[t].boundary = -1.0; }   // look again at the new place
    for (auto& lane : rackLaneState) lane = {};
    rackLaneReset.fill(true);
    if (hard) rackPlayer.stop();
}

void ToneEngine::resyncTimeline() noexcept {
    loopArmed = syncSource.load(std::memory_order_relaxed) != alien::SyncSource::mtc
        && timelineTick < static_cast<double>(song->timeline.loopEnd);
    for (auto& lane : trackLanes) lane.boundary = -1.0;
    for (auto& lane : rackLaneState) lane.boundary = -1.0;
}

bool ToneEngine::timelineSample(int sample) noexcept {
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

void ToneEngine::crossTempoChange(double previous) noexcept {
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

void ToneEngine::setTimelineTick(double tick) noexcept {
    timelineTick = timelineSegmentBase = tick;
    timelineSegmentSamples = 0;
    timelineRate = songRate(tick);
    timelineNextTempo = songTempo().nextChange(tick);
}

void ToneEngine::stopMidiDrums() noexcept {
    for (std::size_t t=0;t<sessionTracks;++t) if (plugins->hasInstrument(t)) plugins->silence(t,1);
    for (std::size_t t=0;t<readySlots();++t) drumSamplers[t].stopSourcesFrom(8);
}

alien::RecordPosition ToneEngine::recordPositionNow(std::size_t track) const noexcept {
    const auto& roll = rolls[track];
    const int loopTicks = roll.loopLengthSteps() * alien::PianoRollPattern::ticksPerStep;
    const double steps = roll.positionStep();
    const double ticks = steps < 0.0 ? 0.0 : steps * alien::PianoRollPattern::ticksPerStep;
    const double delaySamples = deviceLatencySamples.load(std::memory_order_relaxed)
        + recording.latencyOffsetMs.load(std::memory_order_relaxed) * sampleRate / 1000.0 + liveAgeSamples;
    const auto shift = std::llround(delaySamples * alien::ticksPerSample(bpm.load(), sampleRate));
    return alien::recordPosition(roll.cycleCount(), ticks, shift, loopTicks);
}

bool ToneEngine::validRecordingTarget(int track, int scene) const noexcept {
    return track >= 0 && track < std::clamp(activeTracks.load(std::memory_order_relaxed), 1, static_cast<int>(sessionTracks))
        && scene >= 0 && scene < alien::maxSessionScenes;
}

void ToneEngine::pushRecordEvent(alien::RecordEventKind kind, int note, float velocity, int channel, const alien::RecordEvent* expression, int track) noexcept {
    const int target = recording.targetTrack.load(std::memory_order_relaxed);
    const bool validTarget = target >= 0 && target < static_cast<int>(sessionTracks);
    if (!validTarget && kind != alien::RecordEventKind::end && kind != alien::RecordEventKind::refused) return;
    // A refused take still reports its end so the GUI is never left waiting.
    auto position = validTarget && static_cast<std::size_t>(target) < boundSlots
        ? recordPositionNow(static_cast<std::size_t>(target)) : alien::RecordPosition{};
    if (recording.songMidi.load(std::memory_order_relaxed)) {   // REQ-01: a place in the Song, not in a clip's loop
        const double delaySamples = deviceLatencySamples.load(std::memory_order_relaxed)
            + recording.latencyOffsetMs.load(std::memory_order_relaxed) * sampleRate / 1000.0 + liveAgeSamples;
        position = {songMidiPass, static_cast<std::int32_t>(std::clamp(std::llround(timelineTick - delaySamples * timelineRate),
                                                                       0ll, static_cast<long long>(std::numeric_limits<std::int32_t>::max())))};
    }
    alien::RecordEvent event{kind, static_cast<std::uint8_t>(std::clamp(note, 0, kind == alien::RecordEventKind::controller ? 129 : 127)), velocity, position.cycle, position.tick,
                             recording.take.load(std::memory_order_relaxed), static_cast<std::uint8_t>(std::clamp(channel, 0, 16))};
    event.track = static_cast<std::int16_t>(track);
    if (expression != nullptr) { event.bendCents = expression->bendCents; event.pressure = expression->pressure; event.slide = expression->slide; }
    recording.events.push(event);
}

void ToneEngine::noteExpressionChange(int channel, int controller, int value) noexcept {
    if (channel < 0 || channel > 15 || !mpeMode.load(std::memory_order_relaxed)) return;
    auto& c = expressionNow[static_cast<std::size_t>(channel + 1)];
    if (controller == 128) c.bendCents = static_cast<std::int16_t>(std::lround((std::clamp(value, 0, 16383) - 8192) * 4800.0 / 8192.0));
    else if (controller == 129) c.pressure = static_cast<std::uint8_t>(std::clamp(value, 0, 127));
    else if (controller == 74) c.slide = static_cast<std::uint8_t>(std::clamp(value, 0, 127));
    else return;
    expressionChanged |= 1u << channel;
}

void ToneEngine::flushExpressionChanges() noexcept {
    if (expressionChanged == 0) return;
    const auto changed = expressionChanged; expressionChanged = 0;
    if (recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::recording) return;
    const int target = recording.targetTrack.load(std::memory_order_relaxed);
    if (!validRecordingTarget(target, recording.targetScene.load(std::memory_order_relaxed))) return;
    for (int channel = 1; channel <= 16; ++channel)
        if ((changed >> (channel - 1)) & 1u)
            pushRecordEvent(alien::RecordEventKind::expression, 0, 0.0f, channel, &expressionNow[static_cast<std::size_t>(channel)]);
}

void ToneEngine::captureNote(int note, float velocity, int channel) noexcept {
    if (note < 0 || note > 127 || recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::recording) return;
    const int target = recording.targetTrack.load(std::memory_order_relaxed);
    const int scene = recording.targetScene.load(std::memory_order_relaxed);
    if (!validRecordingTarget(target, scene)) return;
    if (recording.songMidi.load(std::memory_order_relaxed)) {
        captureSongNote(target, note, velocity, channel);
        return;
    }
    const auto& roll = rolls[static_cast<std::size_t>(target)];
    if (!roll.isRunning() || roll.activeClipIndex() != scene) return;
    // Loop recording: a note struck after the last pass is not kept (its note-off still goes, to close a held note).
    if (velocity > 0) {
        const int passes = recording.passes.load(std::memory_order_relaxed), first = recording.firstCycle.load(std::memory_order_relaxed);
        if (passes > 0 && (first < 0 || recordPositionNow(static_cast<std::size_t>(target)).cycle >= first + passes)) return;
    }
    pushRecordEvent(velocity > 0 ? alien::RecordEventKind::noteOn : alien::RecordEventKind::noteOff, note, velocity, channel);
}

void ToneEngine::captureSongNote(int track, int note, float velocity, int channel) noexcept {
    if (note < 0 || note > 127 || recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::recording) return;
    if (track < 0 || track >= static_cast<int>(recording.songMidiTracks.size())
        || !recording.songMidiTracks[static_cast<std::size_t>(track)].load(std::memory_order_relaxed)) return;
    pushRecordEvent(velocity > 0 ? alien::RecordEventKind::noteOn : alien::RecordEventKind::noteOff, note, velocity, channel, nullptr, track);
}

// A Song take keeps the controller moves of each track that records its notes. With MPE on, bend, pressure and slide
// belong to single notes, so they are not written into a lane.
void ToneEngine::captureSongControl(int channel, int controller, int value, std::uint8_t source) noexcept {
    if (!recording.songMidi.load(std::memory_order_relaxed)
        || recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::recording) return;
    if (controller < 0 || controller > alien::MidiControllerPoint::channelPressure || (controller >= 120 && controller < 128)) return;
    if (mpeMode.load(std::memory_order_relaxed)
        && (controller == 74 || controller == alien::MidiControllerPoint::pitchBend || controller == alien::MidiControllerPoint::channelPressure)) return;
    alien::RecordEvent moved;
    moved.bendCents = static_cast<std::int16_t>(std::clamp(value, 0, alien::MidiControllerPoint::maxValue(controller)));
    for (std::size_t t = 0; t < readySlots() && t < recording.songMidiTracks.size(); ++t) {
        const auto& controls = tracks[t];
        if (!controls.armed.load(std::memory_order_relaxed) || !recording.songMidiTracks[t].load(std::memory_order_relaxed)) continue;
        const int selectedSource = controls.midiInputSource.load(std::memory_order_relaxed);
        const int selectedChannel = controls.midiInputChannel.load(std::memory_order_relaxed);
        if ((selectedSource >= 0 && selectedSource != source) || (selectedChannel != 0 && selectedChannel != channel)) continue;
        pushRecordEvent(alien::RecordEventKind::controller, controller, 0.0f, channel, &moved, static_cast<int>(t));
    }
}

void ToneEngine::endRecording() noexcept {
    if (recording.audioTake.load(std::memory_order_relaxed)
        && songTake->ended.load(std::memory_order_relaxed) == alien::SongTakeCapture::notEnded)
        songTake->ended.store(alien::SongTakeCapture::stopped, std::memory_order_relaxed);
    pushRecordEvent(alien::RecordEventKind::end, 0, 0.0f);
    recording.phase.store(alien::RecordControls::idle);
    recording.firstCycle.store(-1, std::memory_order_relaxed);
    recording.targetTrack.store(-1, std::memory_order_relaxed);
    recording.targetScene.store(-1, std::memory_order_relaxed);
    recording.songMidi.store(false, std::memory_order_relaxed);
    for (auto& track : recording.songMidiTracks) track.store(false, std::memory_order_relaxed);
}

void ToneEngine::resetRecordingForDeviceChange() noexcept {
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

void ToneEngine::beginRecording() noexcept {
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
    } else if (!validRecordingTarget(track, scene) || patternMode.load() != (recording.songMidi.load() ? 2 : 1)) {
        pushRecordEvent(alien::RecordEventKind::refused, 0, 0.0f); // tells the GUI the request was refused
        recording.targetTrack.store(-1, std::memory_order_relaxed);
        recording.targetScene.store(-1, std::memory_order_relaxed);
        return;
    }
    songMidiPass = 0; songMidiLastTick = 0.0; songNotesBeforePunchOut = false;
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

void ToneEngine::consumeExternalSync(double nowMs) noexcept {
    alien::SyncCommand command{};
    for (std::size_t i = 0; i < 256 && externalSync.consume(command); ++i) {
        if (command.source == alien::SyncSource::mtc) {
            if (syncSource.load(std::memory_order_relaxed) != alien::SyncSource::mtc
                || patternMode.load(std::memory_order_relaxed) != 2) continue;
            loopArmed = false;
            if (command.action == alien::SyncAction::stop) {
                if (playing.load(std::memory_order_relaxed)) {
                    const auto tick = static_cast<std::int64_t>(std::llround(timelineTick));
                    timelineSeek.storeFromAudio(tick);
                    timecodePosition.store(tick, std::memory_order_relaxed);
                }
                playing.store(false, std::memory_order_relaxed);
                continue;
            }
            if (command.action != alien::SyncAction::setTimecode) continue;
            const bool rolling = (command.flags & alien::timecodeRolling) != 0;
            const double ageMs = std::max(0.0, nowMs - command.timestamp);
            if (rolling && (ageMs >= alien::MtcSync::timeoutMs || arrangementPreparing.load(std::memory_order_relaxed))) continue;
            const double seconds = command.position + (rolling ? ageMs / 1000.0 : 0.0);
            const auto tempo = songTempo();
            const double length = static_cast<double>(song->timeline.length());
            const double target = std::clamp(tempo.tickAfter(0.0, seconds), 0.0, length);
            const auto tick = static_cast<std::int64_t>(std::llround(target));
            const bool run = rolling && target < length;
            // Hard seeks release notes. Let the Song clock run between timecode packets and correct only real drift.
            if (!run || !playing.load(std::memory_order_relaxed)
                || std::abs(tempo.secondsBetween(timelineTick, target)) > 0.075)
                timelineSeek.storeFromAudio(tick);
            timecodePosition.store(tick, std::memory_order_relaxed);
            playing.store(run, std::memory_order_relaxed);
            continue;
        }
        switch (command.action) {
        case alien::SyncAction::start: midiClockContinuePending = false; playing.store(true, std::memory_order_relaxed); break;
        case alien::SyncAction::stop: playing.store(false, std::memory_order_relaxed); break;
        case alien::SyncAction::continuePlayback: midiClockContinuePending = true; playing.store(true, std::memory_order_relaxed); break;
        case alien::SyncAction::setTempo: bpm.store(std::clamp(command.tempo, 30.0, 300.0), std::memory_order_relaxed); break;
        case alien::SyncAction::setTimecode: break;
        case alien::SyncAction::setPosition:
        case alien::SyncAction::setBeatPhase:
            if (patternMode.load(std::memory_order_relaxed) == 2) timelineSeek.storeFromAudio(static_cast<std::int64_t>(std::llround(command.position * alien::timeline::ticksPerBeat)));
            else transportBeat = command.position;
            break;
        }
    }
}

void ToneEngine::followLinkSession() noexcept {
    linkSeekTick = -1.0;
    const double requested = linkTempoRequest.exchange(0.0, std::memory_order_relaxed);
    if (syncSource.load(std::memory_order_relaxed) != alien::SyncSource::abletonLink || !linkSession->isEnabled()) {
        linkTransport.reset();
        return;
    }
    // What this block produces is heard after the output latency, so the session is read and written for then.
    const auto latency = sampleRate > 0.0 ? deviceLatencySamples.load(std::memory_order_relaxed) * 1.0e6 / sampleRate : 0.0;
    const auto heardAt = linkSession->clock().micros() + std::chrono::microseconds(std::llround(latency));
    auto state = linkSession->captureAudioSessionState();
    const auto step = linkTransport.step({bpm.load(std::memory_order_relaxed), playing.load(std::memory_order_relaxed)},
        requested, {state.tempo(), state.isPlaying()}, linkSession->numPeers(),
        arrangementPreparing.load(std::memory_order_acquire));
    const bool song = patternMode.load(std::memory_order_relaxed) == 2;
    const bool running = wasPlaying && wasMode == 2;
    const auto pending = timelineSeek.load(std::memory_order_relaxed);
    const double songBeat = (pending >= 0 ? static_cast<double>(pending) : running ? timelineTick : timelineStart)
        / alien::timeline::ticksPerBeat;
    if (step.commitTempo) state.setTempo(step.tempo, heardAt);
    if (step.commitPlaying) state.setIsPlaying(step.playing, heardAt);
    // Starting here: ask for the Song's own place, so that alone nothing moves.
    if (step.commitPlaying && step.playing) state.requestBeatAtTime(song ? songBeat : transportBeat, heardAt, 4.0);
    if (step.commitTempo || step.commitPlaying) linkSession->commitAudioSessionState(state);
    bpm.store(step.tempo, std::memory_order_relaxed);
    const double beat = state.beatAtTime(heardAt, 4.0);
    if (!song)
        transportBeat = std::max(0.0, beat);
    else if (step.playing && bounce.load(std::memory_order_relaxed) == nullptr) {
        if (const auto target = alien::linkSongSeek(songBeat, beat, 4.0, step.tempo, !running))
            linkSeekTick = *target * alien::timeline::ticksPerBeat;
    }
    playing.store(step.playing, std::memory_order_relaxed);
}

void ToneEngine::handleRecording() noexcept {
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
    } else if (phase != alien::RecordControls::idle && patternMode.load() != (recording.audioTake.load() || recording.songMidi.load() ? 2 : 1)) {
        endRecording(); // the view changed to one that does not play what the take records over
    } else if (phase == alien::RecordControls::recording && !playing.load()) {
        endRecording(); // playback was stopped
    } else if (phase == alien::RecordControls::recording && recording.songMidi.load(std::memory_order_relaxed)) {
        if (timelineTick < songMidiLastTick) ++songMidiPass;   // the Song looped (or was moved back)
        songMidiLastTick = timelineTick;
        // Punch: a take of notes alone ends once the punch-out has been heard (with audio, the audio capture ends it).
        const auto punchOut = recording.notePunchOut.load(std::memory_order_relaxed);
        if (punchOut >= 0 && !recording.audioTake.load(std::memory_order_relaxed)) {
            const double delaySamples = deviceLatencySamples.load(std::memory_order_relaxed)
                + recording.latencyOffsetMs.load(std::memory_order_relaxed) * sampleRate / 1000.0;
            if (timelineTick - delaySamples * timelineRate < static_cast<double>(punchOut)) songNotesBeforePunchOut = true;
            else if (songNotesBeforePunchOut) endRecording();
        }
    } else if (phase == alien::RecordControls::recording && !recording.audioTake.load(std::memory_order_relaxed)) {
        loopRecordingPass();
    }
}

void ToneEngine::loopRecordingPass() noexcept {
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

int ToneEngine::samplesUntilCountInEnds() const noexcept {
    if (recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::countIn) return std::numeric_limits<int>::max();
    const double perSample = clockTempo(patternMode.load()) / (sampleRate * 60.0);
    const double left = countInTotalBeats - countInBeats;
    if (!(perSample > 0.0) || left <= 0.0) return 1;
    return static_cast<int>(std::clamp(std::ceil(left / perSample - 1.0e-9), 1.0, 1.0e9));
}

void ToneEngine::updateMonitorRoute() noexcept {
    const int target = recording.targetTrack.load(std::memory_order_relaxed);
    const int scene = recording.targetScene.load(std::memory_order_relaxed);
    const int wanted = recording.phase.load(std::memory_order_relaxed) != alien::RecordControls::idle
                           && validRecordingTarget(target, scene) ? target : -1;
    if (wanted == monitorTrack) return;
    resetMidiControllers();
    resetMidiInput(); // releases through the old route
    if (monitorTrack >= 0) releaseMonitor(static_cast<std::size_t>(monitorTrack));
    else if (currentLiveDrumTrack >= 0) releaseMonitor(static_cast<std::size_t>(currentLiveDrumTrack));
    else if (currentLiveRackChannel >= 0) plugins->silenceLiveRack(currentLiveRackChannel);
    else synth.allSoundOff(0);
    monitorTrack = wanted;
}

void ToneEngine::releaseMonitor(std::size_t track) noexcept {
    if (track >= readySlots()) return;
    flushMidiFx(track);   // PARITY-09: what the chain is sounding for live notes ends too
    liveDirect[track].fill(false);
    midiOutputs[track].reset();
    if (plugins->hasInstrument(track)) { plugins->silence(track, 1); return; }
    if (instrumentModes[track] == 1) { drumSamplers[track].stopSourcesFrom(8); return; }
    for (int source = 64; source <= 80; ++source)
        for (int note = 0; note < 128; ++note) trackSynths[track].noteOff(note, source);
}

void ToneEngine::releaseAuditions(std::size_t track) noexcept {
    if (track >= readySlots()) return;
    if (plugins->hasInstrument(track)) { plugins->silence(track, 1); return; }   // a plugin hears previews on channel 1
    for (int note = 0; note < 128; ++note) trackSynths[track].noteOff(note, auditionSource);
}

void ToneEngine::routeToTrack(std::size_t track, int note, float velocity, int source) noexcept {
    const int pluginChannel = source == 64 || source == auditionSource ? 1 : source - 64;
    if (source == auditionSource) dispatchTrackNote(track, note, velocity, velocity > 0, source, pluginChannel);   // a preview is not played through the chain
    else liveTrackNote(track, note, velocity, velocity > 0, source, pluginChannel);
}

void ToneEngine::liveTrackNote(std::size_t track, int note, float velocity, bool on, int source, int pluginChannel) noexcept {
    if (track >= readySlots() || note < 0 || note > 127 || !midiFx.reserved(track)) { dispatchTrackNote(track, note, velocity, on, source, pluginChannel); return; }
    auto& fx = midiFx[track];
    auto& direct = liveDirect[track][static_cast<std::size_t>(note)];
    if (on) direct = !fx.active();
    if (direct) { dispatchTrackNote(track, note, velocity, on, source, pluginChannel); return; }
    fx.note(note, on ? velocity : 0.0f, on, [this, track](int n, float v, bool o) noexcept { sendPatternDirect(track, n, v, o); });
}

void ToneEngine::dispatchTrackNote(std::size_t track, int note, float velocity, bool on, int source, int pluginChannel) noexcept {
    if (track >= readySlots()) return;
    if (note < 0) { midiOutputs[track].reset(); return; }
    if (!(plugins->racks[track].frozen && on)) noteGates[track].note(note, on);
    // A track can freeze while it has external notes held. Suppress new
    // note-ons for frozen content, but still forward matching note-offs.
    if (plugins->racks[track].frozen && on) return;
    sendExternalTrackNote(track, note, velocity, on, plugins->sampleOffset);
    if (plugins->hasInstrument(track)) { plugins->note(track, note, velocity, on, pluginChannel); return; }
    // Live sources (64..) play drum channels 8..; clip notes play as source 0, which a hard seek stops.
    if (instrumentModes[track] == 1) {
        const int drumSource = source >= 64 ? source - 56 : 0;
        if (on) drumSamplers[track].noteOn(note, velocity, drumSource); else drumSamplers[track].noteOff(note, drumSource);
        return;
    }
    if (on) trackSynths[track].noteOn(note, velocity, source);
    else trackSynths[track].noteOff(note, source);
}

void ToneEngine::captureLive(int note, float velocity, int source) noexcept {
    if (note > 127 || source < 0 || source >= alien::capture::sourceCount) return;
    const double struck = std::max(0.0, captureBlockStart - (sampleRate > 0.0 ? liveAgeSamples / sampleRate : 0.0));
    capturedNotes.push({struck, static_cast<float>(bpm.load(std::memory_order_relaxed)),
                        note < 0 ? 0.0f : std::max(0.0f, velocity), static_cast<std::int16_t>(note < 0 ? -1 : note),
                        static_cast<std::uint8_t>(source)});
}

std::uint16_t ToneEngine::liveKeyMask() const noexcept {
    const auto mode = static_cast<alien::music::KeyLock>(liveKeyMode.load(std::memory_order_relaxed));
    if (mode == alien::music::KeyLock::off) return 0;
    if (mode == alien::music::KeyLock::chord && patternMode.load(std::memory_order_relaxed) == 2 && song != nullptr)
        if (const auto* chord = song->timeline.chordAt(static_cast<std::int64_t>(timelineTick)))
            return alien::music::chordClasses(chord->root, chord->quality);
    return liveScaleMask.load(std::memory_order_relaxed);
}

alien::music::LiveChordSettings ToneEngine::chordSettings() const noexcept {
    return {chordSevenths.load(std::memory_order_relaxed), chordSmooth.load(std::memory_order_relaxed),
            chordStrumMs.load(std::memory_order_relaxed), chordHumanize.load(std::memory_order_relaxed)};
}

void ToneEngine::emitChordNote(int note, float velocity, int route, int source) noexcept {
    if (route == 0) playKeyboardInput(note, velocity);
    else routeMidiInputNote(note, velocity, route, static_cast<std::uint8_t>(source));
}

bool ToneEngine::takeChordNote(int note, float velocity, int route, int source, bool pad) noexcept {
    if (note < 0 || note > 127) return false;
    const auto emit = [this](int n, float v, int r, int s) noexcept { emitChordNote(n, v, r, s); };
    // A release ends the chord its key made, whether or not chord keys are still on.
    if (!(velocity > 0.0f)) return liveChords->release(note, route, source, emit);
    if (!pad && !chordKeys.load(std::memory_order_relaxed)) return false;
    const int key = chordKey.load(std::memory_order_relaxed);
    const alien::ProjectMusicalScale scale{true, key / 16, static_cast<alien::ScaleType>(key % 16)};
    auto settings = chordSettings();
    settings.followOctave = !pad;
    if (pad && note < static_cast<int>(padChords.size())) {   // REQ-44: a chord bank's pad
        const int chord = padChords[static_cast<std::size_t>(note)].load(std::memory_order_relaxed);
        if (chord < 0) return true;
        const alien::music::FixedChord fixed{chord / 64, static_cast<alien::ChordType>(chord % 64)};
        liveChords->press(note, route, source, velocity, scale, settings, sampleRate, emit, &fixed);
        return true;
    }
    liveChords->press(note, route, source, velocity, scale, settings, sampleRate, emit);
    return true;
}

void ToneEngine::keyboardNote(int note, float velocity) noexcept {
    if (takeChordNote(note, velocity, 0, 0, false)) return;   // REQ-33: one key plays the chord
    note = liveKeyLock->map(note, velocity, 0, liveKeyMask());   // INTEL-01 Play in key
    playKeyboardInput(note, velocity);
}

void ToneEngine::playKeyboardInput(int note, float velocity) noexcept {
    if (arpeggiate(note, velocity, keyboardRepeatSource)) return;
    if (velocity > 0.0f) noteRepeat.press(note, velocity, keyboardRepeatSource, repeatBlockBeat);   // MIDI-07
    else noteRepeat.release(note, keyboardRepeatSource);
    playKeyboardNote(note, velocity);
}

bool ToneEngine::arpeggiate(int note, float velocity, int source) noexcept {
    if (velocity > 0.0f) {
        if (arpRate.load(std::memory_order_relaxed) <= 0) return false;
        arpeggiator.press(note, velocity, source);
        return true;
    }
    return arpeggiator.release(note, source);
}

void ToneEngine::playKeyboardNote(int note, float velocity) noexcept {
    captureNote(note, velocity);
    captureLive(note, velocity, alien::capture::typingSource);
    if (monitorTrack >= 0) { routeToTrack(static_cast<std::size_t>(monitorTrack), note, velocity, 64); return; }
    if (currentLiveDrumTrack >= 0) { routeToTrack(static_cast<std::size_t>(currentLiveDrumTrack), note, velocity, 64); return; }
    if (currentLiveRackChannel >= 0) { liveRackNote(note, velocity, 1); return; }
    if (velocity > 0) synth.noteOn(note, velocity);
    else synth.noteOff(note);
}

void ToneEngine::sendMidi(int note, float velocity, int channel) noexcept {
    note = liveKeyLock->map(note, velocity, channel, liveKeyMask());   // INTEL-01 Play in key (releases end the snapped pitch)
    if (note >= 0 && arpeggiate(note, velocity, channel)) return;
    if (note < 0) { noteRepeat.releaseAll(channel); arpeggiator.releaseAll(channel); }   // MIDI-07, arpeggiator
    else if (velocity > 0.0f) noteRepeat.press(note, velocity, channel, repeatBlockBeat);
    else noteRepeat.release(note, channel);
    playMidiNote(note, velocity, channel);
}

void ToneEngine::playMidiNote(int note, float velocity, int channel) noexcept {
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
        else liveTrackNote(track, note, velocity, velocity > 0, 64 + channel, channel);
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

void ToneEngine::playMidiInputNote(int note, float velocity, int channel, std::uint8_t source) noexcept {
    if (note < 0)   // a hard silence on that MIDI channel also ends the chords its keys hold
        liveChords->releaseRoute(channel, [this](int n, float v, int route, int src) noexcept { emitChordNote(n, v, route, src); });
    else if (takeChordNote(note, velocity, channel, source, false)) return;
    routeMidiInputNote(note, velocity, channel, source);
}

void ToneEngine::routeMidiInputNote(int note, float velocity, int channel, std::uint8_t source) noexcept {
    bool routed = false, hasListeners = false;
    for (std::size_t track = 0; track < readySlots(); ++track) {
        const auto& controls = tracks[track];
        const bool armed = controls.armed.load(std::memory_order_relaxed);
        const int monitor = controls.monitor.load(std::memory_order_relaxed);
        const bool listens = armed || monitor == static_cast<int>(alien::InputMonitor::always);
        const bool monitoring = monitor == static_cast<int>(alien::InputMonitor::always)
            || (monitor == static_cast<int>(alien::InputMonitor::automatic) && armed);
        hasListeners = hasListeners || listens;
        const int selectedSource = controls.midiInputSource.load(std::memory_order_relaxed);
        const int selectedChannel = controls.midiInputChannel.load(std::memory_order_relaxed);
        if (!listens || (selectedSource >= 0 && selectedSource != source)
            || (selectedChannel != 0 && selectedChannel != channel)) continue;
        routed = true;
        // The MIDI note state supplies one-based channels (1-16).
        const int noteSource = 64 + static_cast<int>(source) * 16 + channel;
        if (note < 0) {
            if (!monitoring) continue;
            flushMidiFx(track);   // PARITY-09: the chain's notes end with the hard silence
            liveDirect[track].fill(false);
            if (plugins->hasInstrument(track)) {
                plugins->silence(track, channel);
            } else if (instrumentModes[track] == 1) drumSamplers[track].stop(noteSource - 56);
            else trackSynths[track].allSoundOff(noteSource);
            midiOutputs[track].reset();
            continue;
        }
        const int target = recording.targetTrack.load(std::memory_order_relaxed);
        if (armed && recording.songMidi.load(std::memory_order_relaxed)) captureSongNote(static_cast<int>(track), note, velocity, channel);
        else if (armed && target == static_cast<int>(track)) captureNote(note, velocity, channel);
        if (monitoring) {
            captureLive(note, velocity, channel);
            if (velocity > 0.0f) liveTrackNote(track, note, velocity, true, noteSource, channel);
            else liveTrackNote(track, note, 0.0f, false, noteSource, channel);
        }
    }
    if (!routed && !hasListeners) {
        // Preserve the familiar live synth when no armed or monitored track is listening.
        sendMidi(note, velocity, channel);
    }
}

void ToneEngine::routeLiveChannelVoice(int status, int data1, int data2, std::uint8_t source) noexcept {
    const int type = status & 0xf0;
    const int channel = (status & 0x0f) + 1;
    const auto message = type == 0xa0 ? juce::MidiMessage::aftertouchChange(channel, data1, data2)
                                      : juce::MidiMessage::programChange(channel, data1);
    auto send = [&](std::size_t track) noexcept {
        if (plugins->racks[track].frozen) return;
        if (plugins->hasInstrument(track)) plugins->shortMidiMessage(track, message);
        const auto& controls = tracks[track];
        if (!controls.midiOutputActive.load(std::memory_order_acquire)) return;
        const int outputChannel = controls.midiChannel.load(std::memory_order_relaxed);
        if (outputChannel < 1 || outputChannel > 16) return;
        midiOutputs[track].push(static_cast<std::uint8_t>(type | (outputChannel - 1)),
                               static_cast<std::uint8_t>(data1), static_cast<std::uint8_t>(data2),
                               plugins->sampleOffset, controls.midiOffsetMs.load(std::memory_order_relaxed));
    };
    bool hasListeners = false;
    for (std::size_t track = 0; track < readySlots(); ++track) {
        const auto& controls = tracks[track];
        const bool armed = controls.armed.load(std::memory_order_relaxed);
        const int monitor = controls.monitor.load(std::memory_order_relaxed);
        const bool always = monitor == static_cast<int>(alien::InputMonitor::always);
        hasListeners = hasListeners || armed || always;
        if (!always && !(armed && monitor == static_cast<int>(alien::InputMonitor::automatic))) continue;
        const int selectedSource = controls.midiInputSource.load(std::memory_order_relaxed);
        const int selectedChannel = controls.midiInputChannel.load(std::memory_order_relaxed);
        if ((selectedSource < 0 || selectedSource == source) && (selectedChannel == 0 || selectedChannel == channel))
            send(track);
    }
    if (hasListeners) return;
    if (monitorTrack >= 0) send(static_cast<std::size_t>(monitorTrack));
    else if (currentLiveDrumTrack >= 0) send(static_cast<std::size_t>(currentLiveDrumTrack));
    else if (currentLiveRackChannel >= 0) plugins->liveRack(currentLiveRackChannel, message);
}

void ToneEngine::sendMidiControl(int channel, int controller, int value) noexcept {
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
            else if(controller==7) trackSynths[track].setVolume(channel+65,value);       // PARITY-06
            else if(controller==11) trackSynths[track].setExpressionLevel(channel+65,value);
            else if(controller==64) trackSynths[track].setSustain(channel+65,value);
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
    else if(controller==7) synth.setVolume(channel+9,value);       // PARITY-06
    else if(controller==11) synth.setExpressionLevel(channel+9,value);
    else if(controller==64) synth.setSustain(channel+9,value);
}

void ToneEngine::resetMidiControllers() noexcept {
    for(std::size_t track=0;track<sessionTracks;++track) restoreMidiClipCc(track);   // PARITY-18
    for(int channel=0;channel<16;++channel) {
        synth.setPitchWheel(channel+9,8192); synth.setModulation(channel+9,0);
        synth.setPressure(channel+9,0); synth.setSlide(channel+9,64);   // MIDI-08
        synth.setVolume(channel+9,127); synth.setExpressionLevel(channel+9,127); synth.setSustain(channel+9,0);   // PARITY-06
        for(std::size_t track=0;track<readySlots();++track) {
            trackSynths[track].setPitchWheel(channel+65,8192);
            trackSynths[track].setModulation(channel+65,0);
            trackSynths[track].setPressure(channel+65,0); trackSynths[track].setSlide(channel+65,64);
            trackSynths[track].setVolume(channel+65,127); trackSynths[track].setExpressionLevel(channel+65,127);   // PARITY-06
            trackSynths[track].setSustain(channel+65,0);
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

void ToneEngine::liveRackNote(int note, float velocity, int channel) noexcept {
    if (note < 0 || note > 127 || channel < 1 || channel > 16) return;
    plugins->liveRack(currentLiveRackChannel, velocity > 0.0f ? juce::MidiMessage::noteOn(channel, note, velocity) : juce::MidiMessage::noteOff(channel, note));
}

void ToneEngine::sendExternalTrackNote(std::size_t track, int note, float velocity, bool on, int sampleOffset, int channelOverride) noexcept {
    if (track >= sessionTracks) return;
    auto& pipe = midiOutputs[track];
    if (!tracks[track].midiOutputActive.load(std::memory_order_acquire)) return;
    const int channel = channelOverride != 0 ? channelOverride : tracks[track].midiChannel.load(std::memory_order_relaxed);
    if (note < 0) { pipe.reset(); return; }
    if (note > 127 || channel < 1 || channel > 16 || !pipe.enabled()) return;
    const auto status = static_cast<std::uint8_t>((on ? 0x90 : 0x80) | (channel - 1));
    const auto level = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(std::clamp(velocity, 0.0f, 1.0f) * 127.0f)), 0, 127));
    pipe.push(status, static_cast<std::uint8_t>(note), on ? level : 0, sampleOffset,
              tracks[track].midiOffsetMs.load(std::memory_order_relaxed));
}

alien::HardwareIO::MidiPort::State ToneEngine::hardwareMidiState(void* context, int track) noexcept {
    using State = alien::HardwareIO::MidiPort::State;
    auto& engine = *static_cast<ToneEngine*>(context);
    if (track < 0 || static_cast<std::size_t>(track) >= sessionTracks
        || !engine.tracks[static_cast<std::size_t>(track)].midiOutputActive.load(std::memory_order_acquire)) return State::none;
    return engine.midiOutputs[static_cast<std::size_t>(track)].enabled() ? State::open : State::missing;
}

void ToneEngine::hardwareMidiNote(void* context, int track, int note, float velocity, bool on, int sampleOffset) noexcept {
    if (track < 0) return;
    static_cast<ToneEngine*>(context)->sendExternalTrackNote(static_cast<std::size_t>(track), note, velocity, on, sampleOffset);
}

void ToneEngine::sendExternalTrackControl(std::size_t track, int controller, int value, int sampleOffset,
                                          int channelOverride) noexcept {
    if (track >= sessionTracks || !tracks[track].midiOutputActive.load(std::memory_order_acquire)) return;
    auto& pipe = midiOutputs[track];
    if (!pipe.enabled()) return;
    const int channel = channelOverride != 0 ? channelOverride : tracks[track].midiChannel.load(std::memory_order_relaxed);
    if (channel < 1 || channel > 16) return;
    const auto offset = tracks[track].midiOffsetMs.load(std::memory_order_relaxed);
    if (controller == 128 && value >= 0 && value <= 16383)
        pipe.push(static_cast<std::uint8_t>(0xe0 | (channel - 1)), static_cast<std::uint8_t>(value & 0x7f),
                  static_cast<std::uint8_t>((value >> 7) & 0x7f), sampleOffset, offset);
    else if (controller == 129 && value >= 0 && value <= 127)
        pipe.push(static_cast<std::uint8_t>(0xd0 | (channel - 1)), static_cast<std::uint8_t>(value), 0, sampleOffset, offset);
    else if (controller == 130 && value >= 0 && value <= 127)
        pipe.push(static_cast<std::uint8_t>(0xc0 | (channel - 1)), static_cast<std::uint8_t>(value), 0, sampleOffset, offset);
    else if (alien::MidiControllerPoint::isPolyPressure(controller) && value >= 0 && value <= 127)   // PARITY-41
        pipe.push(static_cast<std::uint8_t>(0xa0 | (channel - 1)), static_cast<std::uint8_t>(alien::MidiControllerPoint::polyKey(controller)),
                  static_cast<std::uint8_t>(value), sampleOffset, offset);
    else if (controller >= 0 && controller <= 127 && value >= 0 && value <= 127)
        pipe.push(static_cast<std::uint8_t>(0xb0 | (channel - 1)), static_cast<std::uint8_t>(controller),
                  static_cast<std::uint8_t>(value), sampleOffset, offset);
}

void ToneEngine::sendPluginExpression(std::size_t track, int voice, alien::NoteExpression::Value value, bool force) noexcept {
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

void ToneEngine::sendExpressivePattern(std::size_t track, int note, float velocity, bool on, int voice, alien::NoteExpression::Value value) noexcept {
    // PARITY-09: with MIDI FX running the note goes through the chain as a plain note (its expression is not kept). A
    // voice's end follows how its start went, so switching a chain on or off mid-note never strands the note.
    if (voice >= 0 && voice < alien::PianoRollScheduler::expressionVoices) {
        auto& direct = expressiveDirect[track][static_cast<std::size_t>(voice)];
        if (on) direct = !midiFx[track].active();
        if (!direct) { sendPattern(track, note, velocity, on); return; }
    }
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
    noteGates[track].note(note, on);
    if (on) {
        trackSynths[track].setExpression(channel, value.bendSemitones, value.pressure, value.slide);
        trackSynths[track].noteOn(note, velocity, channel);
    } else trackSynths[track].noteOff(note, channel);
}

void ToneEngine::updatePatternExpression(std::size_t track) noexcept {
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

float ToneEngine::clipVelocityScale(std::size_t track, float velocity, bool on) const noexcept {
    if (!on || track >= sessionTracks) return velocity;
    const auto& lane = trackLanes[track];
    if (!lane.active || !lane.midi || lane.velocity.count == 0) return velocity;
    const double content = static_cast<double>(lane.offset) + std::max(0.0, timelineTick - static_cast<double>(lane.start));
    const float scale = static_cast<float>(lane.velocity.at(content, 1.0));
    return std::clamp(velocity * scale, 1.0f / 127.0f, 1.0f);
}

void ToneEngine::applyMidiClipCc(std::size_t track, double contentTick) noexcept {
    if (track >= sessionTracks) return;
    const auto& lane = trackLanes[track];
    if (!lane.active || lane.audio != nullptr || lane.cc.count == 0) { midiClipCcLast[track] = -1; return; }
    const int value = juce::jlimit(0, 127, juce::roundToInt(lane.cc.at(contentTick, 0.0) * 127.0));
    if (value == midiClipCcLast[track]) return;
    midiClipCcLast[track] = value;
    midiClipCcNumber[track] = lane.ccController;
    sendPatternControl(track, alien::ClipControl{lane.ccController, value, 1u});
}

// The controller an envelope was moving goes back to where it rests (PianoRollScheduler::restValue; one with no rest
// value keeps its last value, as a recorded controller lane does).
void ToneEngine::restoreMidiClipCc(std::size_t track) noexcept {
    if (track >= sessionTracks || midiClipCcLast[track] < 0) return;
    const int rest = alien::PianoRollScheduler::restValue(midiClipCcNumber[track]);
    if (rest >= 0 && rest != midiClipCcLast[track])
        sendPatternControl(track, alien::ClipControl{midiClipCcNumber[track], rest, 1u});
    midiClipCcLast[track] = -1;
}

void ToneEngine::sendPattern(std::size_t track, int note, float velocity, bool on) noexcept {
    auto& fx = midiFx[track];
    if (!fx.active()) { sendPatternDirect(track, note, velocity, on); return; }
    fx.note(note, velocity, on, [this, track](int n, float v, bool o) noexcept { sendPatternDirect(track, n, v, o); });
}

int ToneEngine::followedPitch(std::size_t track, int pitch) const noexcept {
    // Only the Song follows: a Session clip has no place on the chord track.
    if (song == nullptr || track >= song->follow.size() || song->follow[track] == nullptr || !trackLanes[track].active) return pitch;
    const auto tick = static_cast<std::int64_t>(timelineTick + 0.5);   // a note on a chord change takes the new chord
    const auto* written = alien::chord_follow::chordAt(*song->follow[track], tick);
    const auto* now = song->timeline.chordAt(tick);
    return written != nullptr && now != nullptr ? alien::chord_follow::followPitch(pitch, *written, *now) : pitch;
}

int ToneEngine::followPress(std::size_t track, int channel, int written) noexcept {
    if (song == nullptr || track >= followSounding.size() || song->follow[track] == nullptr || !trackLanes[track].active) return written;
    return followSounding[track].press(channel, written, followedPitch(track, written));
}

alien::chord_follow::Sounding::Release ToneEngine::followRelease(std::size_t track, int channel, int written) noexcept {
    if (track >= followSounding.size()) return {written, true};
    return followSounding[track].release(channel, written);
}

void ToneEngine::sendFollowedPattern(std::size_t track, int note, float velocity, bool on) noexcept {
    if (on) { sendPattern(track, followPress(track, 0, note), velocity, true); return; }
    const auto release = followRelease(track, 0, note);
    if (release.last) sendPattern(track, release.pitch, velocity, false);   // two written notes can meet on one pitch
}

void ToneEngine::sendFollowedGroup(std::size_t track, const alien::PianoRollNote& note, float velocity, bool on) noexcept {
    const int channel = note.performance.channel;
    auto moved = note;
    if (on) moved.pitch = followPress(track, channel, note.pitch);
    else {
        const auto release = followRelease(track, channel, note.pitch);
        if (!release.last) return;
        moved.pitch = release.pitch;
    }
    sendGroupedPattern(track, moved, velocity, on);
}

void ToneEngine::sendGroupedPattern(std::size_t track, const alien::PianoRollNote& note, float velocity, bool on) noexcept {
    if (plugins->racks[track].frozen && on) return;
    const int channel = note.performance.channel;
    sendExternalTrackNote(track, note.pitch, velocity, on, plugins->sampleOffset, channel);
    noteGates[track].note(note.pitch, on);
    if (plugins->hasInstrument(track)) { plugins->note(track, note.pitch, velocity, on, channel); return; }
    if (instrumentModes[track] == 1) { if (on) drumSamplers[track].noteOn(note.pitch, velocity, 0); else drumSamplers[track].noteOff(note.pitch, 0); return; }
    // Clip groups use negative source IDs, away from live input and MPE voice IDs.
    if (on) trackSynths[track].noteOn(note.pitch, velocity, -channel);
    else trackSynths[track].noteOff(note.pitch, -channel);
}

void ToneEngine::sendKeySwitch(std::size_t track, const alien::PianoRollNote& note, bool on) noexcept {
    if (plugins->racks[track].frozen && on) return;
    const int channel = note.performance.channel, key = note.performance.keySwitch;
    sendExternalTrackNote(track, key, on ? 0.8f : 0.0f, on, plugins->sampleOffset, channel);
    if (plugins->hasInstrument(track)) plugins->note(track, key, on ? 0.8f : 0.0f, on, channel != 0 ? channel : 2);
}

void ToneEngine::slidePattern(std::size_t track, const alien::PianoRollNote& note, float velocity, int samples) noexcept {
    if (plugins->racks[track].frozen || plugins->hasInstrument(track) || instrumentModes[track] != 0) return;
    const int source = note.performance.channel == 0 ? static_cast<int>(track) + 2 : -note.performance.channel;
    trackSynths[track].slideTo(note.pitch, source, velocity, samples);
}

void ToneEngine::sendPatternDirect(std::size_t track, int note, float velocity, bool on) noexcept {
    if (plugins->racks[track].frozen && on) return;
    const int source = static_cast<int>(track) + 2;
    dispatchTrackNote(track, note, velocity, on, source, 2);
}

void ToneEngine::sendPatternControl(std::size_t track, alien::ClipControl control) noexcept {
    if (track >= readySlots() || plugins->racks[track].frozen) return;
    const bool instrument = plugins->hasInstrument(track);
    const int controller = control.controller, value = control.value;
    // Channel 0 is a note with no channel of its own: the track's output channel, and plug-in channel 2.
    for (int channel = 0; channel <= 16; ++channel) {
        if ((control.channels & (1u << channel)) == 0) continue;
        sendExternalTrackControl(track, controller, value, plugins->sampleOffset, channel);
        if (instrument) {
            const int pluginChannel = channel == 0 ? 2 : channel;
            if (controller == 128) plugins->pitchWheel(track, pluginChannel, value);
            else if (controller == 129) plugins->channelPressure(track, pluginChannel, value);
            else if (controller == 130)
                plugins->shortMidiMessage(track, juce::MidiMessage::programChange(pluginChannel, std::clamp(value, 0, 127)));
            else if (alien::MidiControllerPoint::isPolyPressure(controller))   // PARITY-41: a plug-in takes key pressure as it is
                plugins->shortMidiMessage(track, juce::MidiMessage::aftertouchChange(pluginChannel, alien::MidiControllerPoint::polyKey(controller),
                                                                                     std::clamp(value, 0, 127)));
            else plugins->controller(track, pluginChannel, controller, value);
        }
    }
    if (instrument || instrumentModes[track] != 0) return;
    // The built-in synth: clip notes play on channel track + 2, notes with a channel of their own on channel 0.
    auto apply = [&](int synthChannel) {
        if (controller == 128) trackSynths[track].setPitchWheel(synthChannel, value);
        else if (controller == 1) trackSynths[track].setModulation(synthChannel, value);
        else if (controller == 74) trackSynths[track].setSlide(synthChannel, value);
        else if (controller == 129) trackSynths[track].setPressure(synthChannel, value);
        else if (controller == 7) trackSynths[track].setVolume(synthChannel, value);         // PARITY-06
        else if (controller == 11) trackSynths[track].setExpressionLevel(synthChannel, value);
        else if (controller == 64) trackSynths[track].setSustain(synthChannel, value);
        else if (alien::MidiControllerPoint::isPolyPressure(controller))   // PARITY-41
            trackSynths[track].setKeyPressure(synthChannel, alien::MidiControllerPoint::polyKey(controller), value);
    };
    if ((control.channels & 1u) != 0) apply(static_cast<int>(track) + 2);
    if ((control.channels & ~1u) != 0) apply(0);
}

void ToneEngine::flushMidiFx(std::size_t track) noexcept {
    if (track >= sessionTracks || !midiFx.reserved(track)) return;
    midiFx[track].flush([this, track](int n, float v, bool on) noexcept { sendPatternDirect(track, n, v, on); });
}

void ToneEngine::allSoundOff(bool stopRack) noexcept {
    for (std::size_t t = 0; t < boundSlots; ++t) flushMidiFx(t);   // PARITY-09: the chains' own notes and devices
    for (auto& output : midiOutputs) output.reset();
    factoryPresetPreview.reset(); samplePreview.stop();
    synth.allSoundOff();
    if (stopRack) rackPlayer.stop();

    for (std::size_t t=0;t<sessionTracks;++t) if (plugins->hasInstrument(t))
        plugins->silence(t);
    if (currentLiveRackChannel >= 0) plugins->silenceLiveRack(currentLiveRackChannel);   // notes played into it live
    for (std::size_t t = 0; t < readySlots(); ++t) trackSynths[t].allSoundOff();
    for (auto& gate : noteGates) gate.clear();
    for (std::size_t t = 0; t < readySlots(); ++t) drumSamplers[t].stop();
    for (auto& track : tracks) track.peak.store(0.0f);
}

void ToneEngine::discardPendingNotes() noexcept {
    TimedNoteQueue::Event event{};
    for (int n = 0; n < 256 && notes.pop(event); ++n) {}
    notes.panic.store(false);
    NoteQueue::Event hit{};
    for (auto& queue : drumAuditions) {
        for (int n = 0; n < 256 && queue.pop(hit); ++n) {}
        queue.panic.store(false);
    }
}

void ToneEngine::resetTransport() noexcept {
    transportBeat = 0;
    setTimelineTick(timelineStart); loopArmed = false; timelinePosition.store(-1);
    for (auto& lane : trackLanes) lane = {};
    for (auto& lane : rackLaneState) lane = {};
    for (auto& player : tailPlayers) player.stop();
    for (auto& tail : tails) tail = {};
    clock.reset(); wasPlaying = false; currentStep.store(-1); pianoRollPosition.store(-1000);
    activeStepPitch = -1;
    synchronizedScenePending = false;
    synchronizedSceneTracksQueued.reset();
    synchronizedRackSource = alien::rack::RackPlayer::noLaunchRequest; sessionRackGrid = 0;
    synchronizedTrackRackSources = alien::rack::RackPlayer::noRequests();
    rackLaneReset.fill(true);
    for (std::size_t track = 0; track < sessionTracks; ++track) {
        activePianoRollClip[track].store(-1);
        sessionTrackPositions[track].store(-1000);
    }
}
