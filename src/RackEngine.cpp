// RackPlayer's larger methods, moved out of RackEngine.h unchanged so that each file including the header no
// longer compiles them (short accessors and the OnSample template stay inline in the header). Built into the app
// and AlienCore; see ALIEN_RACK_ENGINE_TESTS in CMakeLists.txt.
#include "RackEngine.h"

namespace alien::rack {

auto RackPlayer::midiExpression(NoteExpression::Value value) noexcept -> MidiExpression {
    auto finite = [](double x) { return std::isfinite(x) ? x : 0.0; };
    return {std::clamp(static_cast<int>(std::lround(8192.0 + finite(value.bendSemitones) / 48.0 * 8192.0)), 0, 16383),
            std::clamp(static_cast<int>(std::lround(finite(value.pressure) * 127.0)), 0, 127),
            std::clamp(static_cast<int>(std::lround(64.0 + finite(value.slide) * 63.0)), 0, 127)};
}

bool RackPlayer::reserveChannels(int channels) noexcept {
    const int want = std::clamp(channels, 0, maxChannels);
    int made = reservedPending.load(std::memory_order_relaxed);
    bool complete = true;
    try {
        for (; made < want; ++made) pendingChunks[static_cast<std::size_t>(made)].store(new PendingChunk{}, std::memory_order_relaxed);
    } catch (const std::exception&) { complete = false; }
    if (made > reservedPending.load(std::memory_order_relaxed)) reservedPending.store(made, std::memory_order_release);
    return complete;
}

double RackPlayer::pitchRatio(int root, int semitones) const noexcept {
    if (semitones == 0) return 1.0;
    const int key = root + semitones;
    if (tuning == nullptr || root < 0 || root > 127 || key < 0 || key > 127) return std::exp2(semitones / 12.0);
    // MIDI-09 part 3: 0 for a key the keyboard mapping leaves silent; a silent root keeps 12-tone intervals.
    const double to = tuning->frequency(key), from = tuning->frequency(root);
    if (!(to > 0.0)) return 0.0;
    return from > 0.0 ? to / from : std::exp2(semitones / 12.0);
}

void RackPlayer::prepare(double rate) noexcept {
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

void RackPlayer::stop() noexcept {
    releaseAll(); clock.reset(); wasRunning = false; lastStep = -1; pendingCount = 0;
    launchRunning = false; launches = {}; instanceRandom.fill(seed);
    performSwingPending = false;
}

void RackPlayer::processLaunched(const Snapshot& snap, const SampleTable& clips, bool running, double bpm, int activeTracks, int samples, float* const* left, float* const* right, std::uint64_t request, int quantization, bool startSelected, const LaunchTick* ticks, int tickCount, std::uint64_t sceneRequest, int sceneSample, const LaunchSources* requests, const LaunchSources* sceneSources) noexcept {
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

void RackPlayer::audition(const Snapshot& snap, int channel, float velocity, const SessionAudioClip* clip, int pitch, bool held) noexcept {
    if (channel < 0 || channel >= snap.channelCount || !std::isfinite(velocity)) return;
    const auto& settings = snap.channels[static_cast<std::size_t>(channel)];
    const int note = stepPitchBaseNote + std::clamp(pitch, -stepPitchBaseNote, 127 - stepPitchBaseNote);
    if (velocity <= 0) {
        for (auto& v : voices) if (v.active && v.preview && v.channel == channel && v.note == note) {
            if (v.plugin || v.granular || v.resynth || v.soundFont) releaseVoice(v);
            else if (v.synthPreset >= 0) synthFor(v).noteOff(v.note, v.expressive ? SynthEngine::expressionChannel : 0);
        }
        return;
    }
    if (clip == nullptr && !settings.isInstrument()) return;
    int semitones = note - stepPitchBaseNote, root = stepPitchBaseNote;
    if (clip != nullptr && clip->keyZones && !settings.resynthesis.on) { clip = zoneFor(*clip, semitones, root); if (clip == nullptr) return; }
    auto* voice = start(settings, channel, clip, std::clamp(velocity, 0.0f, 1.0f), 0.0f, semitones, true, -1, root);
    // Clicking a channel name must not leave a sustaining instrument held.
    if (voice != nullptr && (voice->synthPreset >= 0 || voice->plugin || voice->granular || voice->resynth || voice->soundFont) && !held) voice->gateLeft = static_cast<std::int64_t>(sampleRate * 0.5) + 1;
}

void RackPlayer::process(const Snapshot& snap, const SampleTable& clips, bool running, double bpm, int activeTracks, int samples, float* const* left, float* const* right) noexcept {
    stepSamples = stepLength(bpm);
    render(snap, clips, running, activeTracks, samples, left, right, [&](int) {
        const auto grid = clock.next(sampleRate, bpm, snap.swing);
        if (grid >= 0) trigger(snap, clips, grid);
    });
}

void RackPlayer::processTimeline(const Snapshot& snap, const SampleTable& clips, bool running, const TimelineHit* hits, int hitCount, double bpm, int activeTracks, int samples, float* const* left, float* const* right) noexcept {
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

void RackPlayer::releaseInstance(int instance) noexcept {
    for (auto& v : voices) if (!v.preview && v.instance == instance) releaseVoice(v);
    int kept = 0;
    for (int i = 0; i < pendingCount; ++i)
        if (pendingAt(i).instance != instance) pendingAt(kept++) = pendingAt(i);
    pendingCount = kept;
    for (int i = pendingCount / 2 - 1; i >= 0; --i) siftDown(i);
    nextDue = pendingCount > 0 ? pendingAt(0).due : std::numeric_limits<std::int64_t>::max();
}

template <class OnSample>
void RackPlayer::render(const Snapshot& snap, const SampleTable& clips, bool running, int activeTracks, int samples, float* const* left, float* const* right, OnSample&& onSample) noexcept {
    tracksInUse = std::clamp(activeTracks, 1, maxSessionTracks);
    adoptPending();
    if (running && !wasRunning) { clock.reset(); random = seed; instanceRandom.fill(seed); lastStep = -1; pendingCount = 0; }
    if (!running && wasRunning) { releaseAll(); lastStep = -1; pendingCount = 0; }
    // A run starts with every fader where it belongs, so a Song lane holds from the first hit (PARITY-33).
    if (running && !wasRunning)
        for (int c = 0; c < snap.channelCount; ++c) {
            const auto i = static_cast<std::size_t>(c);
            gain[i] = volumeFor(snap, i); pan[i] = panFor(snap, i);
        }
    wasRunning = running;
    syncChannels(snap);
    if (!running && !busy()) {
        // Nothing is sounding: skip the per-sample work, but leave every
        // fader and pan exactly where it should be for the next hit.
        for (int c = 0; c < snap.channelCount; ++c) {
            const auto i = static_cast<std::size_t>(c);
            gain[i] = volumeFor(snap, i); pan[i] = panFor(snap, i);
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

double RackPlayer::stepLength(double bpm) const noexcept {
    const double tempo = std::isfinite(bpm) ? std::clamp(bpm, 1.0, 1000.0) : 120.0;
    return sampleRate * 60.0 / (tempo * 4.0);
}

int RackPlayer::freePluginChannel(int index) const noexcept {
    std::uint32_t used = 0;
    for (const auto& v : voices) if (v.active && v.plugin && v.channel == index) used |= 1u << v.midiChannel;
    for (int ch = 2; ch <= 16; ++ch) if ((used & (1u << ch)) == 0) return ch;
    return 1;
}

void RackPlayer::emitNote(int channel, int note, float velocity, int midiChannel, int bend, int pressure, int slide) noexcept {
    if (midiCount >= maxMidiNotes) return;
    (*midiStorage)[static_cast<std::size_t>(midiCount++)] = {channel, midiSample, note, velocity, midiChannel, bend, pressure, slide};
}

void RackPlayer::releaseVoice(Voice& v) noexcept {
    if (!v.active) return;
    // A plugin plays its own release: the note ends now and the voice is free.
    if (v.plugin) { emitNote(v.channel, v.note, 0.0f, v.midiChannel); v.active = false; --pluginHeld; return; }
    v.releasing = true;
    if (v.synthPreset >= 0) synthFor(v).noteOff(v.note, v.expressive ? SynthEngine::expressionChannel : 0);
    if (v.soundFont) soundFontFor(v).noteOff(v.note);
}

void RackPlayer::syncChannels(const Snapshot& snap) noexcept {
    // Visit the voice pool once per block, rather than once per channel.
    for (auto& voice : voices) {
        if (!voice.active) continue;
        if (voice.channel < 0 || voice.channel >= snap.channelCount) { releaseVoice(voice); continue; }
        const auto c = static_cast<std::size_t>(voice.channel);
        const bool heard = audible(snap, voice.channel);
        if ((!voice.preview && wasAudible[c] && !heard)
            || voice.synthPreset != snap.channels[c].instrumentPreset || voice.plugin != snap.channels[c].plugin) releaseVoice(voice);
        if (voice.sequence != 0) {
            const auto* pattern = snap.pattern(voice.patternClip != 0 ? snap.indexOfClip(voice.patternClip) : voice.pattern);
            if (!pattern || pattern->noteRevisions[c] != voice.sequence) releaseVoice(voice);
        }
    }
    for (int channel = 0; channel < maxChannels; ++channel)
        wasAudible[static_cast<std::size_t>(channel)] = audible(snap, channel);
}

void RackPlayer::updateControl(const Snapshot& snap) noexcept {
    for (int c = 0; c < snap.channelCount; ++c) {
        const auto i = static_cast<std::size_t>(c);
        gain[i] += (volumeFor(snap, i) - gain[i]) * smoothing;
        pan[i] += (panFor(snap, i) - pan[i]) * smoothing;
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

void RackPlayer::trigger(const Snapshot& snap, const SampleTable& clips, std::int64_t grid) noexcept {
    const Pattern* p = snap.selected();
    if (p == nullptr) return;
    triggerStep(snap, clips, *p, static_cast<int>(grid % p->length), snap.selectedPattern,
                std::numeric_limits<std::int64_t>::max(), 0, -1, grid / p->length);
}

void RackPlayer::triggerStep(const Snapshot& snap, const SampleTable& clips, const Pattern& pattern, int step, int patternIndex, std::int64_t remainingSamples, std::int64_t elapsedSamples, int instance, std::int64_t pass) noexcept {
    const Pattern* p = &pattern;
    lastStep = step;
    for (int c = 0; c < snap.channelCount; ++c) {
        const auto& sequence = p->notes[static_cast<std::size_t>(c)];
        if (sequence) {
            if (!audible(snap, c)) continue;
            const auto token = p->noteRevisions[static_cast<std::size_t>(c)];
            for (std::size_t n = 0; n < sequence->notes.size(); ++n) {
                const auto& note = sequence->notes[n];
                if (note.startStep < step || note.startStep >= step + 1) continue;
                if (note.probability < 1.0f && static_cast<double>(nextRandom(instance)) / 4294967296.0 >= note.probability) continue;
                const auto delay = static_cast<std::int64_t>(std::llround((note.startStep - step) * stepSamples)) - elapsedSamples;
                if (delay < 0) continue; // No chase: only note-ons still ahead of the seek/trim point.
                if (delay >= remainingSamples) continue;
                const auto gate = std::min<std::int64_t>(std::max<std::int64_t>(1, std::llround(note.lengthSteps * stepSamples)), remainingSamples - delay) + 1;
                const auto velocity = note.playbackVelocity(static_cast<std::uint32_t>(pass));
                if (delay == 0 && !note.performance.portamento) play(snap, clips, c, velocity, 0, note.pitch - stepPitchBaseNote, gate, patternIndex, token, instance,
                                     &note.expression, noteSamples(note), note.performance);
                else schedule({now + delay, gate, velocity, 0, c, note.pitch - stepPitchBaseNote, patternIndex, static_cast<int>(n), token,
                               snap.clips[static_cast<std::size_t>(patternIndex)], instance, 0, note.performance.portamento});
            }
            continue;
        }
        // PROD-04: a shorter row loops inside the pattern (and starts again with it); a row at another rate plays
        // `up` of its steps every `down` pattern steps, each `rowSamples` long.
        if (elapsedSamples > 0 || !audible(snap, c)) continue;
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

void RackPlayer::schedule(const Pending& hit) noexcept {
    if (pendingCount >= pendingCapacity) { dropped.store(dropped.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed); return; }
    auto& entry = pendingAt(pendingCount);
    entry = hit; entry.order = ++pendingOrder;
    siftUp(pendingCount++);
    nextDue = pendingAt(0).due;
}

void RackPlayer::firePending(const Snapshot& snap, const SampleTable& clips) noexcept {
    while (pendingCount > 0 && pendingAt(0).due <= now) {
        const auto due = pendingAt(0);
        pendingAt(0) = pendingAt(--pendingCount);
        siftDown(0);
        bool current = due.patternClip == 0 || snap.indexOfClip(due.patternClip) >= 0;
        const NoteExpression* expression = nullptr;   // MIDI-08 part 6: the note's own, while its notes are unchanged
        std::int64_t length = 0;
        NotePerformance performance;
        if (due.sequence != 0) {
            const auto* p = snap.pattern(due.patternClip != 0 ? snap.indexOfClip(due.patternClip) : due.pattern);
            current = p && p->noteRevisions[static_cast<std::size_t>(due.channel)] == due.sequence;
            if (current && due.noteIndex >= 0) {
                const auto& sequence = p->notes[static_cast<std::size_t>(due.channel)];
                if (sequence && static_cast<std::size_t>(due.noteIndex) < sequence->notes.size()) {
                    const auto& note = sequence->notes[static_cast<std::size_t>(due.noteIndex)];
                    expression = &note.expression; length = noteSamples(note); performance = note.performance;
                }
            }
        }
        if (current && audible(snap, due.channel))
            play(snap, clips, due.channel, due.velocity, due.pan, due.pitch, due.gate,
                 due.patternClip != 0 ? snap.indexOfClip(due.patternClip) : due.pattern, due.sequence, due.instance, expression, length, performance);
    }
    nextDue = pendingCount > 0 ? pendingAt(0).due : std::numeric_limits<std::int64_t>::max();
}

void RackPlayer::siftUp(int i) noexcept {
    while (i > 0) {
        const int parent = (i - 1) / 2;
        if (!later(pendingAt(parent), pendingAt(i))) break;
        std::swap(pendingAt(parent), pendingAt(i)); i = parent;
    }
}

void RackPlayer::siftDown(int i) noexcept {
    for (;;) {
        int child = 2 * i + 1;
        if (child >= pendingCount) break;
        if (child + 1 < pendingCount && later(pendingAt(child), pendingAt(child + 1))) ++child;
        if (!later(pendingAt(i), pendingAt(child))) break;
        std::swap(pendingAt(i), pendingAt(child)); i = child;
    }
}

void RackPlayer::adoptPending() noexcept {
    const int reserved = reservedPending.load(std::memory_order_acquire);
    for (; adoptedCount < reserved; ++adoptedCount)
        adoptedChunks[static_cast<std::size_t>(adoptedCount)] = pendingChunks[static_cast<std::size_t>(adoptedCount)].load(std::memory_order_relaxed);
    pendingCapacity = adoptedCount * pendingPerChannel;
}

void RackPlayer::play(const Snapshot& snap, const SampleTable& clips, int c, float velocity, float stepPan, int pitch, std::int64_t gate, int pattern, std::uint64_t sequence, int instance, const NoteExpression* expression, std::int64_t length, NotePerformance performance) noexcept {
    // A layer channel (T2-02) plays its member channels, each with its own sound, mix and choke, instead of itself.
    if (const auto rows = snap.layerRows[static_cast<std::size_t>(c)]; rows != 0) {
        for (int member = 0; member < snap.channelCount; ++member)
            if (((rows >> member) & 1u) != 0) play(snap, clips, member, velocity, stepPan, pitch, gate, pattern, sequence, instance, expression, length, performance);
        return;
    }
    if (performance.portamento) {
        const int samples = static_cast<int>(std::clamp<std::int64_t>(gate - 1, 1, 2147483647));
        // REQ-28: one slide glides one voice, the nearest in pitch that no other slide took at this instant.
        const int target = stepPitchBaseNote + pitch;
        const auto distance = [target](const Voice& v) { return std::abs((v.slidPitch >= 0 ? v.slidPitch : v.note) - target); };
        Voice* nearest = nullptr;
        for (auto& v : voices) {
            if (!v.active || v.preview || v.releasing || v.gateLeft <= 0 || v.synthPreset < 0 || v.plugin || v.slideClaimed
                || v.instance != instance || v.colourChannel != performance.channel || v.channel != c) continue;
            if (nearest == nullptr || distance(v) < distance(*nearest)) nearest = &v;
        }
        if (nearest == nullptr) return;
        auto& v = *nearest;
        v.slideClaimed = true;
        v.slidPitch = target;
        synthFor(v).slideTo(target, v.expressive ? SynthEngine::expressionChannel : 0, 1.0f, samples);
        v.glideSamples = samples;
        v.glideTarget = velocity / std::max(v.velocity, 1.0f / 127.0f);
        v.glideStep = (v.glideTarget - v.glideGain) / samples;
        return;
    }
    const SessionAudioClip* clip = clips[static_cast<std::size_t>(c)].load(std::memory_order_relaxed);
    if (clip == nullptr && !snap.channels[static_cast<std::size_t>(c)].isInstrument()) return;
    int root = stepPitchBaseNote;
    if (clip != nullptr && clip->keyZones && !snap.channels[static_cast<std::size_t>(c)].resynthesis.on) { clip = zoneFor(*clip, pitch, root); if (clip == nullptr) return; }
    Voice* started = start(snap.channels[static_cast<std::size_t>(c)], c, clip, velocity, stepPan, pitch, false, instance, root, expression, length, performance.channel);
    if (started == nullptr) return;
    Voice& v = *started;
    v.gateLeft = (v.synthPreset >= 0 || v.plugin || v.granular || v.resynth || v.soundFont) && gate < 0 ? static_cast<std::int64_t>(stepSamples) + 1 : gate;
    if (v.looping && v.gateLeft <= 0) v.gateLeft = static_cast<std::int64_t>(stepSamples) + 1; v.pattern = pattern; v.sequence = sequence; v.instance = instance;   // a loop with no length of its own lasts a step
    v.patternClip = pattern >= 0 && pattern < maxPatterns ? snap.clips[static_cast<std::size_t>(pattern)] : 0;
}

const SessionAudioClip* RackPlayer::zoneFor(const SessionAudioClip& map, int& semitones, int& root) noexcept {
    const int note = stepPitchBaseNote + semitones;
    for (const auto& zone : *map.keyZones)
        if (note >= zone.low && note <= zone.high) { semitones = note - zone.root; root = zone.root; return zone.clip.get(); }
    return nullptr;
}

auto RackPlayer::start(const Channel& channel, int index, const SessionAudioClip* clip, float velocity, float stepPan, int semitones, bool preview, int instance, int root, const NoteExpression* expression, std::int64_t length, int colourChannel) noexcept -> Voice* {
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
    chosen->colourChannel = colourChannel;
    if (chosen->plugin) {
        // Velocity goes to the plugin with the note; the channel's fader and pan are applied to its output.
        const int midiChannel = colourChannel > 0 ? colourChannel
            : expression != nullptr && expression->present ? freePluginChannel(index) : 1;
        chosen->midiChannel = midiChannel;
        if (colourChannel == 0 && midiChannel > 1) {   // MIDI-08 part 7: with the start of its expression, on a channel of its own
            chosen->expressive = true; chosen->expression = *expression; chosen->midiChannel = midiChannel;
            chosen->expressionLength = std::max<std::int64_t>(1, length);
            const auto first = midiExpression(expression->at(0.0));
            chosen->sent = first;
            emitNote(index, chosen->note, std::clamp(velocity, 1.0f / 127.0f, 1.0f), midiChannel, first.bend, first.pressure, first.slide);
        } else
        emitNote(index, chosen->note, std::clamp(velocity, 1.0f / 127.0f, 1.0f), midiChannel);
        ++pluginHeld;
    } else if (chosen->synthPreset >= 0) {
        auto& synth = synthFor(*chosen);
        // T1-04 D41: prepare() ran when the rack did (the rate is the same for every note); a reused voice needs
        // only the last note cleared away.
        synth.allSoundOff();
        // INST-06 part 3: a drum preset plays with the channel's drum settings (a copy on the stack, no allocation).
        // INST-05 part 6: a string preset plays with the channel's string settings the same way.
        synth.setPatch(channel.strings.applied(channel.drum.applied(channel.synthPatch())));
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
    } else if (clip != nullptr && clip->soundFont) {
        // T2-02: a SoundFont preset. The velocity picks the zones; the level is applied once, by the rack's stereo gains.
        auto& note = soundFontFor(*chosen);
        note.reset(clip->soundFont, sampleRate);
        const int midiVelocity = std::clamp(static_cast<int>(std::lround(velocity * 127.0f)), 1, 127);
        if (note.noteOn(clip->soundFontPreset, chosen->note, midiVelocity, false) == 0) { *chosen = Voice{}; return nullptr; }   // no zone for this key
        chosen->soundFont = true;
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
        } else if (const auto& sh = channel.shape; !sh.isDefault() && clip->frames > 0) {
            // PARITY-28: the sample's shaping, set up once here so the render loop only follows it.
            chosen->shaped = true;
            if (sh.fineCents != 0.0f) chosen->rate *= std::exp2(static_cast<double>(sh.fineCents) / 1200.0);
            const auto frames = static_cast<double>(clip->frames);
            const double skipped = std::floor(static_cast<double>(sh.start) * frames);
            chosen->playFrames = sh.reverse ? std::max(1.0, frames - skipped) : frames;   // where the position stops
            chosen->reversed = sh.reverse;
            chosen->position = sh.reverse ? 0.0 : skipped;
            if (sh.loop && !preview) {   // loop points: only while held, never on a preview click
                chosen->looping = true; chosen->loopPing = sh.pingPong;
                chosen->loopStart = std::floor(static_cast<double>(sh.loopStart) * frames);
                chosen->loopEnd = std::max(chosen->loopStart + 2.0, std::floor(static_cast<double>(sh.loopEnd) * frames));
                const double span = chosen->loopEnd - chosen->loopStart;
                chosen->loopFade = sh.pingPong ? 0.0 : std::min({std::floor(sampleRate * static_cast<double>(sh.crossfadeMs) / 1000.0 * chosen->rate), chosen->loopStart, span * 0.5});
            }
            if (sh.envelope) {
                const auto samplesFor = [&](float ms) { return std::max(0.0, sampleRate * static_cast<double>(ms) / 1000.0); };
                chosen->shapeEnvelope = true;
                chosen->envSustain = sh.sustain;
                const double attack = samplesFor(sh.attackMs), decay = samplesFor(sh.decayMs);
                chosen->envAttackStep = attack >= 1.0 ? static_cast<float>(1.0 / attack) : 1.0f;
                chosen->envDecayStep = decay >= 1.0 ? static_cast<float>((1.0 - sh.sustain) / decay) : 1.0f;
                chosen->envHoldLeft = static_cast<int>(samplesFor(sh.holdMs));
                chosen->envLevel = attack >= 1.0 ? 0.0f : 1.0f;
                chosen->envStage = attack >= 1.0 ? 0 : 1;
                chosen->envReleaseCoefficient = static_cast<float>(std::exp(-1.0 / std::max(1.0, samplesFor(sh.releaseMs) / 6.9)));   // -60 dB in releaseMs
            }
            if (sh.filter != SampleShape::filterOff) {
                chosen->filterKind = sh.filter;
                chosen->filterCoefficient = static_cast<float>(std::min(1.0, 1.0 - std::exp(-6.283185307179586 * static_cast<double>(sh.cutoff) / sampleRate)));
            }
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

void RackPlayer::applySampleExpression(Voice& v, const NoteExpression::Value& e) noexcept {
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

void RackPlayer::turnPartials(Voice& v, double ratio) noexcept {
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

float RackPlayer::hermite(const float* x, std::size_t frames, std::size_t i, float f) noexcept {
    const float y0 = x[i];
    const float ym = i > 0 ? x[i - 1] : 0.0f;
    const float y1 = i + 1 < frames ? x[i + 1] : 0.0f;
    const float y2 = i + 2 < frames ? x[i + 2] : 0.0f;
    const float c1 = 0.5f * (y1 - ym);
    const float c2 = ym - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
    return ((c3 * f + c2) * f + c1) * f + y0;
}

void RackPlayer::renderSample(int index, float* const* left, float* const* right) noexcept {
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
        v.slideClaimed = false;
        if (v.gateLeft > 0 && --v.gateLeft == 0) {
            if (v.synthPreset >= 0) synthFor(v).noteOff(v.note, v.expressive ? SynthEngine::expressionChannel : 0);
            else if (v.soundFont) { soundFontFor(v).noteOff(v.note); v.releasing = true; }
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
        } else if (v.soundFont) {
            auto& note = soundFontFor(v);
            note.renderOne(l, r);
            if (note.activeVoices() == 0) { v.active = false; continue; }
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
            // PARITY-28: a reversed note reads from the end back; both ways stop at the shaped length.
            if (v.looping) {   // loop points: wrap, or bounce, when the position leaves [loopStart, loopEnd)
                if (v.loopPing) {
                    if (!v.loopBack && v.position >= v.loopEnd) { v.position = 2.0 * v.loopEnd - v.position; v.loopBack = true; }
                    else if (v.loopBack && v.position <= v.loopStart) { v.position = 2.0 * v.loopStart - v.position; v.loopBack = false; }
                } else while (v.position >= v.loopEnd) v.position -= v.loopEnd - v.loopStart;
            }
            if (v.shaped && !v.looping && v.position >= v.playFrames) { v.active = false; continue; }
            const double at = v.reversed ? static_cast<double>(clip.frames - 1) - v.position : v.position;
            const auto i = static_cast<std::size_t>(std::max(0.0, at));
            if (i >= clip.frames) { v.active = false; continue; }
            const float* leftPcm = pcm.left.data() + offset;
            const float* rightPcm = clip.channels == 2 ? pcm.right.data() + offset : leftPcm;
            const auto readAt = [&](double where, float& outL, float& outR) {
                const auto k = std::min(static_cast<std::size_t>(std::max(0.0, where)), static_cast<std::size_t>(clip.frames - 1));
                const float fraction = static_cast<float>(std::max(0.0, where) - static_cast<double>(k));
                outL = fraction == 0.0f ? leftPcm[k] : hermite(leftPcm, clip.frames, k, fraction);
                outR = clip.channels == 2 ? (fraction == 0.0f ? rightPcm[k] : hermite(rightPcm, clip.frames, k, fraction)) : outL;
            };
            readAt(at, l, r);
            if (v.looping && v.loopFade > 0.0 && v.position >= v.loopEnd - v.loopFade) {   // the seam: blend in the sample one loop earlier
                float earlierL = 0.0f, earlierR = 0.0f;
                readAt(v.position - (v.loopEnd - v.loopStart), earlierL, earlierR);
                const float w = static_cast<float>((v.position - (v.loopEnd - v.loopFade)) / v.loopFade);
                l += (earlierL - l) * w; r += (earlierR - r) * w;
            }
        }
        if (v.synthPreset < 0) {   // MIDI-08 part 8: the slide low-pass, its state following the sound while open
            if (v.slideCoefficient < 1.0f) { v.slideL += (l - v.slideL) * v.slideCoefficient; v.slideR += (r - v.slideR) * v.slideCoefficient; l = v.slideL; r = v.slideR; }
            else { v.slideL = l; v.slideR = r; }
        }
        if (v.filterKind != 0) {   // PARITY-28: the channel's one-pole filter
            v.filterL += (l - v.filterL) * v.filterCoefficient; v.filterR += (r - v.filterR) * v.filterCoefficient;
            if (v.filterKind == SampleShape::filterLowPass) { l = v.filterL; r = v.filterR; }
            else { l -= v.filterL; r -= v.filterR; }
        }
        float fade = 1.0f;
        if (v.shapeEnvelope) {   // PARITY-28: attack, hold, decay to the sustain level, then the release after the gate
            if (v.releasing) v.envStage = 4;
            switch (v.envStage) {
            case 0: v.envLevel += v.envAttackStep; if (v.envLevel >= 1.0f) { v.envLevel = 1.0f; v.envStage = 1; } break;
            case 1: if (--v.envHoldLeft <= 0) v.envStage = 2; break;
            case 2: v.envLevel -= v.envDecayStep; if (v.envLevel <= v.envSustain) { v.envLevel = v.envSustain; v.envStage = 3; } break;
            case 3: break;
            default: v.envLevel *= v.envReleaseCoefficient; break;
            }
            fade = v.envLevel;
            if (v.envStage == 4 && v.envLevel < 0.001f) { v.active = false; continue; }
        } else if (v.releasing && !v.soundFont) {   // a SoundFont note ends when its own release has died away
            v.release *= releaseCoefficient;
            fade = v.release;
            if (fade < 0.001f) { v.active = false; if (v.synthPreset >= 0) synthFor(v).allSoundOff(); continue; }
        }
        if (v.glideSamples > 0)
            v.glideGain = --v.glideSamples == 0 ? v.glideTarget : v.glideGain + v.glideStep;
        fade *= v.glideGain;
        left[v.bus][index] += l * v.gl * fade;
        right[v.bus][index] += r * v.gr * fade;
        v.gl += v.dl; v.gr += v.dr;
        v.position += v.loopBack ? -v.rate : v.rate;
    }
}

std::uint32_t RackPlayer::nextRandom(int instance) noexcept {
    auto& state = instance >= 0 && instance < launchSlots + timelineSlots
        ? instanceRandom[static_cast<std::size_t>(instance)] : random;
    state ^= state << 13; state ^= state >> 17; state ^= state << 5;
    return state;
}

} // namespace alien::rack
