#include "ToneEngine.h"
#include "ExternalSyncEngine.h"
#include "MidiControllerProfile.h"
#include "MidiPadBank.h"
#include "PianoRollProcessing.h"
#include "PianoRollClipboard.h"
#include <algorithm>
#include <array>
#include <set>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>
#include <new>

// Count C++ heap allocation on the calling thread, including actual audio callbacks.
static thread_local std::size_t allocationCount = 0;
void* operator new(std::size_t size) {
    ++allocationCount;
    if (auto* pointer = std::malloc(size == 0 ? 1 : size)) return pointer;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

// Render the real device callback offline. A null output between two valid
// outputs also checks the callback's device-channel handling. No audio device,
// GUI, MIDI hardware, or timing sleeps are involved.
struct OfflineEngine {
    ToneEngine engine;
    std::array<float, 256> left{}, right{}, extra{};
    OfflineEngine() { engine.prepare(48000); }
    double render(int samples) {
        double energy = 0;
        while (samples > 0) {
            const int count = std::min(samples, static_cast<int>(left.size()));
            left.fill(std::numeric_limits<float>::quiet_NaN());
            right.fill(std::numeric_limits<float>::quiet_NaN());
            extra.fill(std::numeric_limits<float>::quiet_NaN());
            float* outputs[]{left.data(), right.data(), nullptr, extra.data()};
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 4, count, {});
            for (int i = 0; i < count; ++i) {
                require(std::isfinite(left[static_cast<std::size_t>(i)])
                    && left[static_cast<std::size_t>(i)] == right[static_cast<std::size_t>(i)]
                    && std::abs(left[static_cast<std::size_t>(i)]) <= 1.00001f,
                    "device callback must write finite matching samples to both mix outputs");
                require(extra[static_cast<std::size_t>(i)] == 0.0f, "outputs past the first two stay silent");
                energy += left[static_cast<std::size_t>(i)] * left[static_cast<std::size_t>(i)];
            }
            samples -= count;
        }
        return energy;
    }
    double settledEnergy() {
        render(12000); // Longer than every existing synth preset's release.
        return render(512);
    }
};

static std::vector<float> captureSamples(ToneEngine& engine, int sampleCount) {
    std::vector<float> captured(static_cast<std::size_t>(sampleCount));
    std::array<float, 256> left{}, right{};
    int offset = 0;
    while (offset < sampleCount) {
        const int count = std::min(sampleCount - offset, static_cast<int>(left.size()));
        float* outputs[]{left.data(), right.data()};
        engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, count, {});
        std::copy_n(left.begin(), count, captured.begin() + offset);
        offset += count;
    }
    return captured;
}

static std::vector<float> renderSequencerNote(int pitch, int velocity, ToneEngine& engine) {
    engine.prepare(48000);
    for (auto& step : engine.steps) step.store(false);
    engine.steps[0].store(true);
    engine.stepPitches[0].store(pitch);
    engine.stepVelocities[0].store(velocity);
    engine.patternMode.store(0);
    engine.playing.store(true);
    return captureSamples(engine, 2800);
}

static void perStepPitchAndVelocityTests() {
    ToneEngine pitchEngine;
    const auto pitchSamples = renderSequencerNote(69, 127, pitchEngine);
    int zeroCrossings = 0;
    constexpr int firstSample = 800;
    constexpr int lastSample = 2700;
    for (int i = firstSample + 1; i < lastSample; ++i)
        if (pitchSamples[static_cast<std::size_t>(i - 1)] <= 0.0f
            && pitchSamples[static_cast<std::size_t>(i)] > 0.0f) ++zeroCrossings;
    const double estimatedHz = static_cast<double>(zeroCrossings) * 48000.0
        / static_cast<double>(lastSample - firstSample);
    require(pitchEngine.currentStep.load() == 0 && estimatedHz > 400.0 && estimatedHz < 480.0,
        "selected step pitch controls the rendered oscillator frequency");

    ToneEngine loudEngine, quietEngine;
    const auto loud = renderSequencerNote(69, 127, loudEngine);
    const auto quiet = renderSequencerNote(69, 64, quietEngine);
    double loudEnergy = 0.0, quietEnergy = 0.0;
    for (int i = firstSample; i < lastSample; ++i) {
        const auto index = static_cast<std::size_t>(i);
        loudEnergy += static_cast<double>(loud[index]) * loud[index];
        quietEnergy += static_cast<double>(quiet[index]) * quiet[index];
    }
    const double rmsRatio = std::sqrt(quietEnergy / loudEnergy);
    require(rmsRatio > 0.45 && rmsRatio < 0.56,
        "selected step velocity scales the rendered note level");
    const auto gatedRelease = captureSamples(pitchEngine, 10000);
    require(std::all_of(gatedRelease.end() - 512, gatedRelease.end(),
        [](float value) { return std::abs(value) < 1.0e-10f; }),
        "step gate releases its selected pitch without leaving a stuck voice");
}

static alien::PianoRollPattern heldPattern(int pitch = 60) {
    alien::PianoRollPattern pattern;
    require(pattern.add(pitch, 0, pattern.loopSteps, 0.8f) != 0, "test pattern creation");
    return pattern;
}

static void playbackStopAndRestartTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    require(offline.render(256) == 0, "prepared engine is silent before transport or live input");
    require(engine.pianoRollNotes[0].publish(heldPattern()), "publish piano-roll clip");
    engine.patternMode.store(1);
    engine.playing.store(true);
    require(offline.render(9600) > 0.001, "piano-roll callback renders audible synth samples");
    require(engine.pianoRollPosition.load() >= 1599 && engine.pianoRollPosition.load() <= 1601,
        "piano-roll playhead follows rendered samples across callback boundaries");
    require(engine.currentStep.load() == -1, "piano-roll source leaves legacy sequencer inactive");
    engine.playing.store(false);
    require(offline.render(512) == 0 && engine.pianoRollPosition.load() < 0,
        "transport stop immediately silences clip and clears playhead");
    require(offline.render(1024) == 0, "stopped transport cannot emit stale clip notes");
    engine.playing.store(true);
    require(offline.render(256) > 0 && engine.pianoRollPosition.load() >= 41
        && engine.pianoRollPosition.load() <= 43, "restart begins sounding clip at step zero");
    engine.playing.store(false);
    engine.audioDeviceStopped();
    require(offline.render(256) == 0, "device stop clears rendered voices and transport clock");
    engine.prepare(48000);
    engine.playing.store(true);
    require(offline.render(256) > 0 && engine.pianoRollPosition.load() <= 43,
        "device prepare retains clip data and restarts scheduler without stale held-note state");
}

static void activeEditingTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    auto pattern = heldPattern();
    engine.pianoRollNotes[0].publish(pattern);
    engine.patternMode.store(1);
    engine.playing.store(true);
    require(offline.render(2000) > 0, "held clip starts before editing");
    require(pattern.erase(pattern.notes[0].id), "delete active clip note");
    engine.pianoRollNotes[0].publish(pattern);
    require(offline.settledEnergy() == 0 && engine.pianoRollPosition.load() > 2000,
        "deleting active note releases its voice while transport continues");

    // Added notes covering the current position start on the next callback.
    pattern.add(64, 0, 64);
    pattern.add(67, 0, 64);
    engine.pianoRollNotes[0].publish(pattern);
    require(offline.render(1024) > 0, "live snapshot insertion starts current-position chord");
    pattern.clear();
    engine.pianoRollNotes[0].publish(pattern);
    require(offline.settledEnergy() == 0, "clearing a playing chord releases every clip voice");
    engine.playing.store(false);
    require(offline.render(256) == 0, "stop after live edits leaves no stuck notes");
}

// A clip's drawn controller lanes reach the track synth, from a Session clip and from a Song region.
static void clipControllerPlaybackTests() {
    const auto render = [](int mode, bool bend, int noteChannel) {
        auto offline = std::make_unique<OfflineEngine>();
        auto& engine = offline->engine;
        auto pattern = heldPattern(60);
        pattern.notes[0].performance.channel = noteChannel;
        if (bend) require(pattern.setControllerPoint({0, alien::MidiControllerPoint::pitchBend, 16383}), "draw a bend");
        if (mode == 1) require(engine.pianoRollNotes[0].publish(pattern), "publish bent clip");
        else {
            auto song = std::make_shared<alien::ArrangementPlayback>();
            song->timeline.setLengthBars(2);
            require(song->timeline.placeBars(0, 0, 0, 1), "bend test region");
            song->clips[0][0].pattern = pattern;
            engine.arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(song));
        }
        engine.patternMode.store(mode);
        engine.playing.store(true);
        std::vector<float> heard;
        heard.reserve(20 * 256);
        offline->render(256);   // the transport and the clip start
        heard.insert(heard.end(), offline->left.begin(), offline->left.end());
        const auto before = allocationCount;
        for (int block = 1; block < 20; ++block) {
            offline->render(256);
            heard.insert(heard.end(), offline->left.begin(), offline->left.end());
        }
        require(allocationCount == before, "controller playback is allocation-free");
        return heard;
    };
    for (int mode : {1, 2})
        for (int noteChannel : {0, 3}) {
            const auto plain = render(mode, false, noteChannel);
            require(plain == render(mode, false, noteChannel), "the render without a bend repeats exactly");
            require(render(mode, true, noteChannel) != plain, "a drawn pitch bend is heard");
        }
}

static void sessionClipLaunchTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    engine.setActiveTracks(static_cast<int>(ToneEngine::sessionTracks));   // every slot plays a clip
    engine.patternMode.store(1);
    engine.playing.store(true);
    for (std::size_t track = 0; track < ToneEngine::sessionTracks; ++track) {
        engine.requestedPianoRollClip[track].store(0);
        const int pitch = track < 2 ? 60 : 60 + static_cast<int>(track);
        auto firstClip = heldPattern(pitch);
        if (track == 0) {
            firstClip.loopSteps = 32;
            firstClip.notes[0].lengthSteps = 32;
        }
        require(engine.pianoRollLaunches[track].publish(firstClip),
                "queue first scene track clip");
    }
    require(offline.render(256) > 0, "first queued scene starts with the transport");
    for (const auto& active : engine.activePianoRollClip)
        require(active.load() == 0, "first scene starts all tracks together");
    alien::PianoRollPattern emptyTrack;
    emptyTrack.loopSteps = 32;
    require(engine.pianoRollNotes[0].publish(emptyTrack), "clear one track while matching pitch plays on another");
    require(offline.render(256) > 0.001, "editing one track preserves another track's same-pitch voice");

    for (std::size_t track = 0; track < ToneEngine::sessionTracks; ++track) {
        engine.requestedPianoRollClip[track].store(1);
        require(engine.pianoRollLaunches[track].publish(heldPattern(67 + static_cast<int>(track))),
                "queue replacement scene track clip");
    }
    engine.synchronizedSceneLaunch.store(true);
    offline.render(95488);
    for (const auto& active : engine.activePianoRollClip)
        require(active.load() == 0, "scene waits for the next bar despite different track loop lengths");
    require(offline.render(1) > 0, "replacement scene sounds on the bar boundary");
    for (const auto& active : engine.activePianoRollClip)
        require(active.load() == 1, "scene activates every track together on the bar boundary");

    engine.synchronizedSceneLaunch.store(true);
    for (std::size_t track = 0; track < ToneEngine::sessionTracks; ++track) {
        engine.requestedPianoRollClip[track].store(-1);
        require(engine.pianoRollLaunches[track].publish({}), "queue session scene stop");
    }
    offline.render(95999);
    for (const auto& active : engine.activePianoRollClip)
        require(active.load() == 1, "quantized scene stop waits through the active loop");
    offline.render(1);
    for (const auto& active : engine.activePianoRollClip)
        require(active.load() == -1, "quantized scene stop clears each track");
    require(offline.settledEnergy() == 0, "quantized scene stop releases all tracks without stale audio");
}

static void sessionAudioClipTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    alien::SessionAudioClip audio;
    audio.sampleRate = 48000;
    audio.channels = 1;
    audio.frames = 1024;
    audio.left.assign(audio.frames, 0.5f);
    audio.buildWaveform();
    require(audio.valid(), "decoded audio asset satisfies the playback contract");

    engine.patternMode.store(1);
    engine.playing.store(true);
    engine.launchQuantizationSteps.store(4);
    engine.requestedPianoRollClip[0].store(2);
    alien::SessionClipLaunch launch;
    launch.audio = &audio;
    launch.clipIndex = 2;
    require(engine.pianoRollLaunches[0].publish(launch), "queue a beat-quantized Session audio clip");
    require(offline.render(256) > 0.1 && engine.activePianoRollClip[0].load() == 2,
        "Session audio clip starts at the running transport boundary and mixes into the output");
    require(offline.render(768) > 0.1 && engine.activePianoRollClip[0].load() == -1,
        "one-shot audio naturally ends and clears the active clip status");

    // Selecting a MIDI clip on the same track switches audio off at its
    // quantized boundary while the synthesizer continues to render notes.
    engine.launchQuantizationSteps.store(1);
    engine.requestedPianoRollClip[0].store(3);
    require(engine.pianoRollLaunches[0].publish(heldPattern(60)), "queue MIDI over the ended audio clip");
    require(offline.render(12000) > 0.01, "switching clip type preserves synth playback");
    engine.playing.store(false);
    require(offline.render(512) == 0, "transport stop clears audio and MIDI clip output");
}

static void launchQuantizationTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    engine.patternMode.store(1);
    engine.playing.store(true);
    engine.requestedPianoRollClip[0].store(0);
    require(engine.pianoRollLaunches[0].publish(heldPattern(60)), "queue initial quantization-test clip");
    require(offline.render(256) > 0 && engine.activePianoRollClip[0].load() == 0,
        "initial clip starts at transport start");

    engine.launchQuantizationSteps.store(4);
    engine.requestedPianoRollClip[0].store(1);
    require(engine.pianoRollLaunches[0].publish(heldPattern(64)), "queue beat-quantized clip");
    offline.render(23744);
    require(engine.activePianoRollClip[0].load() == 0, "beat-quantized launch waits until the next beat");
    offline.render(1);
    require(engine.activePianoRollClip[0].load() == 1, "beat-quantized launch switches at the beat boundary");

    engine.launchQuantizationSteps.store(16);
    engine.requestedPianoRollClip[0].store(2);
    require(engine.pianoRollLaunches[0].publish(heldPattern(67)), "queue bar-quantized clip");
    offline.render(71999);
    require(engine.activePianoRollClip[0].load() == 1, "bar-quantized launch waits for the next bar");
    offline.render(1);
    require(engine.activePianoRollClip[0].load() == 2, "bar-quantized launch switches at the bar boundary");
    engine.playing.store(false);
    require(offline.render(256) == 0, "quantized clip changes still stop without held notes");
}

static void panicPresetAndSourceTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    engine.pianoRollNotes[0].publish(heldPattern());
    engine.patternMode.store(1);
    engine.playing.store(true);
    require(offline.render(15000) > 0 && engine.pianoRollPosition.load() >= 2499,
        "clip progresses before panic");
    engine.notes.panic.store(true);
    require(offline.render(256) > 0 && engine.pianoRollPosition.load() <= 43,
        "panic restarts active clip coherently after silencing the synth");
    engine.preset.store(1); // Match the GUI's preset-change panic request.
    engine.notes.panic.store(true);
    require(offline.render(256) > 0 && engine.pianoRollPosition.load() <= 43,
        "preset panic does not leave scheduler references muting the new patch");

    engine.steps[0].store(true);
    engine.patternMode.store(0);
    require(offline.render(256) > 0 && engine.currentStep.load() == 0
        && engine.pianoRollPosition.load() < 0, "switching to legacy sequencer restarts its clock and produces audio");
    require(offline.settledEnergy() == 0, "legacy step gate still releases when following steps are disabled");
    engine.patternMode.store(1);
    require(offline.render(256) > 0 && engine.currentStep.load() == -1
        && engine.pianoRollPosition.load() <= 43, "switching back starts clip at zero without stale step state");
    engine.playing.store(false);
    require(offline.render(256) == 0, "stopping after source switches silences both sources");

    alien::PianoRollPattern empty;
    engine.pianoRollNotes[0].publish(empty);
    engine.notes.push(80, 0.9f);
    engine.notes.panic.store(true);
    require(offline.render(512) == 0, "panic discards pending keyboard note-ons instead of starting a stuck note");
}

static void liveKeyboardIsolationTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    auto pattern = heldPattern(60);
    engine.pianoRollNotes[0].publish(pattern);
    engine.patternMode.store(1);
    engine.playing.store(true);
    engine.notes.push(60, 0.8f); // Same pitch as the clip, separate synth source.
    require(offline.render(2048) > 0, "clip and live keyboard render together");
    pattern.clear();
    engine.pianoRollNotes[0].publish(pattern);
    require(offline.settledEnergy() > 0.001, "deleting clip note preserves same-pitch live keyboard voice");
    engine.notes.push(60, 0.0f);
    require(offline.settledEnergy() == 0, "live keyboard note-off releases surviving voice without stuck clip note");

    // The keyboard remains usable with transport stopped and an empty clip.
    engine.playing.store(false);
    offline.render(256);
    engine.notes.push(72, 0.7f);
    require(offline.render(2048) > 0, "live keyboard still works independently of transport");
    engine.notes.push(72, 0.0f);
    require(offline.settledEnergy() == 0, "stopped-transport keyboard note-off remains functional");
}

static void processedPatternTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    alien::PianoRollPattern pattern;
    alien::PianoRollSelection selection;
    selection.add(pattern.add(60, 0.5, 3));
    selection.add(pattern.add(64, 0.5, 3));
    selection.add(pattern.add(67, 0.5, 3));
    alien::StrumSettings strum;
    strum.delaySteps = 0.125;
    require(alien::processStrum(pattern, selection, strum).changed(), "strum chord for real callback");
    require(engine.pianoRollNotes[0].publish(pattern), "publish substep strum snapshot");
    engine.patternMode.store(1);
    engine.playing.store(true);
    require(offline.render(3000) == 0, "substep note must not sound before its exact half-step start");
    require(offline.render(2048) > 0.001, "processed fractional chord sounds through the real callback");

    // Replace sounding notes using the same snapshots published by the editor.
    // Removing the result must release every old and new pitch, including rapid
    // chopper fragments and randomized timing/pitch changes.
    alien::ChopSettings chop;
    chop.divisionSteps = 0.25;
    chop.gate = 0.5;
    const auto chopped = alien::processChop(pattern, selection, chop);
    require(chopped.changed() && pattern.notes.size() == 36, "chop creates bounded fractional fragments");
    require(engine.pianoRollNotes[0].publish(pattern), "publish chopped active clip");
    require(offline.render(24000) > 0.001, "rapid chopped notes render finite audio");
    alien::RandomizeSettings randomize;
    randomize.pitchSemitones = 12;
    randomize.timingSteps = 0.125;
    randomize.seed = 287;
    require(alien::processRandomize(pattern, chopped.selection, randomize).changed(),
        "randomize a sounding chopped clip");
    engine.pianoRollNotes[0].publish(pattern);
    offline.render(1024);
    alien::QuantizeSettings quantize;
    quantize.gridSteps = 0.5;
    quantize.swing = 0.3;
    alien::processQuantize(pattern, chopped.selection, quantize);
    require(engine.pianoRollNotes[0].publish(pattern), "publish swung quantized snapshot");
    offline.render(12000);
    pattern.clear();
    engine.pianoRollNotes[0].publish(pattern);
    require(offline.settledEnergy() == 0, "processing then clearing must leave no held old or new pitch");
    engine.playing.store(false);
    require(offline.render(256) == 0, "transport stop after processing remains silent");
}

static void clipboardPlaybackTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    alien::PianoRollPattern pattern;
    alien::PianoRollSelection selected;
    selected.add(pattern.add(60, 0, 8));
    selected.add(pattern.add(64, 0, 8));
    const auto original = pattern;
    alien::PianoRollClipboard clipboard;
    require(clipboard.copy(pattern, selected).status == alien::ClipboardStatus::copied, "copy sounding chord");
    engine.patternMode.store(1);
    engine.playing.store(true);
    engine.pianoRollNotes[0].publish(pattern);
    require(offline.render(2048) > 0, "source chord sounds before clipboard edits");
    require(clipboard.paste(pattern, 0.25).changed(), "paste overlapping chord with fresh IDs");
    engine.pianoRollNotes[0].publish(pattern);
    require(offline.render(2048) > 0, "pasted overlap keeps chord sounding");
    engine.pianoRollNotes[0].publish(original); // Undo Paste, keeping source notes.
    require(offline.render(2048) > 0, "undoing pasted overlap preserves original held pitches");
    pattern = original;
    require(alien::duplicatePianoRollSelection(pattern, selected).changed(), "duplicate after original chord end");
    engine.pianoRollNotes[0].publish(pattern);
    require(offline.render(48000) > 0, "duplicated chord plays across original end boundary");
    engine.pianoRollNotes[0].publish(original); // Undo while only the duplicate holds.
    require(offline.settledEnergy() == 0, "undoing sounding duplicate releases all copied pitches");
    engine.playing.store(false);
    require(offline.render(512) == 0, "Stop after clipboard undo leaves no stuck notes");
}

static void hardwareMidiTests() {
    OfflineEngine offline;
    auto& e = offline.engine;
    const auto device = e.midi.beginSession();
    e.midi.push(device, 0x90, 60, 127);
    require(offline.render(2048) > 0 && e.midi.isNoteOn(60), "external MIDI plays with stopped transport");
    e.midi.push(device, 0xb0, 64, 127); e.midi.push(device, 0x90, 60, 0);
    require(offline.settledEnergy() > 0.001, "MIDI CC64 holds a velocity-zero release");
    e.midi.push(device, 0xb0, 64, 0);
    require(offline.settledEnergy() == 0 && !e.midi.isNoteOn(60), "pedal-up clears MIDI sound and highlight");
    // DJ-06: a pad the DJ window has taken does not play the studio; with the window closed it does again.
    {
        alien::dj::controls::Map djMap; djMap.bind({true, -1, 60}, "hotcue1", 0); djMap.bind({false, -1, 64}, "eqlow", 0);
        e.djMidi.publish(djMap); e.djMidi.setOpen(true);
        e.midi.push(device, 0x90, 60, 127); offline.render(2048);
        require(!e.midi.isNoteOn(60), "a DJ pad does not sound in the studio");
        e.midi.push(device, 0x80, 60, 0); offline.settledEnergy(); e.djMidi.setOpen(false);
        e.midi.push(device, 0x90, 60, 127); offline.render(2048);
        require(e.midi.isNoteOn(60), "closed, the pad is the studio's again");
        e.midi.push(device, 0x80, 60, 0); offline.settledEnergy(); e.djMidi.publish({});
    }
    e.midi.push(device, 0x90, 60, 20); const auto soft = offline.render(2048);
    e.midi.push(device, 0x80, 60, 0); offline.settledEnergy();
    e.midi.push(device, 0x90, 60, 120); const auto loud = offline.render(2048);
    require(loud > soft * 10, "hardware velocity changes actual rendered synth energy");

    // Three owners hold the same pitch: live typing and two MIDI channels.
    e.notes.push(60, 0.8f); e.midi.push(device, 0x91, 60, 100); offline.render(256);
    e.midi.push(device, 0xb0, 120, 0);
    require(offline.settledEnergy() > 0.001 && e.midi.isNoteOn(60), "MIDI CC120 does not silence other channels or typing piano");
    e.midi.push(device, 0x81, 60, 0);
    require(offline.settledEnergy() > 0.001 && !e.midi.isNoteOn(60), "MIDI note-off preserves same-pitch typing voice");
    e.notes.push(60, 0);
    require(offline.settledEnergy() == 0, "final typing release leaves no copied MIDI voice");

    e.notes.push(72, 0.8f); e.midi.push(device, 0x90, 60, 100); offline.render(256);
    for (int n = 0; n < 1200; ++n) e.midi.push(device, 0x90, n % 128, 100);
    require(offline.settledEnergy() > 0.001 && !e.midi.isNoteOn(60), "MIDI overflow resets MIDI while preserving live GUI input");
    e.notes.push(72, 0); require(offline.settledEnergy() == 0, "overflow recovery leaves no stuck MIDI notes");
    e.midi.push(device, 0x90, 60, 100); offline.render(512);
    e.midi.beginSession(); // Device change/disconnect.
    require(offline.settledEnergy() == 0 && !e.midi.isNoteOn(60), "device session change releases MIDI voices");
    require(!e.midi.push(device, 0x90, 60, 127), "late old-device notes cannot restart sound");
    const auto replacement = e.midi.beginSession();
    e.midi.push(replacement, 0x90, 60, 100); require(offline.render(512) > 0, "new device works without app restart");
    e.preset.store(2); e.notes.panic.store(true);
    require(offline.render(512) == 0 && !e.midi.isNoteOn(60), "preset panic clears MIDI gates and pedal state");
    e.midi.push(replacement, 0x90, 67, 100); require(offline.render(512) > 0, "MIDI remains enabled after preset panic");
    e.audioDeviceStopped();
    require(offline.render(512) == 0 && !e.midi.isNoteOn(67), "audio-device stop clears MIDI voices and highlights");
    e.midi.push(replacement, 0x90, 67, 100); e.prepare(48000);
    require(offline.render(512) == 0, "audio restart discards pre-reset queued note-ons");
    e.midi.push(replacement, 0x90, 67, 100); require(offline.render(512) > 0, "fresh MIDI plays after audio restart");
    e.midi.requestReset(); require(offline.settledEnergy() == 0, "manual/blur reset releases final MIDI voice");
    e.preset.store(0); e.patternMode.store(1); e.playing.store(true);
    auto clip = heldPattern(60); e.pianoRollNotes[0].publish(clip); offline.render(512);
    e.midi.push(replacement, 0x90, 60, 100); offline.render(512);
    e.midi.push(replacement, 0x80, 60, 0);
    require(offline.settledEnergy() > 0.001, "MIDI release preserves equal-pitch piano-roll playback");
    clip.clear(); e.pianoRollNotes[0].publish(clip);
    require(offline.settledEnergy() == 0, "clearing final clip owner releases shared pitch");
    e.midi.push(replacement, 0x90, 64, 100); require(offline.render(512) > 0, "MIDI plays over an empty running clip");
    e.patternMode.store(0);
    require(offline.render(512) == 0 && !e.midi.isNoteOn(64), "source switch clears MIDI state coherently");
}

static void hardwareMidiOutputTests() {
    OfflineEngine live;
    auto& engine = live.engine;
    const alien::MidiOutputTarget target{"live-device", "External Synth", 7};
    engine.tracks[0].setMidiOutput(target);
    engine.midiOutputs[0].setEnabled(true);
    engine.liveDrumTrack.store(0);
    live.render(256); // Let the input route change settle before delivering the first note.
    const auto device = engine.midi.beginSession();
    engine.midi.push(device, 0x92, 67, 110);
    allocationCount = 0;
    live.render(512);
    require(allocationCount == 0, "live MIDI output events enter the audio-thread queue without allocation");
    alien::MidiOutputPipe::Event event;
    bool noteOn = false;
    while (engine.midiOutputs[0].popCompleted(event))
        if (event.bytes[0] == 0x96 && event.bytes[1] == 67 && event.bytes[2] == 110) noteOn = true;
    require(noteOn, "live MIDI input is routed to its track output target and configured channel");
    engine.midi.push(device, 0x82, 67, 0);
    live.render(256);
    bool noteOff = false;
    while (engine.midiOutputs[0].popCompleted(event))
        if (event.bytes[0] == 0x86 && event.bytes[1] == 67) noteOff = true;
    require(noteOff, "live MIDI note-off reaches the configured track output");

    const auto routedDevice = engine.midi.beginSession(3);
    engine.tracks[0].monitor.store(static_cast<int>(alien::InputMonitor::always));
    engine.tracks[0].midiInputSource.store(3);
    engine.tracks[0].midiInputChannel.store(3);
    live.render(256);
    while (engine.midiOutputs[0].popCompleted(event)) {}
    engine.midi.push(device, 0xc2, 100, 0);       // Wrong device.
    engine.midi.push(routedDevice, 0xc1, 101, 0); // Wrong input channel.
    engine.midi.push(routedDevice, 0xb2, 0, 4);
    engine.midi.push(routedDevice, 0xb2, 32, 8);
    engine.midi.push(routedDevice, 0xc2, 12, 0);
    engine.midi.push(routedDevice, 0xa2, 67, 91);
    allocationCount = 0;
    live.render(512);
    require(allocationCount == 0, "live program changes and poly pressure are allocation-free");
    const std::array<std::array<std::uint8_t, 4>, 4> expected{{
        {0xb6, 0, 4, 3}, {0xb6, 32, 8, 3}, {0xc6, 12, 0, 2}, {0xa6, 67, 91, 3}
    }};
    for (const auto& message : expected)
        require(engine.midiOutputs[0].popCompleted(event) && event.bytes[0] == message[0]
                && event.bytes[1] == message[1] && event.bytes[2] == message[2] && event.size == message[3],
                "live bank, program and poly pressure preserve order and use the configured port and output channel");
    require(!engine.midiOutputs[0].popCompleted(event), "live advanced messages respect input source and channel filters");

    OfflineEngine sequenced;
    auto& song = sequenced.engine;
    song.tracks[0].setMidiOutput({"clip-device", "Clip Synth", 2});
    song.midiOutputs[0].setEnabled(true);
    song.patternMode.store(1); song.playing.store(true);
    song.pianoRollNotes[0].publish(heldPattern(60));
    sequenced.render(512);
    bool clipNote = false;
    while (song.midiOutputs[0].popCompleted(event))
        if (event.bytes[0] == 0x91 && event.bytes[1] == 60 && event.bytes[2] > 0) clipNote = true;
    require(clipNote, "a playing MIDI clip routes note-on events to its track output");
    const auto epoch = song.midiOutputs[0].epoch();
    song.playing.store(false);
    sequenced.render(256);
    require(song.midiOutputs[0].epoch() > epoch, "transport stop requests an output panic to prevent stuck hardware notes");
}

// PARITY-19: moving the Song while stopped sends a timecode Full Frame to the outputs that ask for timecode.
static void stoppedTimecodeLocateTests() {
    OfflineEngine stopped;
    auto& engine = stopped.engine;
    alien::MidiOutputTarget target{"tc-device", "Video", 1};
    target.sendTimecode = true;
    engine.tracks[0].setMidiOutput(target);
    engine.midiOutputs[0].setEnabled(true);
    engine.tracks[1].setMidiOutput({"plain-device", "Synth", 1});
    engine.midiOutputs[1].setEnabled(true);
    engine.patternMode.store(2);
    engine.bpm.store(120.0f);
    stopped.render(256);
    alien::MidiOutputPipe::Event event;
    require(!engine.midiOutputs[0].popCompleted(event), "a stopped Song sends no timecode by itself");
    engine.timelineSeek.store(static_cast<std::int64_t>(4 * alien::timeline::ticksPerBeat));   // 2 s at 120 BPM
    allocationCount = 0;
    stopped.render(256);
    require(allocationCount == 0, "a stopped locate does not allocate");
    require(engine.midiOutputs[0].popCompleted(event) && event.size == 10 && event.bytes[0] == 0xf0
        && event.bytes[5] == 0x60 && event.bytes[6] == 0 && event.bytes[7] == 2 && event.bytes[8] == 0,
        "the locate is a full frame for the new position");
    require(!engine.midiOutputs[0].popCompleted(event), "one locate per move");
    require(!engine.midiOutputs[1].popCompleted(event), "an output without timecode hears nothing");
}

// PARITY-09: a track's MIDI FX chain changes what its clips play, track by track, and never strands a note. The notes
// are read where the track sends them on (its MIDI output), which is after the chain.
struct FxNote { int pitch; bool on; };
static std::vector<FxNote> drainTrackNotes(ToneEngine& engine, std::size_t track) {
    std::vector<FxNote> notes;
    alien::MidiOutputPipe::Event event;
    while (engine.midiOutputs[track].popCompleted(event)) {
        const int kind = event.bytes[0] & 0xf0;
        if (kind == 0x90 && event.bytes[2] > 0) notes.push_back({event.bytes[1], true});
        else if (kind == 0x80 || kind == 0x90) notes.push_back({event.bytes[1], false});
    }
    return notes;
}

static alien::midifx::ChainSettings fxChain(std::initializer_list<alien::midifx::Device> devices) {
    alien::midifx::ChainSettings chain;
    for (const auto& d : devices) require(chain.add(d), "a MIDI FX device is accepted");
    return chain;
}

static alien::midifx::Device fxDevice(alien::midifx::Kind kind, std::initializer_list<float> values = {}) {
    auto d = alien::midifx::Device::make(kind);
    int i = 0;
    for (const float v : values) d.param[static_cast<std::size_t>(i++)] = v;
    return d;
}

static std::set<int> fxSounding(const std::vector<FxNote>& notes) {
    std::set<int> held;
    for (const auto& n : notes) { if (n.on) held.insert(n.pitch); else held.erase(n.pitch); }
    return held;
}

// A note played live into an armed track goes through that track's chain, and its release ends what the chain made.
static void midiFxLiveInputTests() {
    using alien::midifx::Kind;
    const auto armedEngine = [](OfflineEngine& offline) {
        auto& engine = offline.engine;
        engine.tracks[0].setMidiOutput({"fx-device", "FX Synth", 2});
        engine.midiOutputs[0].setEnabled(true);
        engine.tracks[0].armed.store(true);
        offline.render(256);   // let the routing settle
        return engine.midi.beginSession();
    };
    {   // A chord chain: one key becomes a triad, the release ends all three.
        OfflineEngine offline;
        auto& engine = offline.engine;
        const auto device = armedEngine(offline);
        engine.midiFxChains[0].publish(fxChain({fxDevice(Kind::chord)}));
        offline.render(256);
        drainTrackNotes(engine, 0);
        engine.midi.push(device, 0x90, 60, 100); offline.render(512);
        auto notes = drainTrackNotes(engine, 0);
        require(fxSounding(notes) == std::set<int>({60, 64, 67}), "a live key plays the chain's chord");
        engine.midi.push(device, 0x80, 60, 0); offline.render(512);
        notes = drainTrackNotes(engine, 0);
        require(fxSounding(notes).empty() && engine.midiFxSounding(0) == 0, "releasing the key ends every note the chain made");
    }
    {   // The chain is switched on while a key is down: the release still ends the note that started without it.
        OfflineEngine offline;
        auto& engine = offline.engine;
        const auto device = armedEngine(offline);
        engine.midi.push(device, 0x90, 62, 100); offline.render(512);
        auto notes = drainTrackNotes(engine, 0);
        require(fxSounding(notes) == std::set<int>({62}), "without a chain the live note plays as played");
        engine.midiFxChains[0].publish(fxChain({fxDevice(Kind::pitch, {12})}));
        offline.render(256);
        engine.midi.push(device, 0x80, 62, 0); offline.render(512);
        notes = drainTrackNotes(engine, 0);
        require(fxSounding(notes).empty(), "a key pressed before the chain was added ends normally");
        engine.midi.push(device, 0x90, 62, 100); offline.render(512);
        notes = drainTrackNotes(engine, 0);
        require(fxSounding(notes) == std::set<int>({74}), "the next press goes through the chain");
        engine.midiFxChains[0].publish(alien::midifx::ChainSettings{});
        offline.render(256);
        drainTrackNotes(engine, 0);
        engine.midi.push(device, 0x80, 62, 0); offline.render(512);
        notes = drainTrackNotes(engine, 0);
        require(fxSounding(notes).empty() && engine.midiFxSounding(0) == 0, "removing the chain with a key down leaves no note sounding");
    }
}

// A Song lane moves a MIDI effect's number while the Song plays, and the number goes back when it stops.
static void midiFxLaneEngineTests() {
    using alien::midifx::Kind;
    const auto chain = fxChain({fxDevice(Kind::pitch, {0})});
    const auto playSong = [&](bool withLane, std::set<int>& heard, bool& restored) {
        OfflineEngine offline;
        auto& engine = offline.engine;
        engine.tracks[0].setMidiOutput({"fx-device", "FX Synth", 2});
        engine.midiOutputs[0].setEnabled(true);
        engine.midiFxChains[0].publish(chain);
        auto song = std::make_shared<alien::ArrangementPlayback>();
        song->timeline.setLengthBars(2);
        require(song->timeline.placeBars(0, 0, 0, 1), "lane test region");
        song->clips[0][0].pattern = heldPattern(60);
        if (withLane) {
            alien::automation::MidiFxLane lane;
            lane.track = 0; lane.device = chain.devices[0].id; lane.param = 0;
            lane.points = {{0, 0.625f, alien::automation::Curve::linear}};   // 12 semitones up, across -48 to 48
            song->timeline.midiFxLanes.push_back(lane);
        }
        engine.arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(song));
        engine.patternMode.store(2); engine.playing.store(true);
        offline.render(2048);
        heard.clear();
        for (const auto& n : drainTrackNotes(engine, 0)) if (n.on) heard.insert(n.pitch);
        // Stopped, and played from a clip instead: the chain runs the numbers the person set again.
        engine.playing.store(false); offline.render(512); drainTrackNotes(engine, 0);
        engine.pianoRollNotes[0].publish(heldPattern(60));
        engine.patternMode.store(1); engine.playing.store(true);
        offline.render(2048);
        std::set<int> clipHeard;
        for (const auto& n : drainTrackNotes(engine, 0)) if (n.on) clipHeard.insert(n.pitch);
        restored = clipHeard.count(60) == 1 && clipHeard.size() == 1;
    };
    std::set<int> heard; bool restored = false;
    playSong(false, heard, restored);
    require(heard == std::set<int>{60} && restored, "with no lane the Song's note passes through the chain as set");
    playSong(true, heard, restored);
    require(heard == std::set<int>{72}, "a lane moves the Pitch effect twelve semitones while the Song plays");
    require(restored, "after the Song, the chain plays the numbers the person set");
}

// PARITY-33 part 5: a Song's master volume lane silences or passes the mix while the Song plays.
static void mixLaneEngineTests() {
    const auto energyWith = [](std::optional<float> masterValue) {
        OfflineEngine offline;
        auto& engine = offline.engine;
        auto song = std::make_shared<alien::ArrangementPlayback>();
        song->timeline.setLengthBars(2);
        require(song->timeline.placeBars(0, 0, 0, 1), "mix lane test region");
        song->clips[0][0].pattern = heldPattern(60);
        if (masterValue) {
            alien::automation::MixLane lane;
            lane.stage = alien::automation::MixStage::master; lane.parameter = alien::automation::Parameter::volume;
            lane.points = {{0, *masterValue, alien::automation::Curve::linear}};
            song->timeline.mixLanes.push_back(lane);
            require(song->timeline.valid(), "the Song with a master lane is valid");
        }
        engine.arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(song));
        engine.patternMode.store(2); engine.playing.store(true);
        offline.render(4096);   // the master fader glides to the lane
        return offline.render(4096);
    };
    const double plain = energyWith(std::nullopt), muted = energyWith(0.0f), quiet = energyWith(0.5f);
    require(plain > 0.0001, "the Song sounds with no lane");
    require(muted < plain * 0.0001, "a master volume lane at zero silences the Song");
    require(quiet < plain * 0.5 && quiet > plain * 0.05, "a master volume lane at half turns it down");
}

// PARITY-33: mute lanes on a track and on the master while the Song plays.
static void muteLaneEngineTests() {
    const auto energyWith = [](int where, float value) {
        OfflineEngine offline;
        auto& engine = offline.engine;
        auto song = std::make_shared<alien::ArrangementPlayback>();
        song->timeline.setLengthBars(2);
        require(song->timeline.placeBars(0, 0, 0, 1), "mute lane test region");
        song->clips[0][0].pattern = heldPattern(60);
        const std::vector<alien::automation::Point> points{{0, value, alien::automation::Curve::hold}};
        if (where == 0) song->timeline.automationLanes.push_back({0, alien::automation::Parameter::mute, true, points});
        if (where == 1) song->timeline.mixLanes.push_back({alien::automation::MixStage::master, 0, alien::automation::Parameter::mute, true, points});
        require(song->timeline.valid(), "the Song with a mute lane is valid");
        engine.arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(song));
        engine.patternMode.store(2); engine.playing.store(true);
        offline.render(4096);
        return offline.render(4096);
    };
    const double plain = energyWith(-1, 0.0f);
    require(energyWith(0, 1.0f) < plain * 0.0001 && energyWith(0, 0.0f) > plain * 0.5, "a track mute lane mutes and unmutes the track");
    require(energyWith(1, 1.0f) < plain * 0.0001 && energyWith(1, 0.0f) > plain * 0.5, "a master mute lane mutes and unmutes the mix");
}

static void midiFxEngineTests() {
    using alien::midifx::Kind;
    const auto routeTrack = [](ToneEngine& engine, std::size_t track) {
        engine.tracks[track].setMidiOutput({"fx-device", "FX Synth", 2});
        engine.midiOutputs[track].setEnabled(true);
    };
    // Chord: one clip note becomes a triad, and the whole triad ends with it.
    {
        OfflineEngine offline;
        auto& engine = offline.engine;
        routeTrack(engine, 0);
        engine.midiFxChains[0].publish(fxChain({fxDevice(Kind::chord)}));
        engine.pianoRollNotes[0].publish(heldPattern(60));
        engine.patternMode.store(1); engine.playing.store(true);
        offline.render(1024);
        require(engine.midiFxActive(0), "the track's chain is adopted at the next block");
        auto notes = drainTrackNotes(engine, 0);
        require((fxSounding(notes) == std::set<int>{60, 64, 67}) && engine.midiFxSounding(0) == 3, "a Chord device turns a clip note into a triad");
        // A stop resets the track's MIDI output (a panic to the hardware), so what shows the notes ended is the chain itself.
        const auto epoch = engine.midiOutputs[0].epoch();
        engine.playing.store(false);
        offline.render(512);
        require(engine.midiFxSounding(0) == 0 && engine.midiOutputs[0].epoch() > epoch, "stopping the transport ends every chord note and panics the output");
    }
    // Each track has its own chain.
    {
        OfflineEngine offline;
        auto& engine = offline.engine;
        routeTrack(engine, 0); routeTrack(engine, 1);
        engine.midiFxChains[0].publish(fxChain({fxDevice(Kind::pitch, {12})}));
        engine.pianoRollNotes[0].publish(heldPattern(60));
        engine.pianoRollNotes[1].publish(heldPattern(60));
        engine.patternMode.store(1); engine.playing.store(true);
        offline.render(1024);
        require(fxSounding(drainTrackNotes(engine, 0)) == std::set<int>{72}, "track 1's Pitch device moves its note up an octave");
        require(fxSounding(drainTrackNotes(engine, 1)) == std::set<int>{60}, "track 2, with no chain, plays the clip as written");
    }
    // Arpeggiator: a held clip chord is played one note at a time on the grid; bypassing it ends its note.
    {
        OfflineEngine offline;
        auto& engine = offline.engine;
        routeTrack(engine, 0);
        alien::PianoRollPattern chord;
        for (const int pitch : {60, 64, 67}) require(chord.add(pitch, 0, chord.loopSteps, 0.8f) != 0, "chord notes");
        engine.midiFxChains[0].publish(fxChain({fxDevice(Kind::arpeggiator, {4, 0, 1})}));   // 1/16, up, one octave
        engine.pianoRollNotes[0].publish(chord);
        engine.patternMode.store(1); engine.playing.store(true);
        offline.render(48000 * 2);   // two seconds: 16 sixteenths at 120 BPM
        auto notes = drainTrackNotes(engine, 0);
        std::vector<int> struck;
        for (const auto& n : notes) if (n.on) struck.push_back(n.pitch);
        require(struck.size() >= 12, "the arpeggiator strikes on its grid");
        bool inOrder = true;
        for (std::size_t i = 0; i < struck.size(); ++i) inOrder &= struck[i] == (i % 3 == 0 ? 60 : i % 3 == 1 ? 64 : 67);
        require(inOrder, "up through the held notes, over and over");
        require(fxSounding(notes).size() <= 1, "only one arpeggio note sounds at a time");
        engine.midiFxChains[0].publish(alien::midifx::ChainSettings{});   // bypassed mid-note
        offline.render(512);
        notes = drainTrackNotes(engine, 0);
        require(!engine.midiFxActive(0) && engine.midiFxSounding(0) == 0, "removing the chain empties it");
        engine.playing.store(false);
        offline.render(512);
        const auto after = drainTrackNotes(engine, 0);
        std::vector<FxNote> everything = notes; everything.insert(everything.end(), after.begin(), after.end());
        require(fxSounding(everything).empty(), "bypass and stop leave no note hanging");
    }
    // Note Length and a transport stop part-way through a timed note.
    {
        OfflineEngine offline;
        auto& engine = offline.engine;
        routeTrack(engine, 0);
        engine.midiFxChains[0].publish(fxChain({fxDevice(Kind::noteLength, {5, 0})}));   // a bar long, fixed
        engine.pianoRollNotes[0].publish(heldPattern(60));
        engine.patternMode.store(1); engine.playing.store(true);
        offline.render(2048);
        auto notes = drainTrackNotes(engine, 0);
        require(fxSounding(notes) == std::set<int>{60} && engine.midiFxSounding(0) == 1, "the note sounds");
        engine.playing.store(false);
        offline.render(512);
        require(engine.midiFxSounding(0) == 0, "a transport stop ends a note Note Length was still timing");
        engine.playing.store(true);
        offline.render(1024);
        require(engine.midiFxSounding(0) == 1, "and the next play starts it cleanly");
    }
    // Switching a chain on while a note sounds does not strand the note.
    {
        OfflineEngine offline;
        auto& engine = offline.engine;
        routeTrack(engine, 0);
        engine.pianoRollNotes[0].publish(heldPattern(60));
        engine.patternMode.store(1); engine.playing.store(true);
        offline.render(1024);
        auto notes = drainTrackNotes(engine, 0);
        engine.midiFxChains[0].publish(fxChain({fxDevice(Kind::pitch, {5})}));
        offline.render(512);
        engine.playing.store(false);
        offline.render(512);
        require(engine.midiFxSounding(0) == 0 && !fxSounding(notes).empty(),
                "a chain switched on mid-note and then stopped leaves nothing in the chain, and the track's output is panicked");
    }
    // Real time: a busy chain allocates nothing in the callback.
    {
        OfflineEngine offline;
        auto& engine = offline.engine;
        routeTrack(engine, 0);
        engine.midiFxChains[0].publish(fxChain({fxDevice(Kind::chord), fxDevice(Kind::arpeggiator), fxDevice(Kind::scale),
                                                fxDevice(Kind::noteLength, {1, 1}), fxDevice(Kind::random, {100, 7, 10})}));
        alien::PianoRollPattern chord;
        for (const int pitch : {60, 64, 67}) chord.add(pitch, 0, chord.loopSteps, 0.8f);
        engine.pianoRollNotes[0].publish(chord);
        engine.patternMode.store(1); engine.playing.store(true);
        offline.render(512);
        allocationCount = 0;
        offline.render(48000);
        require(allocationCount == 0, "a running MIDI FX chain allocates nothing in the audio callback");
        require(!drainTrackNotes(engine, 0).empty(), "and it is playing");
    }
}

// INST-05 / INST-06: a track's synth plays its preset with the track's string settings, without allocating.
static void trackSoundSettingsTests() {
    const auto pluck = [](const alien::StringSettings& strings) {
        ToneEngine e;
        e.prepare(48000);
        e.patternMode.store(1); e.playing.store(true);
        e.tracks[0].preset.store(32);   // Nylon Guitar
        e.tracks[0].setSound({}, strings);
        e.pianoRollNotes[0].publish(heldPattern(60));
        std::array<float, 256> l{}, r{};
        std::vector<float> out;
        for (int b = 0; b < 120; ++b) {
            float* channels[]{l.data(), r.data()};
            const auto allocationsBefore = allocationCount;
            e.audioDeviceIOCallbackWithContext(nullptr, 0, channels, 2, 256, {});
            require(allocationCount == allocationsBefore, "a track's sound settings allocate nothing");
            out.insert(out.end(), l.begin(), l.end());
        }
        return out;
    };
    const auto peak = [](const std::vector<float>& x, std::size_t from, std::size_t to) {
        float p = 0; for (std::size_t i = from; i < to && i < x.size(); ++i) p = std::max(p, std::abs(x[i])); return p;
    };
    const auto plain = pluck({});
    require(peak(plain, 0, 4800) > 0.01f, "the string track sounds");
    alien::StringSettings shorter; shorter.ring = 0.25f;
    const auto quick = pluck(shorter);
    require(peak(quick, 0, 4800) > 0.5f * peak(plain, 0, 4800) && peak(quick, 19200, 24000) < 0.75f * peak(plain, 19200, 24000),
            "a quarter of the ring dies away sooner");
    require(pluck(alien::StringSettings{}) == plain, "default settings play the preset as it is");
}

static void independentTrackMixerTests() {
    ToneEngine e;
    e.prepare(48000);
    e.patternMode.store(1); e.playing.store(true);
    e.tracks[0].preset.store(0); e.tracks[1].preset.store(1);
    e.tracks[0].pan.store(-1); e.tracks[1].pan.store(1);
    e.pianoRollNotes[0].publish(heldPattern(60));
    e.pianoRollNotes[1].publish(heldPattern(60));
    std::array<float, 256> l{}, r{};
    auto render = [&](int blocks) {
        std::array<double, 3> energy{};
        for (int b = 0; b < blocks; ++b) {
            float* out[]{l.data(), r.data()};
            const auto allocationsBefore = allocationCount;
            e.audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 256, {});
            require(allocationCount == allocationsBefore, "independent mixer callback must not allocate");
            energy = {};
            for (std::size_t i = 0; i < l.size(); ++i) {
                require(std::isfinite(l[i]) && std::isfinite(r[i]), "mixer samples finite");
                energy[0] += l[i]*l[i]; energy[1] += r[i]*r[i];
                energy[2] += (l[i]-r[i])*(l[i]-r[i]);
            }
        }
        return energy;
    };
    auto energy = render(60);
    require(energy[0] > 0.001 && energy[1] > 0.001 && energy[2] > 0.001,
        "same-pitch tracks render independent preset waveforms to opposite channels");
    require(e.tracks[0].peak.load() > 0 && e.tracks[1].peak.load() > 0,
        "meters publish each track's output peak");
    e.tracks[0].mute.store(true);
    energy = render(60);
    require(energy[0] == 0 && energy[1] > 0.001, "muting left track preserves right track");
    e.tracks[0].mute.store(false); e.tracks[0].solo.store(true);
    energy = render(60);
    require(energy[0] > 0.001 && energy[1] == 0, "solo isolates track after gain ramp");
    e.tracks[1].solo.store(true);
    energy = render(60);
    require(energy[0] > 0.001 && energy[1] > 0.001, "multiple solos combine");
    e.tracks[0].gain.store(0);
    energy = render(60);
    require(energy[0] == 0 && energy[1] > 0.001, "zero gain silences only its track");
    e.tracks[0].gain.store(1);
    alien::PianoRollPattern empty;
    e.pianoRollNotes[0].publish(empty);
    energy = render(60);
    require(energy[0] == 0 && energy[1] > 0.001, "deleting equal-pitch note cannot release another track");
    alien::SessionAudioClip audio;
    audio.sampleRate = 48000; audio.channels = 1; audio.frames = 48000;
    audio.left.assign(audio.frames, 0.5f);
    audio.buildWaveform();
    alien::SessionClipLaunch launch;
    launch.clipIndex = 1; launch.audio = &audio;
    e.launchQuantizationSteps.store(4);
    e.pianoRollLaunches[0].publish(launch);
    e.tracks[0].gain.store(0.5f);
    render(100); // Cross a beat boundary and settle the ramp.
    require(std::abs(l.back() - 0.5f * 0.5f * ToneEngine::audioClipLevel) < 1.0e-5f,
        "imported audio receives the same track gain and stereo balance");
    e.tracks[0].mute.store(true);
    energy = render(60);
    require(energy[0] == 0 && energy[1] > 0.001,
        "audio-track mute preserves the independent MIDI track");
    e.playing.store(false);
    energy = render(1);
    require(energy[0] == 0 && energy[1] == 0, "stop clears every independent synth");
    e.audioDeviceStopped(); e.prepare(44100);
    energy = render(1);
    require(energy[0] == 0 && energy[1] == 0, "device restart cannot resurrect notes");
}

// ROADMAP 6.2: a pad's output on another track, and its sends to the returns, through the real device callback.
static void drumPadRoutingTests() {
    alien::SessionAudioClip sample;
    sample.sampleRate = 48000; sample.channels = 1; sample.frames = 48000;
    sample.left.assign(sample.frames, 0.25f); sample.buildWaveform();
    const auto setPad = [](ToneEngine& e, const alien::DrumPadSettings& s) { e.drumKits[0].pads[0].store(s); };
    {   // the pad plays on track 2 instead of track 1
        OfflineEngine offline; auto& e = offline.engine;
        e.tracks[0].instrument.store(1); e.drumKits[0].samples[0].store(&sample);
        alien::DrumPadSettings s; s.output = 2; setPad(e, s);
        e.drumAuditions[0].push(36, 1); offline.render(256);
        require(e.tracks[0].peak.load() == 0.0f && e.tracks[1].peak.load() > 0.0f, "a pad with an output of its own plays on that track");
        e.notes.panic.store(true); offline.render(256);
        s.output = 0; setPad(e, s); e.drumAuditions[0].push(36, 1); offline.render(256);
        require(e.tracks[0].peak.load() > 0.0f && e.tracks[1].peak.load() == 0.0f, "and back on its own with the output cleared");
    }
    {   // an output on a track past the project's tracks keeps the pad on its own
        OfflineEngine offline; auto& e = offline.engine;
        e.activeTracks.store(1);
        e.tracks[0].instrument.store(1); e.drumKits[0].samples[0].store(&sample);
        alien::DrumPadSettings s; s.output = 5; setPad(e, s);
        e.drumAuditions[0].push(36, 1); offline.render(256);
        require(e.tracks[0].peak.load() > 0.0f, "a pad routed to a track that is not there is not lost");
    }
    {   // sends: the pad stays on its track and also feeds return A, ahead of the fader, silenced by the track's mute
        OfflineEngine offline; auto& e = offline.engine;
        e.tracks[0].instrument.store(1); e.drumKits[0].samples[0].store(&sample);
        e.returns[0].active.store(true);
        alien::DrumPadSettings s; s.send[0] = 1.0f; setPad(e, s);
        e.tracks[0].gain.store(0.0f); offline.render(12000);   // let the fader settle at zero
        e.drumAuditions[0].push(36, 1); offline.render(256);
        require(e.tracks[0].peak.load() == 0.0f, "a track with its fader down is silent");
        require(e.returns[0].peak.load() > 0.0f, "a pad send reaches the return ahead of the track's fader");
        e.notes.panic.store(true); offline.render(256);
        e.tracks[0].mute.store(true);
        e.drumAuditions[0].push(36, 1); offline.render(256);
        require(e.returns[0].peak.load() == 0.0f, "a muted track's pad sends are silent");
        e.tracks[0].mute.store(false); e.notes.panic.store(true); offline.render(256);
        e.returns[0].active.store(false);
        e.drumAuditions[0].push(36, 1); offline.render(256);
        require(e.returns[0].peak.load() == 0.0f, "a send to a return that does not exist goes nowhere");
    }
}
static void drumPadInsertRoutingTests() {
    auto offline = std::make_unique<OfflineEngine>();
    auto& e = offline->engine;
    alien::SessionAudioClip sample;
    sample.sampleRate = 48000; sample.channels = 1; sample.frames = 1024;
    sample.left.assign(sample.frames, 0.25f); sample.buildWaveform();
    e.tracks[0].instrument.store(1);
    e.returns[0].active.store(true);
    e.drumKits[0].samples[127].store(&sample);
    alien::DrumPadSettings pad;
    pad.output = 2;
    pad.send[0] = 0.5f;
    e.drumKits[0].pads[127].store(pad);
    e.drumAuditions[0].push(alien::drumNoteForPad(127), 1);
    offline->render(1024);
    const auto dryOutput = e.tracks[1].peak.load();
    const auto dryReturn = e.returns[0].peak.load();
    require(dryOutput > 0.0f && dryReturn > 0.0f, "pad 128 reaches the destination track and return");
    e.notes.panic.store(true);
    offline->render(256);
    pad.inserts[0] = {alien::DrumPadEffect::saturation, 100};
    const auto before = allocationCount;
    e.drumKits[0].pads[127].store(pad);
    e.drumAuditions[0].push(alien::drumNoteForPad(127), 1);
    offline->render(256);
    require(e.tracks[0].peak.load() == 0.0f && e.tracks[1].peak.load() > 2.0f * dryOutput
        && e.returns[0].peak.load() > 2.0f * dryReturn && allocationCount == before,
        "the real callback sends effected audio to the destination and return without allocating");
}

static void drumTrackIntegrationTests() {
    alien::SessionAudioClip sample;
    sample.sampleRate = 48000; sample.channels = 1; sample.frames = 48000;
    sample.left.assign(sample.frames, 0.25f); sample.buildWaveform();
    OfflineEngine offline;
    auto& e = offline.engine;
    e.tracks[0].instrument.store(1);
    e.drumKits[0].samples[0].store(&sample);
    e.patternMode.store(1); e.playing.store(true);
    e.pianoRollNotes[0].publish(heldPattern(36));
    require(offline.render(512) > 0, "piano-roll drum note renders a sample");
    e.playing.store(false);
    require(offline.render(512) == 0, "transport stop cuts sample tails");
    e.drumAuditions[0].push(36, 1);
    require(offline.render(512) > 0, "pad audition works with transport stopped");
    e.drumAuditions[0].push(36, 0);
    require(offline.render(512) > 0, "one-shot pad audition plays out after release");
    e.notes.panic.store(true);
    require(offline.render(512) == 0, "panic cuts audition");
    alien::DrumPadSettings gate;
    gate.gate = true;
    e.drumKits[0].pads[0].store(gate);
    e.drumAuditions[0].push(36, 1);
    require(offline.render(512) > 0 && offline.render(512) > 0, "gate audition sounds while held");
    e.drumAuditions[0].push(37, 0);
    require(offline.render(512) > 0, "unrelated release does not cut a held gate");
    e.drumAuditions[0].push(36, 0);
    offline.render(512);
    require(offline.render(512) == 0, "gate audition release ends its note");
    e.drumKits[0].pads[0].store(alien::DrumPadSettings{});
    e.liveDrumTrack.store(0); offline.render(256);
    const auto token = e.midi.beginSession(); offline.render(256);
    e.midi.push(token, 0x90, 36, 100);
    require(offline.render(512) > 0, "hardware MIDI route plays drum pad");
    e.midi.push(token, 0x80, 36, 0);
    require(offline.render(512) > 0, "one-shot drum is not truncated by note-off");
    e.midi.requestReset(); require(offline.render(512) == 0, "MIDI reset stops released drum tails");
    e.midi.push(token, 0x90, 36, 100); offline.render(256);
    e.liveDrumTrack.store(-1);
    require(offline.render(512) == 0, "changing MIDI route stops previous drum");
    e.midi.push(token, 0x90, 60, 100); require(offline.render(512) > 0, "live synth route still works");
    e.liveDrumTrack.store(0); require(offline.render(512) == 0, "changing from synth to kit clears old MIDI synth");
    e.liveDrumTrack.store(1); offline.render(512);
    e.notes.push(60,1);
    require(offline.render(512)>0,"typing piano plays selected Session synth");
    e.notes.push(60,0); offline.render(48000);
    require(offline.render(512)==0,"selected Session synth releases typing note");
    e.midi.push(token,0x90,60,100);
    require(offline.render(512)>0,"hardware MIDI plays selected Session synth");
    e.liveDrumTrack.store(-1); offline.render(48000);
    require(offline.render(512)==0,"changing live route releases Session synth");
    e.drumAuditions[0].push(36, 1); offline.render(256);
    e.drumKits[0].samples[0].store(nullptr);
    require(offline.render(512) == 0, "clearing a pad stops retained sample playback");
}

static void hardwareDrumPadGateTests() {
    auto offline = std::make_unique<OfflineEngine>();
    auto& e = offline->engine;
    alien::SessionAudioClip sample;
    sample.sampleRate = 48000; sample.channels = 1; sample.frames = 48000;
    sample.left.assign(sample.frames, 0.25f); sample.buildWaveform();
    auto& track = e.tracks[0];
    track.instrument.store(1);
    e.liveDrumTrack.store(0);
    for (int pad = 0; pad < 8; ++pad) {
        e.drumKits[0].samples[pad].store(&sample);
        alien::DrumPadSettings gate;
        gate.gate = true;
        e.drumKits[0].pads[pad].store(gate);
    }
    offline->render(256);
    const auto akai = e.midi.beginSession(3);
    offline->render(256);
    e.midi.push(akai, 0x99, 36, 100);
    require(offline->render(512) > 0 && offline->render(512) > 0, "MPK pad holds through the Drum Sampler MIDI input route");
    e.midi.push(akai, 0x89, 36, 0);
    offline->render(512);
    require(offline->render(512) == 0, "MPK note-off releases the Drum Sampler MIDI input route");

    track.monitor.store(static_cast<int>(alien::InputMonitor::always));
    track.midiInputSource.store(3);
    track.midiInputChannel.store(10);
    e.midi.push(akai, 0x98, 36, 100);
    require(offline->render(512) == 0, "channel 9 must not trigger a track set to MIDI channel 10");
    e.midi.push(akai, 0x88, 36, 0);
    offline->render(256);
    for (int pad = 0; pad < 8; ++pad) {
        const int note = alien::drumNoteForPad(pad);
        e.midi.push(akai, 0x99, note, 100);
        require(offline->render(512) > 0 && offline->render(512) > 0, "MPK channel 10 pad plays while held");
        e.midi.push(akai, 0x99, note, 0);
        offline->render(512);
        require(offline->render(512) == 0, "velocity-zero MIDI release ends held pad");
    }
    e.midi.push(akai, 0x99, 36, 100);
    require(offline->render(512) > 0, "held pad sounds before device reset");
    e.midi.requestReset();
    require(offline->render(512) == 0, "MIDI reset immediately stops pads on non-primary device slots");
}

static void hardwareMpd218GateTests() {
    auto offline = std::make_unique<OfflineEngine>();
    auto& e = offline->engine;
    alien::SessionAudioClip sample;
    sample.sampleRate = 48000; sample.channels = 1; sample.frames = 48000;
    sample.left.assign(sample.frames, 0.25f); sample.buildWaveform();
    auto& track = e.tracks[0];
    track.instrument.store(1);
    track.monitor.store(static_cast<int>(alien::InputMonitor::always));
    track.midiInputChannel.store(10);
    track.midiInputSource.store(2);
    alien::DrumPadSettings gate;
    gate.gate = true;
    alien::MidiControllerProfile profile;
    profile.select(alien::MidiControllerFamily::automatic, "Akai MPD218");
    alien::MidiPadBank bank;
    bank.setCount(16);
    bank.setMode(alien::MidiPadBank::Mode::drums);
    alien::MidiPadBank::HeldNotes held;
    const auto mpd = e.midi.beginSession(2);
    for (int pad = 0; pad < alien::MidiControllerProfile::mpdPadCount; ++pad) {
        e.drumKits[0].samples[pad].store(&sample);
        e.drumKits[0].pads[pad].store(gate);
    }
    offline->render(256);
    for (int pad = 0; pad < alien::MidiControllerProfile::mpdPadCount; ++pad) {
        const int note = 36 + pad;
        const auto press = held.route(bank, 9, note, true, 110, true, profile.translate(0x99, note, 110));
        require(press.pitch == alien::drumNoteForPad(pad), "MPD bank A, B and C map to distinct kit pads");
        e.midi.push(mpd, 0x99, press.pitch, 110);
        require(offline->render(512) > 0 && offline->render(512) > 0, "each MPD218 pad sounds while held");
        const auto release = held.route(bank, 9, note, false, 0, true, profile.translate(0x89, note, 0));
        e.midi.push(mpd, 0x89, release.pitch, 0);
        offline->render(512);
        require(offline->render(512) == 0, "each of the 48 MPD218 pads releases its gate");
    }
}

static void arrangementCaptureRealtimeTests() {
    auto engine=std::make_unique<ToneEngine>();engine->prepare(48000);
    auto song=std::make_unique<alien::ArrangementPlayback>();song->timeline.setLengthBars(1);
    require(song->timeline.placeBars(0,0,0,1),"place the region");song->clips[0][0].pattern=heldPattern();
    engine->arrangementMailbox.publish(*song);engine->patternMode.store(2);engine->playing.store(true);
    alien::AudioCapture take(48000,2,1);engine->capture.store(&take);
    std::array<float,256> l{},r{},in{};in.fill(0.3f);float* outputs[]{l.data(),r.data()};const float* inputs[]{in.data(),in.data()};
    const auto before=allocationCount;
    for(int b=0;b<400;++b)engine->audioDeviceIOCallbackWithContext(inputs,2,outputs,2,256,{});
    require(before==allocationCount,"arrangement plus capture callback must not allocate");
    require(take.done.load() && take.frames.load()==48000 && !engine->playing.load(),"capture capacity and arrangement stop independently");
    engine->capture.store(nullptr);
}

// Two one-bar regions on track 0: scene 0 (note 60) then scene 1 (silent unless sceneOneNote >= 0).
static std::shared_ptr<alien::ArrangementPlayback> twoRegionSong(int lengthBars, int sceneOneNote) {
    auto song = std::make_shared<alien::ArrangementPlayback>();
    song->timeline.setLengthBars(lengthBars);
    require(song->timeline.placeBars(0, 0, 0, 1) && song->timeline.placeBars(0, 1, 1, 1), "test song regions");
    song->clips[0][0].pattern = heldPattern(60);
    if (sceneOneNote >= 0) song->clips[1][0].pattern = heldPattern(sceneOneNote);
    return song;
}

// Publishing a song snapshot (a note, mixer or tempo edit elsewhere in the
// project, or an edit to the timeline itself) must not restart the song: it keeps
// playing from where it is. Snapshot hand-over must not allocate.
static void arrangementRepublishTests() {
    auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000);
    engine->arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(twoRegionSong(4, -1)));
    engine->patternMode.store(2); engine->playing.store(true);
    std::array<float, 256> l{}, r{}; float* outputs[]{l.data(), r.data()};
    long frame = 0; std::array<double, 4> energy{};
    auto render = [&] {
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 256, {});
        for (int i = 0; i < 256; ++i) {
            const auto bar = static_cast<std::size_t>((frame + i) / 96000);
            if (bar < energy.size()) energy[bar] += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
        }
        frame += 256;
    };
    for (int guard = 0; engine->timelinePosition.load() < 1920 && guard < 1000; ++guard) render();
    require(engine->timelinePosition.load() >= 1920, "the timeline playhead advances while the song plays");
    require(energy[0] > 1 && engine->playing.load(), "first region sounds");

    // Same timeline, different clip contents: playback continues without a jump.
    engine->arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(twoRegionSong(4, 67)));
    const auto before = allocationCount;
    render();
    require(before == allocationCount, "taking a new song snapshot must not allocate");
    std::int64_t last = engine->timelinePosition.load();
    require(last > 1920, "republishing an unchanged timeline keeps the playhead moving");
    while (frame < 96000 * 2 - 256 && engine->playing.load()) {
        render();
        const auto now = engine->timelinePosition.load();
        require(now >= last, "playhead never jumps back after a same-layout republish");
        last = now;
    }
    require(engine->playing.load(), "song still playing after same-layout republish");
    while (frame < 96000 * 2 - 256) render();
    require(energy[1] > 1, "edited clip is heard when its region starts");

    // An edit to the timeline does not restart the song either: playing carries on from the same place.
    const auto beforeEdit = engine->timelinePosition.load();
    engine->arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(twoRegionSong(3, 67)));
    render();
    const auto afterEdit = engine->timelinePosition.load();
    require(engine->playing.load() && afterEdit > beforeEdit, "a changed timeline keeps playing from the same place");
}

// The final stage: master volume, the output meter and the soft clipper that
// replaced hard clipping.
static void masterStageTests() {
    require(alien::softLimit(0.0f) == 0.0f && alien::softLimit(0.8f) == 0.8f && alien::softLimit(-0.8f) == -0.8f,
        "soft limiter leaves the range up to -2 dBFS untouched");
    for (float x = -0.8f; x <= 0.8f; x += 0.01f)
        require(alien::softLimit(x) == x, "soft limiter is exact below the knee");
    float previous = alien::softLimit(0.8f);
    for (float x = 0.81f; x < 50.0f; x += 0.01f) {
        const float y = alien::softLimit(x);
        require(y >= previous && y <= 1.0f && y >= 0.8f, "soft limiter rises monotonically and never exceeds full scale");
        require(alien::softLimit(-x) == -y, "soft limiter is symmetric");
        previous = y;
    }
    require(alien::softLimit(1.0f) < 0.99f && alien::softLimit(1.0f) > 0.9f, "a full-scale peak is bent, not chopped");
    require(alien::softLimit(1.0e9f) <= 1.0f, "enormous input stays bounded");
    require(std::abs((alien::softLimit(0.801f) - alien::softLimit(0.8f)) / 0.001f - 1.0f) < 0.02f,
        "the knee is smooth: slope is 1 where the curve starts");

    alien::SessionAudioClip sample;
    sample.sampleRate = 48000; sample.channels = 1; sample.frames = 48000 * 4;
    sample.left.assign(sample.frames, 0.95f); sample.buildWaveform(); // loud enough that +12 dB master drives the mix past full scale
    OfflineEngine offline;
    auto& e = offline.engine;
    e.tracks[0].instrument.store(1);
    e.drumKits[0].samples[0].store(&sample);
    e.patternMode.store(1); e.playing.store(true);
    e.pianoRollNotes[0].publish(heldPattern(36));
    offline.render(4800);
    auto settledLevel = [&](float masterGain) {
        e.masterControls.gain.store(masterGain);
        offline.render(4800); // several ramp time constants
        offline.render(256);
        return offline.left.back();
    };
    const float unity = settledLevel(1.0f);
    require(unity > 0.001f && unity < 0.7f, "test sample plays below the knee at unity master volume");
    require(std::abs(settledLevel(2.0f) - 2.0f * unity) < 1.0e-4f, "master volume scales the mix linearly");
    require(std::abs(settledLevel(0.5f) - 0.5f * unity) < 1.0e-4f, "master volume can also lower the mix");
    require(settledLevel(0.0f) == 0.0f, "zero master volume silences the output exactly");
    require(std::abs(settledLevel(1.0f) - unity) < 1.0e-5f, "returning to unity restores the level");

    // Overdriven: output stays within full scale while the meter reports the real level.
    e.tracks[0].gain.store(2.0f);
    e.masterControls.gain.store(alien::maxMasterGain);
    offline.render(9600);
    require(e.masterControls.peak.load() > 1.0f, "master meter reads above 0 dBFS when the soft clipper is working");
    float worst = 0.0f;
    for (int block = 0; block < 20; ++block) { offline.render(256); for (float v : offline.left) worst = std::max(worst, std::abs(v)); }
    require(worst <= 1.0f && worst > 0.8f, "an overdriven mix is bent under full scale rather than chopped");
    // The steady signal is constant, so the output must be exactly the soft-limited value of the
    // level the meter reports (a hard clamp would give 1.0 here instead).
    const float metered = e.masterControls.peak.load();
    require(std::abs(worst - alien::softLimit(metered)) < 1.0e-4f && worst < 1.0f,
        "the output stage is the soft limiter applied to the metered level");

    // Master volume and the clip level never allocate in the callback.
    const auto before = allocationCount;
    e.masterControls.gain.store(0.7f);
    offline.render(2048);
    require(before == allocationCount, "the master stage must not allocate");
    require(alien::validMasterGain(0.0f) && alien::validMasterGain(alien::maxMasterGain)
        && !alien::validMasterGain(-0.1f) && !alien::validMasterGain(alien::maxMasterGain * 1.01f)
        && !alien::validMasterGain(std::numeric_limits<float>::quiet_NaN()), "master volume validity range");
}

// Live input on armed and monitoring tracks: which channels a track hears, when it plays them, and its meter.
static void inputMonitoringTests() {
    auto engine = std::make_unique<ToneEngine>();
    auto& e = *engine;
    e.prepare(48000);
    constexpr int frames = 256;
    std::array<float, frames> in0{}, in1{}, in2{}, l{}, r{};
    in0.fill(0.25f); in1.fill(-0.125f); in2.fill(0.5f);
    const float* inputs[]{in0.data(), in1.data(), in2.data()};
    // Renders a few blocks with `count` enabled inputs (none: the offline case) and reports the last block.
    auto render = [&](int count) {
        for (int b = 0; b < 4; ++b) {
            float* out[]{l.data(), r.data()};
            const auto before = allocationCount;
            e.audioDeviceIOCallbackWithContext(count > 0 ? inputs : nullptr, count, out, 2, frames, {});
            require(allocationCount == before, "input monitoring must not allocate");
        }
    };
    auto same = [](float a, float b) { return std::abs(a - b) < 1.0e-5f; };
    auto& track = e.tracks[0];
    render(3);
    require(l.back() == 0.0f && r.back() == 0.0f && track.inputPeak.load() == 0.0f, "a track that is neither armed nor monitoring ignores its input");
    track.armed.store(true);
    render(3);
    require(same(l.back(), 0.25f) && same(r.back(), 0.25f), "an armed track monitors its mono input on both sides (automatic monitoring)");
    require(same(track.inputPeak.exchange(0.0f), 0.25f), "and meters it");
    track.monitor.store(static_cast<int>(alien::InputMonitor::off));
    render(3);
    require(l.back() == 0.0f && r.back() == 0.0f, "with monitoring off it is not heard");
    require(same(track.inputPeak.exchange(0.0f), 0.25f), "but an armed track still meters its input");
    track.armed.store(false); track.monitor.store(static_cast<int>(alien::InputMonitor::always));
    render(3);
    require(same(l.back(), 0.25f), "monitoring In plays the input without arming");
    track.input.store(1); track.stereoInput.store(true);
    render(3);
    require(same(l.back(), -0.125f) && same(r.back(), 0.5f), "a stereo input takes its channel and the next one");
    track.input.store(2);
    render(3);
    require(same(l.back(), 0.5f) && r.back() == 0.0f, "a stereo pair whose second channel is not enabled plays only the first");
    track.input.store(5); track.stereoInput.store(false);
    render(3);
    require(l.back() == 0.0f && r.back() == 0.0f, "an input the device has not enabled is silent");
    track.input.store(0);
    render(0);
    require(l.back() == 0.0f && r.back() == 0.0f, "with no inputs (an offline render) nothing is added");
    track.mute.store(true);
    render(3); render(3);
    require(std::abs(l.back()) < 1.0e-4f, "monitored input goes through the track's fader and mute");
    track.mute.store(false);
    e.tracks[1].monitor.store(static_cast<int>(alien::InputMonitor::always));
    for (int settle = 0; settle < 8; ++settle) render(3);   // the unmuted fader ramps back up over a few milliseconds
    require(same(l.back(), 0.5f), "two tracks on one input both play it");
    alien::TrackSettings settings;
    require(settings.valid() && !settings.monitoring(), "by default a track is valid, not armed and not monitoring");
    settings.armed = true;
    require(settings.monitoring(), "automatic monitoring follows arming");
    settings.input = alien::maxTrackInputs - 1; settings.stereoInput = true;
    require(!settings.valid(), "a stereo pair cannot start on the last input");
    settings.stereoInput = false; settings.monitor = 3;
    require(!settings.valid(), "only three monitoring modes exist");
}

static void factoryPresetPreviewTests() {
    auto rig = std::make_unique<OfflineEngine>();
    require(!rig->engine.factoryPresetPreview.request(-1) && !rig->engine.factoryPresetPreview.request(alien::presetCount), "preview refuses invalid preset indices");
    rig->engine.preset.store(4); rig->engine.tracks[0].preset.store(2);
    for (int preset = 0; preset < alien::presetCount; ++preset) {
        require(rig->engine.factoryPresetPreview.request(preset), "request existing factory sound");
        const auto before = allocationCount;
        const auto energy = rig->render(12000);
        require(energy > 1e-8 && allocationCount == before, "every factory preview is audible, finite and allocation-free through the real callback");
        require(rig->engine.plugins->master.getMagnitude(0, 0, 128) == 0, "audition never enters the project master/stem buffer");
        require(rig->engine.preset.load() == 4 && rig->engine.tracks[0].preset.load() == 2 && !rig->engine.playing.load(), "audition preserves project preset, track sound and transport");
    }
    rig->render(144000); require(rig->render(1024) == 0, "preview ends without a mouse-up or note-off event");
    rig->engine.factoryPresetPreview.request(8); rig->render(1000);
    rig->engine.factoryPresetPreview.stop(); require(rig->render(1024) == 0, "preview Stop silences only its own voice");
    rig->engine.factoryPresetPreview.request(5); rig->engine.notes.panic.store(true);
    require(rig->render(1024) == 0, "panic cancels a pending preview");
    rig->engine.factoryPresetPreview.request(0); rig->render(1000); rig->engine.prepare(48000);
    require(rig->render(1024) == 0, "device reprepare clears preview state");
    auto baseline = std::make_unique<OfflineEngine>();
    rig->engine.preset.store(0); rig->engine.notes.push(64, .5f); baseline->engine.notes.push(64, .5f);
    rig->engine.factoryPresetPreview.request(7);
    rig->render(4096); baseline->render(4096);
    rig->engine.factoryPresetPreview.stop();
    require(rig->render(256) == baseline->render(256) && rig->left == baseline->left,
        "stopping preview preserves independent held live notes sample-for-sample");
    rig->engine.notes.panic.store(true); rig->render(256);
    rig->engine.masterControls.gain.store(0); rig->render(48000);
    rig->engine.factoryPresetPreview.request(8);
    require(rig->render(4096) == 0, "preview respects master silence");
    // Sample scheduling is independent of callback block size.
    alien::FactoryPresetPreview a, b; a.prepare(48000); b.prepare(48000); a.request(5); b.request(5);
    std::array<float, 256> reference{};
    for (int block = 0; block < 460; ++block) {
        a.beginBlock(); for (auto& value : reference) value = a.nextSample();
        for (int group = 0; group < 4; ++group) {
            b.beginBlock(); for (int i = 0; i < 64; ++i) require(reference[static_cast<std::size_t>(group * 64 + i)] == b.nextSample(), "preview timing and release are block-size independent");
        }
    }
    std::cout << "PASS: isolated factory previews, bounded release, stop/panic/device lifecycle and callback safety\n";
}

static void directTrackOutputTests() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    engine->patternMode.store(1);
    engine->playing.store(true);
    engine->pianoRollNotes[0].publish(heldPattern(60));
    engine->tracks[0].output.store(-2); // Physical outputs 3/4.
    std::array<std::array<float, 512>, 4> audio{};
    float* outputs[]{audio[0].data(), audio[1].data(), audio[2].data(), audio[3].data()};
    const auto render = [&](int channels) {
        const auto before = allocationCount;
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, channels, 512, {});
        require(allocationCount == before, "direct hardware routing does not allocate");
    };
    const auto audible = [&](int channel) {
        for (const auto value : audio[static_cast<std::size_t>(channel)]) if (std::abs(value) > 1.0e-6f) return true;
        return false;
    };
    engine->cueOutput.activeChannels.store(0b1111);
    render(4);
    require(!audible(0) && !audible(1) && audible(2) && audible(3), "direct output sends the playing track to the selected pair only");
    engine->cueOutput.activeChannels.store(0b0111);
    render(4);
    require(!audible(0) && !audible(1) && !audible(2) && !audible(3), "a live missing pair silences the direct output");
    engine->cueOutput.activeChannels.store(0);
    render(2);
    require(audible(0) && audible(1), "offline stereo render folds direct tracks into Main");
    engine->tracks[0].mute.store(true);
    for (int block = 0; block < 8; ++block) render(2);
    require(!audible(0) && !audible(1), "offline fallback still respects track mute");
}

static void talkbackTests() {
    // Prefs round-trip (machine-local dim + optional MIDI bind).
    {
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("alien-talkback-prefs-" + juce::String(juce::Random::getSystemRandom().nextInt()));
        dir.createDirectory();
        const auto path = dir.getChildFile("Talkback.json");
        alien::prefs::Talkback prefs;
        prefs.dimDb = -24.0f;
        prefs.midiChannel = 2;
        prefs.midiControl = 64;
        prefs.midiSource = 0;
        require(alien::prefs::saveTalkback(prefs, path), "talkback prefs save");
        bool ok = false;
        const auto loaded = alien::prefs::loadTalkback(path, &ok);
        require(ok && std::abs(loaded.dimDb - (-24.0f)) < 0.01f, "talkback dim round-trips");
        require(loaded.midiChannel == 2 && loaded.midiControl == 64 && loaded.midiSource == 0, "talkback MIDI bind round-trips");
        path.deleteFile();
        dir.deleteRecursively();
    }

    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    constexpr int frames = 256;
    std::array<std::array<float, frames>, 4> audio{};
    std::array<float, frames> micL{}, micR{}, silence{};
    for (int i = 0; i < frames; ++i) {
        micL[static_cast<std::size_t>(i)] = 0.5f;
        micR[static_cast<std::size_t>(i)] = -0.25f;
    }
    float* outputs[]{audio[0].data(), audio[1].data(), audio[2].data(), audio[3].data()};
    const float* liveIn[]{micL.data(), micR.data()};
    const float* quietIn[]{silence.data(), silence.data()};
    const auto clear = [&] {
        for (auto& channel : audio) channel.fill(0.0f);
    };
    const auto energy = [](const std::array<float, frames>& channel) {
        double sum = 0.0;
        for (float sample : channel) sum += static_cast<double>(sample) * sample;
        return sum;
    };
    const auto render = [&](const float* const* in, int inCount, int channels = 4) {
        const auto before = allocationCount;
        engine->audioDeviceIOCallbackWithContext(in, inCount, outputs, channels, frames, {});
        require(allocationCount == before, "talkback path never allocates on the callback");
    };

    require(!engine->talkback.setEngaged(true, 0), "talkback refuses engage with no input device");
    require(!engine->talkback.engaged.load(), "talkback stays off when refused");
    require(engine->talkback.refusedNoInput.load(), "talkback records the no-input refusal");

    engine->talkback.setDimDb(-20.0f);
    require(std::abs(engine->talkback.dimGain.load() - std::pow(10.0f, -20.0f / 20.0f)) < 1.0e-5f,
            "talkback dim dB converts to linear gain");

    // Cue on Main + factory preview: dim the monitor while held (silent mic so dim is measurable).
    require(engine->factoryPresetPreview.request(0), "queue preview for talkback dim");
    engine->cueOutput.activeChannels.store(0b1111);
    engine->cueOutput.target.store(alien::cueOnMain);
    clear();
    render(quietIn, 2);
    const double mainBefore = energy(audio[0]) + energy(audio[1]);
    require(mainBefore > 1.0e-6, "preview is audible on Main before talkback");

    require(engine->talkback.setEngaged(true, 2), "talkback engages with stereo input");
    clear();
    render(quietIn, 2);
    const double mainDimmed = energy(audio[0]) + energy(audio[1]);
    require(mainDimmed < mainBefore * 0.05, "talkback dims Main while held");

    clear();
    render(liveIn, 2);
    require(std::abs(audio[0][0]) > 0.4f, "talkback on Main cue injects mic onto Main");

    require(engine->talkback.setEngaged(false, 2), "talkback releases");
    clear();
    render(quietIn, 2);
    const double mainAfter = energy(audio[0]) + energy(audio[1]);
    require(mainAfter > mainDimmed * 10.0, "releasing talkback restores Main level");

    // Private Cue: mic goes to the cue pair; Main stays free of the mic.
    engine->factoryPresetPreview.stop();
    require(engine->factoryPresetPreview.request(0), "queue preview for private cue talkback");
    engine->cueOutput.target.store(2);
    require(engine->talkback.setEngaged(true, 2), "talkback engages for private Cue");
    clear();
    render(liveIn, 2);
    require(std::abs(audio[2][0]) > 0.4f && std::abs(audio[3][0]) > 0.2f, "talkback routes mic into Cue pair");
    require(std::abs(audio[0][0]) < 0.05f && std::abs(audio[1][0]) < 0.05f, "private-cue talkback does not spill mic onto Main");
    require(engine->talkback.setEngaged(false, 2), "release after private cue talkback");

    // MIDI CC bind (machine-local): press engages, release clears.
    engine->talkback.midiChannel.store(0);
    engine->talkback.midiControl.store(16);
    engine->talkback.midiSource.store(0);
    engine->talkback.processMidi(0, 16, 127, false, false, 2);
    require(engine->talkback.engaged.load(), "MIDI CC press engages talkback");
    engine->talkback.processMidi(0, 16, 0, false, false, 2);
    require(!engine->talkback.engaged.load(), "MIDI CC release clears talkback");
    engine->talkback.processMidi(0, 16, 127, false, false, 0);
    require(!engine->talkback.engaged.load() && engine->talkback.refusedNoInput.load(),
            "MIDI engage refuses without input");
}

static void cueOutputTests() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    constexpr int frames = 512;
    std::array<std::array<float, frames>, 5> audio{};
    float* outputs[]{audio[0].data(), audio[1].data(), audio[2].data(), audio[3].data(), audio[4].data()};
    const auto render = [&](int channels = 5) {
        const auto before = allocationCount;
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, channels, frames, {});
        require(allocationCount == before, "Cue routing never allocates on the callback");
    };
    const auto audible = [&](int channel) {
        for (const auto sample : audio[static_cast<std::size_t>(channel)]) if (std::abs(sample) > 1.0e-6f) return true;
        return false;
    };
    // Physical 1, 3, 5, 6 and 7 are packed into five callback channels.
    engine->cueOutput.activeChannels.store(0b1110101);
    engine->cueOutput.target.store(4);
    require(engine->factoryPresetPreview.request(0), "queue a factory preview");
    render();
    require(!audible(0) && !audible(1) && audible(2) && audible(3) && !audible(4),
        "physical Cue pair 5/6 is isolated and resolves through gaps in the active channel mask");

    outputs[3] = nullptr;
    render();
    require(!audible(0) && !audible(1) && !audible(2), "a missing Cue buffer mutes the whole pair");
    outputs[3] = audio[3].data();
    engine->cueOutput.activeChannels.store(0b110101);
    render();
    require(audible(2) && audible(3), "a complete pair stays available after unrelated output changes");
    engine->cueOutput.activeChannels.store(0b010101);
    render();
    require(!audible(0) && !audible(1) && !audible(2) && !audible(3), "disconnected Cue never spills to Main");

    engine->cueOutput.activeChannels.store(0b1111);
    engine->cueOutput.target.store(2);
    engine->factoryPresetPreview.stop();
    render(4);
    engine->patternMode.store(1);
    engine->recording.metronome.store(true);
    engine->playing.store(true);
    render(4);
    require(!audible(0) && !audible(1) && audible(2) && audible(3), "metronome can play privately on Outputs 3/4");
}

static void surroundMonitorTests() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    constexpr int frames = 256;
    std::array<std::array<float, frames>, 6> audio{};
    float* outputs[]{audio[0].data(), audio[1].data(), audio[2].data(), audio[3].data(),
                     audio[4].data(), audio[5].data()};
    const auto render = [&](int channels) {
        const auto before = allocationCount;
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, channels, frames, {});
        require(allocationCount == before, "surround monitor path does not allocate");
    };
    const auto audible = [&](int channel) {
        for (const auto sample : audio[static_cast<std::size_t>(channel)]) if (std::abs(sample) > 1.0e-6f) return true;
        return false;
    };
    const auto clear = [&] {
        for (auto& channel : audio) channel.fill(0.0f);
    };

    require(engine->factoryPresetPreview.request(0), "queue a factory preview for the monitor");
    engine->surroundMonitor.set(alien::channel_layout::Id::fivePointOne);
    engine->cueOutput.activeChannels.store(0b111111);
    clear();
    render(6);
    require(audible(0) && audible(1), "5.1 monitor keeps the stereo mix on front L/R");
    require(!audible(2) && !audible(3) && !audible(4) && !audible(5),
            "C/LFE/Ls/Rs stay silent until multichannel buses exist");

    engine->surroundMonitor.set(alien::channel_layout::Id::mono);
    engine->cueOutput.activeChannels.store(0b1);
    clear();
    render(1);
    require(audible(0), "mono monitor folds the mix onto channel 1");

    engine->surroundMonitor.set(alien::channel_layout::Id::stereo);
    engine->cueOutput.activeChannels.store(0);
    clear();
    render(2);
    require(audible(0) && audible(1), "offline stereo render still writes Main when the mask is empty");
}

static void samplePreviewTests() {
    alien::SamplePreview preview; preview.prepare(48000);
    std::vector<float> left(4800, .8f), right(4800, -.4f);
    // T1-04 D: no preview audio is reserved until something is previewed, then only as much as it needs.
    require(preview.reservedBytes() == 0, "an idle sample preview holds no audio");
    require(!preview.request(nullptr, nullptr, 1, 48000), "invalid sample preview refused");
    require(preview.request(left.data(), right.data(), 4800, 48000), "sample preview accepted");
    require(preview.reservedBytes() == 2 * 4800 * sizeof(float), "a preview reserves its own length in one slot");
    preview.beginBlock(); for (int i = 0; i < 500; ++i) preview.nextSample();
    const auto stereo = preview.nextSample();
    require(stereo[0] > .39f && stereo[1] < -.19f, "preview retains stereo at bounded gain");
    preview.stop(); preview.beginBlock(); require(preview.nextSample()[0] == 0, "stop clears preview");
    preview.request(left.data(), nullptr, 4800, 24000); preview.beginBlock();
    for (int i = 0; i < 10000; ++i) preview.nextSample();
    require(preview.nextSample()[0] == 0, "resampled preview finishes automatically");
    for (int i = 0; i < 3; ++i) require(preview.request(left.data(), nullptr, 4800, 48000), "pending preview slots available");
    require(!preview.request(left.data(), nullptr, 4800, 48000), "mailbox bounded");
    preview.beginBlock(true); require(preview.nextSample()[0] == 0, "panic cancels pending previews");
    require(preview.request(left.data(), nullptr, 4800, 48000), "panic reclaims slots");
    require(preview.reservedBytes() == 3 * 2 * 4800 * sizeof(float), "three queued previews use the three slots, no more");
    std::vector<float> longer(48000, .5f);
    preview.beginBlock(true);   // free the slots, then a longer preview grows the one it lands in
    require(preview.request(longer.data(), nullptr, 48000, 48000), "a longer preview is accepted");
    require(preview.reservedBytes() == (2 * 48000 + 2 * 2 * 4800) * sizeof(float), "only the slot that needed more grew");
    preview.beginBlock(); for (int i = 0; i < 24000; ++i) preview.nextSample();
    require(preview.nextSample()[0] > .2f, "the grown slot plays its whole preview");
    std::vector<float> tooLong(static_cast<std::size_t>(alien::SamplePreview::capacity) + 1, .5f);
    require(!preview.request(tooLong.data(), nullptr, alien::SamplePreview::capacity + 1, 192000), "a preview past the limit is still refused");
    auto rig = std::make_unique<OfflineEngine>();
    rig->engine.samplePreview.request(left.data(), nullptr, 4800, 48000);
    const auto before = allocationCount;
    require(rig->render(1024) > .00001 && allocationCount == before, "sample audition is audible and allocation-free in real callback");
    require(rig->engine.plugins->master.getMagnitude(0, 0, 128) == 0 && !rig->engine.playing.load(), "sample audition stays outside project buffers and transport");
    rig->engine.samplePreview.stop(); require(rig->render(1024) == 0, "sample stop silences monitor preview");
    rig->engine.patternMode.store(1); rig->engine.bpm.store(120); rig->engine.playing.store(true);
    require(rig->render(12000) == 0, "advance the silent Session transport by half a beat");
    require(rig->engine.samplePreview.request(left.data(), nullptr, 4800, 48000, true), "queue a beat-aligned monitor preview");
    const auto alignedAllocations = allocationCount;
    require(rig->render(12000) == 0 && rig->engine.samplePreview.waitingForBeat(), "real callback stays silent up to the next beat");
    require(rig->render(1024) > .00001 && allocationCount == alignedAllocations, "real callback starts on the beat without allocating");
    require(rig->engine.plugins->master.getMagnitude(0, 0, 128) == 0, "aligned preview is still monitor-only");
    require(rig->engine.samplePreview.request(left.data(), nullptr, 4800, 48000, true), "queue another aligned preview");
    rig->render(17); rig->engine.playing.store(false);
    require(rig->render(1024) == 0, "transport stop cancels the pending matched preview");
    auto song = std::make_shared<alien::ArrangementPlayback>();
    require(song->timeline.setTempoChange(960, 60) && song->timeline.setLoop(1200, 2160)
        && song->timeline.setLoopEnabled(true), "Song preview tempo and fractional-beat loop fixture");
    require(rig->engine.arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(song)), "publish silent Song fixture");
    rig->engine.patternMode.store(2); rig->engine.timelineSeek.store(2040); rig->engine.playing.store(true);
    rig->render(1);
    require(rig->engine.samplePreview.request(left.data(), nullptr, 4800, 48000, true), "queue a Song-aligned preview");
    const auto songAllocations = allocationCount;
    require(rig->render(41999) == 0 && rig->engine.samplePreview.waitingForBeat(),
        "Song wait follows the 60 BPM map and fractional loop wrap, not the 120 BPM project clock");
    require(rig->render(1024) > .00001 && allocationCount == songAllocations,
        "Song preview starts at the next Song quarter-note beat without callback allocation");
    const auto seekAllocations = allocationCount;
    rig->engine.timelineSeek.store(1560);
    require(rig->render(512) == 0 && allocationCount == seekAllocations,
        "same-tempo hard seek cancels an active matched preview without callback allocation");
    require(rig->engine.samplePreview.request(left.data(), nullptr, 4800, 48000, true), "queue a matched preview before a seek");
    rig->engine.timelineSeek.store(1440);
    require(rig->render(512) == 0 && !rig->engine.samplePreview.waitingForBeat(), "hard seek cancels a ready matched request");
    require(rig->engine.samplePreview.request(left.data(), nullptr, 4800, 48000), "queue an independent immediate preview");
    rig->render(512); rig->engine.timelineSeek.store(1680);
    const auto immediateSeekAllocations = allocationCount;
    require(rig->render(512) > .00001 && allocationCount == immediateSeekAllocations,
        "same-tempo seek preserves independent immediate audition without allocation");
    rig->engine.playing.store(false); rig->render(1);
    rig->engine.masterControls.gain.store(0); rig->render(48000);
    rig->engine.samplePreview.request(left.data(), nullptr, 4800, 48000);
    require(rig->render(1024) == 0, "sample preview follows master gain");
}

// T1-04 D3: a slot's note mailboxes and scheduler exist once a project uses the slot, not for every
// compiled slot. A slot reserved late plays like any other, and one never reserved is never processed.
static void lateNoteSlotTests() {
    auto offline = std::make_unique<OfflineEngine>();
    auto& engine = offline->engine;
    const auto defaultSlots = static_cast<std::size_t>(alien::sessionProjectTrackCount);
    const auto last = ToneEngine::sessionTracks - 1;
    require(engine.reservedNoteSlots() == defaultSlots, "a new engine holds note state only for the default project's tracks");
    engine.patternMode.store(1);
    engine.playing.store(true);
    engine.requestedPianoRollClip[last].store(0);
    require(engine.pianoRollLaunches[last].publish(heldPattern(72)), "a launch can be published to a slot not yet in use");
    require(engine.reservedNoteSlots() == defaultSlots, "publishing creates the slot's mailbox, not its scheduler");
    engine.activeTracks.store(static_cast<int>(ToneEngine::sessionTracks));   // a count published without reserving
    offline->render(4096);
    require(engine.activePianoRollClip[last].load() == -1, "a slot that was never reserved is never processed");
    engine.setActiveTracks(static_cast<int>(ToneEngine::sessionTracks));
    require(engine.reservedNoteSlots() == ToneEngine::sessionTracks, "growing the project reserves its slots' note state");
    const auto before = allocationCount;
    const double energy = offline->render(96000 + 4096);
    require(allocationCount == before, "adopting newly reserved slots does not allocate in the callback");
    require(engine.activePianoRollClip[last].load() == 0 && energy > 0.001, "the waiting launch plays on the slot reserved late");
    engine.setActiveTracks(static_cast<int>(defaultSlots));
    require(offline->settledEnergy() == 0, "the slot's notes end when it leaves use");
    require(engine.reservedNoteSlots() == ToneEngine::sessionTracks, "a smaller project keeps the note state already reserved");
}

#include "ReferenceTrackTests.h"
#include "LiveLoudnessTests.h"
#include "SpectrumTests.h"
#include "StereoMeterTests.h"
#include "MasterCompareTests.h"
#include "SessionAudioLoopEngineTests.h"
#include "MpeClipPlaybackTests.h"
// MIDI-08: with MPE on, a live MIDI note's channel pressure and slide reach the built-in synth; with it off they don't.
static void mpeLiveTests() {
    const auto level = [](bool mpe, int pressure) {
        OfflineEngine offline; auto& e = offline.engine;
        e.mpeMode.store(mpe);
        const auto device = e.midi.beginSession();
        e.midi.push(device, 0x91, 60, 100); e.midi.push(device, 0xd1, pressure, 0);
        offline.render(4800);
        const double energy = offline.render(4800);
        e.midi.push(device, 0x81, 60, 0); offline.settledEnergy();
        return energy;
    };
    const double soft = level(true, 0), hard = level(true, 127);
    require(soft > 0 && soft < 0.2 * hard, "MPE pressure from a MIDI device sets the live note's level");
    require(std::abs(level(false, 0) / level(false, 127) - 1.0) < 1e-9, "without MPE, pressure leaves live notes alone");
    OfflineEngine offline; auto& e = offline.engine; e.mpeMode.store(true);
    const auto device = e.midi.beginSession();
    e.midi.push(device, 0x92, 64, 100); e.midi.push(device, 0xd2, 90, 0); e.midi.push(device, 0xb2, 74, 120); e.midi.push(device, 0xe2, 0, 100);
    offline.render(512);
    allocationCount = 0; offline.render(4800);
    require(allocationCount == 0, "MPE expression on live notes does not allocate");
    e.midi.requestReset();
    require(offline.settledEnergy() == 0, "a reset releases the MPE note");
}

// Synchronization requests enter only at block boundaries and are bounded by mailbox capacity.
static void externalSyncTransportTests() {
    OfflineEngine offline;
    auto& engine = offline.engine;
    engine.patternMode.store(1);
    offline.render(256); // Settle the view-mode reset before applying external position.
    alien::MidiOutputTarget midiTarget; midiTarget.sendClock = true;
    engine.tracks[0].setMidiOutput(midiTarget);
    engine.midiOutputs[0].setEnabled(true);
    const auto generation = engine.externalSync.advanceGeneration();
    require(engine.externalSync.publish({generation, alien::SyncSource::midiClock, alien::SyncAction::start, 0, 0, 0, 0}),
        "external sync accepts transport start");
    require(engine.externalSync.publish({generation, alien::SyncSource::midiClock, alien::SyncAction::setTempo, 0, 123.45, 0, 0}),
        "external sync accepts fractional tempo");
    require(engine.externalSync.publish({generation, alien::SyncSource::midiClock, alien::SyncAction::setPosition, 4.5, 0, 0, 0}),
        "external sync accepts beat position");
    offline.render(256);
    require(engine.playing.load(), "external start applies at the next audio block");
    alien::MidiOutputPipe::Event clockEvent{};
    require(engine.midiOutputs[0].popCompleted(clockEvent) && clockEvent.size == 1 && clockEvent.bytes[0] == 0xfa,
        "MIDI clock output sends Start through the timestamped worker queue");
    require(std::abs(engine.bpm.load() - 123.45) < 1.0e-9, "external tempo retains fractional BPM");
    const double expectedBeat = 4.5 + 256.0 * 123.45 / (48000.0 * 60.0);
    require(std::abs(engine.sessionBeat.load() - expectedBeat) < 1.0e-8,
        "external position and tempo update Session phase at a block boundary");
    require(engine.externalSync.publish({generation, alien::SyncSource::midiClock, alien::SyncAction::stop, 0, 0, 0, 0}),
        "external sync accepts transport stop");
    offline.render(256);
    require(!engine.playing.load(), "external stop applies at the next audio block");
    require(engine.midiOutputs[0].popCompleted(clockEvent) && clockEvent.size == 1 && clockEvent.bytes[0] == 0xfc,
        "MIDI clock output sends Stop through the timestamped worker queue");
}

static void mtcSongTransportTests() {
    using namespace alien;
    auto rig = std::make_unique<OfflineEngine>();
    auto& engine = rig->engine;
    auto song = std::make_shared<ArrangementPlayback>();
    require(song->timeline.setTempoChange(1920, 60) && song->timeline.setLoop(1920, 2884)
        && song->timeline.setLoopEnabled(true), "MTC Song fixture with tempo change and loop");
    require(engine.arrangementMailbox.publish(std::shared_ptr<const ArrangementPlayback>(song)), "publish MTC Song fixture");
    engine.bpm.store(120);
    engine.patternMode.store(2);
    engine.syncSource.store(SyncSource::mtc);
    rig->render(1);
    const auto generation = engine.externalSync.advanceGeneration();
    const auto report = [&](SyncAction action, double seconds, std::uint32_t flags, double age = 0.0) {
        require(engine.externalSync.publish({generation, SyncSource::mtc, action, seconds, 0, flags,
                    juce::Time::getMillisecondCounterHiRes() - age}), "publish timecode from MIDI service");
    };
    report(SyncAction::setTimecode, 2.0, 0);
    const auto before = allocationCount;
    rig->render(256);
    require(!engine.playing.load() && engine.timecodePosition.load() == 2880 && allocationCount == before,
        "Full Frame maps two seconds through the tempo change without playing or allocating");

    report(SyncAction::setTimecode, 2.0, timecodeRolling, 300);
    rig->render(256);
    require(!engine.playing.load(), "stale rolling timecode cannot start playback");

    report(SyncAction::setTimecode, 2.0, timecodeRolling);
    rig->render(1024);
    const auto chased = engine.timelinePosition.load();
    require(engine.playing.load() && chased >= 2900 && chased < 2950 && allocationCount == before,
        "Song chases forward timecode at the mapped 60 BPM and crosses an enabled local loop without wrapping");
    report(SyncAction::setTimecode, 2.0, timecodeRolling);
    rig->render(256);
    require(engine.timelinePosition.load() > chased, "small timecode errors do not restart Song playback");

    report(SyncAction::stop, 0, 0);
    rig->render(256);
    require(!engine.playing.load() && engine.timecodePosition.load() > chased,
        "loss of timecode preserves the last running position when stopping");
}

int main() {
    midiFxEngineTests();
    midiFxLaneEngineTests();
    mixLaneEngineTests();
    muteLaneEngineTests();
    midiFxLiveInputTests();
    externalSyncTransportTests();
    mtcSongTransportTests();
    mpeLiveTests();
    mpeClipPlaybackTests();
    lateNoteSlotTests();
    liveLoudnessTests();
    spectrumTests();
    stereoMeterTests();
    referenceTrackTests();
    masterCompareTests();
    sessionAudioLoopEngineTests();
    directTrackOutputTests();
    cueOutputTests();
    talkbackTests();
    surroundMonitorTests();
    samplePreviewTests();
    factoryPresetPreviewTests();
    inputMonitoringTests();
    masterStageTests();
    arrangementRepublishTests();
    arrangementCaptureRealtimeTests();
    drumTrackIntegrationTests();
    hardwareDrumPadGateTests();
    hardwareMpd218GateTests();
    drumPadRoutingTests();
    drumPadInsertRoutingTests();
    independentTrackMixerTests();
    trackSoundSettingsTests();
    perStepPitchAndVelocityTests();
    playbackStopAndRestartTests();
    activeEditingTests();
    sessionClipLaunchTests();
    clipControllerPlaybackTests();
    sessionAudioClipTests();
    launchQuantizationTests();
    panicPresetAndSourceTests();
    liveKeyboardIsolationTests();
    processedPatternTests();
    clipboardPlaybackTests();
    hardwareMidiTests();
    hardwareMidiOutputTests();
    stoppedTimecodeLocateTests();
    std::cout << "Offline audio callback playback, edits, panic, transport, source switching and keyboard isolation passed\n";
}
