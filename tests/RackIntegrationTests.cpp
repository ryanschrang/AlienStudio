// The Channel Rack inside the real ToneEngine audio callback, rendered offline:
// pattern mode, the other modes staying silent, stopping, track routing through
// the Session mixer strip, previews, live snapshot swaps, and no heap use.
#include "CallbackStages.h"
#include "CapacityWorkloads.h"
#include "StockEffects.h"
#include "ToneEngine.h"
#include "RackSounds.h"
#include "ViewModes.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <iomanip>
#include <string_view>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#if defined(_MSC_VER)
#include <malloc.h>
#endif
#include <vector>

static thread_local std::size_t allocationCount = 0, allocatedBytes = 0;
static thread_local bool reportLargeAllocations = false;   // the capacity report's heap-only mode
void* operator new(std::size_t size) {
    ++allocationCount; allocatedBytes += size;
    if (reportLargeAllocations && size >= (1u << 16)) std::fprintf(stderr, "allocation of %zu bytes\n", size);
    if (auto* pointer = std::malloc(size == 0 ? 1 : size)) return pointer;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }
// Over-aligned types (the stream rings' cache-line counters) use these; count them too.
static void* alignedAllocate(std::size_t size, std::align_val_t alignment) {
    ++allocationCount; allocatedBytes += size;
    const auto align = static_cast<std::size_t>(alignment);
#if defined(_MSC_VER)
    if (auto* pointer = _aligned_malloc(size == 0 ? 1 : size, align)) return pointer;
#else
    if (auto* pointer = std::aligned_alloc(align, ((size == 0 ? 1 : size) + align - 1) / align * align)) return pointer;
#endif
    throw std::bad_alloc();
}
static void alignedFree(void* pointer) noexcept {
#if defined(_MSC_VER)
    _aligned_free(pointer);
#else
    std::free(pointer);
#endif
}
void* operator new(std::size_t size, std::align_val_t alignment) { return alignedAllocate(size, alignment); }
void* operator new[](std::size_t size, std::align_val_t alignment) { return alignedAllocate(size, alignment); }
void operator delete(void* pointer, std::align_val_t) noexcept { alignedFree(pointer); }
void operator delete[](void* pointer, std::align_val_t) noexcept { alignedFree(pointer); }
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept { alignedFree(pointer); }
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept { alignedFree(pointer); }

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

using namespace alien::rack;

struct Rig {
    ToneEngine engine;
    Project project = Project::createDefault();
    std::vector<std::shared_ptr<const alien::SessionAudioClip>> keepAlive;
    std::array<float, 256> left{}, right{};

    explicit Rig(double rate = 48000.0) {
        engine.prepare(rate);
        engine.bpm.store(120);          // one sixteenth = 6000 samples at 48 kHz
        for (auto& step : engine.steps) step.store(false);
        publish();
    }
    // Message-thread side of the hand-off: clips first, then the snapshot.
    void publish() {
        for (int c = 0; c < maxChannels; ++c) {
            const alien::SessionAudioClip* clip = nullptr;
            if (c < project.channelCount) {
                const auto& info = project.info[static_cast<std::size_t>(c)];
                if (info.isBuiltin()) {
                    auto made = builtinClip(info.builtinId());
                    clip = made.get();
                    keepAlive.push_back(std::move(made));
                }
            }
            engine.rackSamples[static_cast<std::size_t>(c)].store(clip);
        }
        engine.rackMailbox.publish(project.snapshot());
    }
    // Gives a channel its own clip (after the last publish(), which resets every channel's sound).
    void setClip(int channel, std::shared_ptr<const alien::SessionAudioClip> clip) {
        engine.rackSamples[static_cast<std::size_t>(channel)].store(clip.get());
        keepAlive.push_back(std::move(clip));
    }
    static std::shared_ptr<const alien::SessionAudioClip> dc(std::size_t frames, double rate, float value) {
        auto clip = std::make_shared<alien::SessionAudioClip>();
        clip->sampleRate = rate; clip->channels = 1; clip->frames = frames;
        clip->left.assign(frames, value); clip->buildWaveform();
        return clip;
    }
    // What the device receives on its left output, sample by sample.
    std::vector<float> capture(int samples, int block = 256) {
        std::vector<float> out;
        while (samples > 0) {
            const int count = std::min({samples, block, static_cast<int>(left.size())});
            float* outputs[]{left.data(), right.data()};
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, count, {});
            out.insert(out.end(), left.begin(), left.begin() + count);
            samples -= count;
        }
        return out;
    }
    // A real stereo device: output 0 is the left ear and output 1 the right.
    struct Stereo { float leftPeak{}, rightPeak{}; };
    Stereo renderStereo(int samples) {
        Stereo r;
        while (samples > 0) {
            const int count = std::min(samples, static_cast<int>(left.size()));
            float* outputs[]{left.data(), right.data()};
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, count, {});
            for (int i = 0; i < count; ++i) {
                const auto k = static_cast<std::size_t>(i);
                require(std::isfinite(left[k]) && std::isfinite(right[k]), "stereo output must be finite");
                r.leftPeak = std::max(r.leftPeak, std::abs(left[k])); r.rightPeak = std::max(r.rightPeak, std::abs(right[k]));
            }
            samples -= count;
        }
        return r;
    }
    struct Result { double energy{}; float peak{}; };
    Result render(int samples) {
        Result r;
        while (samples > 0) {
            const int count = std::min(samples, static_cast<int>(left.size()));
            left.fill(std::numeric_limits<float>::quiet_NaN());
            right.fill(std::numeric_limits<float>::quiet_NaN());
            float* outputs[]{left.data(), right.data()};
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, count, {});
            for (int i = 0; i < count; ++i) {
                const auto k = static_cast<std::size_t>(i);
                require(std::isfinite(left[k]) && left[k] == right[k] && std::abs(left[k]) <= 1.00001f,
                        "callback must write finite, matching, in-range samples");
                r.energy += static_cast<double>(left[k]) * left[k];
                r.peak = std::max(r.peak, std::abs(left[k]));
            }
            samples -= count;
        }
        return r;
    }
};

// PLUG-01: sandboxed plugins share one deadline for the whole device callback, however many blocks it is cut into.
static void callbackDeadlineCoversTheWholeCallback() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000.0);
    require(!engine->plugins->callbackDeadline.running(), "no deadline before the first callback");
    std::vector<float> left(1024), right(1024);
    float* outputs[]{left.data(), right.data()};
    engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 1024, {});
    require(engine->plugins->callbackDeadline.running() && engine->plugins->callbackDeadline.period() == 21333,
            "the callback starts one deadline for all 1024 frames");
    engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 64, {});
    require(engine->plugins->callbackDeadline.period() == 1333, "and a new one each time, from its own size");
}

static void silentInEveryOtherMode() {
    for (const int mode : {0, 1, 2}) {
        Rig rig;
        rig.project.setStepOn(0, 0, 0, true);
        rig.publish();
        rig.engine.patternMode.store(mode);
        rig.engine.playing.store(true);
        const auto r = rig.render(24000);
        require(r.energy == 0.0, "the rack must not sound in session, piano-roll or song mode");
    }
    Rig rig;
    rig.project.setStepOn(0, 0, 0, true);
    rig.publish();
    rig.engine.patternMode.store(3);
    rig.engine.playing.store(false);
    require(rig.render(24000).energy == 0.0, "a stopped transport plays no pattern");
}

static void patternModePlaysTheSelectedPattern() {
    Rig rig;
    rig.project.setStepOn(0, 0, 0, true);   // kick on step 1
    rig.project.setStepOn(0, 3, 4, true);   // snare-ish: channel 3 on step 5
    rig.publish();
    rig.engine.patternMode.store(3);
    rig.engine.playing.store(true);
    const auto first = rig.render(256);
    require(first.peak > 0.05f, "a step on the very first grid line sounds in the first block");
    require(rig.engine.rackStep.load() == 0, "the display step follows the grid");
    rig.render(6000 * 4 + 100 - 256);
    require(rig.engine.rackStep.load() == 4, "step five is current after four steps");
    // Rendering the same pattern again from the top is identical (stop/start restarts the bar).
    rig.engine.playing.store(false); rig.render(4096);
    require(rig.engine.rackStep.load() == -1, "no step is shown once stopped");
    rig.engine.playing.store(true);
    const auto again = rig.render(256);
    require(std::abs(again.energy - first.energy) < 1e-9 * std::max(1.0, first.energy),
            "restarting the transport starts the pattern from step one again");
}

static void stoppingAndLeavingModeFadeOut() {
    for (const bool leaveMode : {false, true}) {
        Rig rig;
        rig.project.setStepOn(0, 0, 0, true);
        rig.publish();
        rig.engine.patternMode.store(3);
        rig.engine.playing.store(true);
        rig.render(1500);               // kick is ringing
        if (leaveMode) rig.engine.patternMode.store(1); else rig.engine.playing.store(false);
        rig.render(2048);               // longer than the release fade
        require(rig.render(4096).energy == 0.0, "nothing rings on after the transport stops or the mode changes");
    }
}

static void trackRoutingUsesTheMixerStrip() {
    {   // Routed to track 1: that track's mute silences the rack channel.
        Rig rig;
        auto channel = rig.project.channels[0]; channel.output = 1;
        rig.project.setChannel(0, channel);
        rig.project.setStepOn(0, 0, 0, true);
        rig.publish();
        rig.engine.patternMode.store(3);
        rig.engine.playing.store(true);
        const auto open = rig.render(3000);
        require(open.peak > 0.05f, "a channel routed to a track is heard through that track");
        rig.engine.playing.store(false); rig.render(4096);
        rig.engine.tracks[1].mute.store(true);
        rig.render(4096);               // let the mute ramp finish
        rig.engine.playing.store(true);
        require(rig.render(3000).energy == 0.0, "muting the track mutes the channels routed to it");
    }
    {   // Routed to master: the track's mute does not matter.
        Rig rig;
        rig.project.setStepOn(0, 0, 0, true);
        rig.publish();
        rig.engine.tracks[1].mute.store(true);
        rig.engine.patternMode.store(3);
        rig.engine.playing.store(true);
        require(rig.render(3000).peak > 0.05f, "a master-routed channel ignores track mutes");
    }
    {   // A route to a track the session no longer has falls back to master.
        Rig rig;
        auto channel = rig.project.channels[0]; channel.output = 9;
        rig.project.setChannel(0, channel);
        rig.project.setStepOn(0, 0, 0, true);
        rig.publish();
        rig.engine.setActiveTracks(4);
        rig.engine.patternMode.store(3);
        rig.engine.playing.store(true);
        require(rig.render(3000).peak > 0.05f, "a missing track falls back to the master bus");
    }
}

static void previewsSoundEvenWhenStopped() {
    Rig rig;
    rig.engine.patternMode.store(3);
    rig.engine.playing.store(false);
    require(rig.render(1024).energy == 0.0, "silent before the preview");
    rig.engine.rackAuditions.push(0, 1.0f);
    require(rig.render(1024).peak > 0.05f, "clicking a channel plays its sample with the transport stopped");

    auto muted = rig.project.channels[1]; muted.mute = true;
    rig.project.setChannel(1, muted);
    rig.publish();
    rig.render(8192);
    rig.engine.rackAuditions.push(1, 1.0f);
    require(rig.render(1024).peak > 0.05f, "a muted channel still previews");

    rig.engine.rackAuditions.push(200, 1.0f);       // out of range: ignored, no crash
    rig.engine.rackAuditions.push(-1, 1.0f);
    rig.render(512);
}

static void liveSnapshotSwapsAndAllocations() {
    Rig rig;
    rig.project.setStepOn(0, 0, 0, true);
    rig.project.setStepOn(0, 1, 2, true);
    rig.publish();
    rig.engine.patternMode.store(3);
    rig.engine.playing.store(true);
    rig.render(512);                    // warm up (first voices)
    std::vector<Project> variants;
    Project cleared = rig.project; cleared.clearPattern(0);
    variants.push_back(cleared);
    variants.push_back(rig.project);
    // Prepare the snapshots on the "message thread" first, then measure only the audio side.
    std::vector<std::shared_ptr<const Snapshot>> prepared;
    for (const auto& v : variants) prepared.push_back(v.snapshot());
    allocationCount = 0;
    std::size_t spent = 0;
    for (int round = 0; round < 40; ++round) {
        rig.engine.rackMailbox.publish(prepared[static_cast<std::size_t>(round & 1)]);
        const auto before = allocationCount;
        rig.render(1000);
        spent += allocationCount - before;
        rig.engine.rackAuditions.push(round % 4, 0.8f);
    }
    require(spent == 0, "rendering the rack must never touch the heap");

    // A cleared pattern goes quiet once the last hits have rung out.
    rig.engine.rackMailbox.publish(prepared[0]);
    rig.render(48000);                  // longer than any built-in sound, including previews
    require(rig.render(6000).energy == 0.0, "an emptied pattern plays nothing");
}

static void legacyStepSequencerStillWorks() {
    Rig rig;
    rig.engine.steps[0].store(true);
    rig.engine.patternMode.store(0);
    rig.engine.playing.store(true);
    require(rig.render(6000).energy > 0.0, "the 16-step synth sequencer is unchanged");
    require(rig.engine.rackStep.load() == -1, "and the rack reports no step while it is not playing");
}

// ---- the two ears, previews, panics, tempo and rate ---------------------------------
static void leftAndRightStayApart() {
    // Every bus (a track's, or the master's) carries a left and a right side, and the device gets each on its own output.
    for (const int output : {1, alien::rack::masterOutput}) {
        for (const float pan : {-1.0f, 1.0f}) {
            Rig rig;
            auto channel = rig.project.channels[0]; channel.output = static_cast<std::int16_t>(output); channel.pan = pan;
            rig.project.setChannel(0, channel);
            rig.project.setStepOn(0, 0, 0, true);
            rig.publish();
            rig.engine.patternMode.store(3);
            rig.renderStereo(4096);             // the pan settles while nothing plays
            rig.engine.playing.store(true);
            const auto heard = rig.renderStereo(3000);
            const float loud = pan < 0 ? heard.leftPeak : heard.rightPeak, quiet = pan < 0 ? heard.rightPeak : heard.leftPeak;
            require(loud > 0.05f && quiet < 0.01f * loud,
                    "a channel panned hard to one side is heard on that side only, whether it goes to a track or the master");
        }
    }
}

static void previewsHonourPanicAndChannel() {
    {   // A panic wipes out previews that were waiting.
        Rig rig;
        rig.engine.patternMode.store(3);
        rig.engine.rackAuditions.push(0, 1.0f);
        rig.engine.notes.panic.store(true);
        require(rig.render(512).energy == 0.0, "a panic drops the previews it finds waiting");
        rig.engine.rackAuditions.push(0, 1.0f);
        require(rig.render(512).peak > 0.05f, "and the next preview sounds again");
    }
    {   // A preview plays the sound of the channel that was clicked, not always the first.
        float peaks[2]{};
        for (int channel = 0; channel < 2; ++channel) {
            Rig rig;
            rig.publish();
            rig.setClip(0, Rig::dc(4800, 48000.0, 0.2f));
            rig.setClip(1, Rig::dc(4800, 48000.0, 0.6f));
            rig.engine.patternMode.store(3);
            rig.engine.rackAuditions.push(channel, 1.0f);
            peaks[channel] = rig.render(1024).peak;
        }
        require(peaks[0] > 0.05f && peaks[1] > 2.5f * peaks[0], "previewing channel 2 plays channel 2's sound, three times louder than channel 1's here");
    }
}

static void rackPanicsAndRewinds() {
    {   // The rack's own preview queue can ask for everything to stop (it does when it overflows).
        Rig rig;
        rig.project.setSample(0, "builtin:openhat");     // rings for 0.7 s
        rig.publish();
        rig.engine.patternMode.store(3);
        rig.engine.rackAuditions.push(0, 1.0f);
        require(rig.render(256).peak > 0.05f, "a long preview is ringing");
        rig.engine.rackAuditions.panic.store(true);
        rig.render(2304);                                   // the fade-out
        require(rig.render(8192).energy == 0.0, "a stop request silences the rack's voices");
    }
    {   // A keyboard panic (all sound off) while the rack plays cuts the ringing sounds and starts the bar again.
        Rig rig;
        rig.project.setSample(0, "builtin:openhat");
        rig.project.setStepOn(0, 0, 2, true);               // sounds 12000 samples into every bar
        rig.publish();
        rig.engine.patternMode.store(3);
        rig.engine.playing.store(true);
        rig.render(12500);
        require(rig.engine.rackStep.load() == 2 && rig.render(10).peak > 0.05f, "the open hat is ringing on step 3");
        rig.engine.notes.panic.store(true);
        rig.render(256);
        require(rig.engine.rackStep.load() == 0, "after the panic the rack starts its bar again");
        rig.render(2048);
        require(rig.render(8000).energy == 0.0, "and nothing rings on from before it");
    }
}

static void timingFollowsTempoAndRate() {
    struct Case { double rate, bpm; };
    for (const Case c : {Case{48000.0, 120.0}, Case{48000.0, 90.0}, Case{96000.0, 120.0}, Case{44100.0, 150.0}, Case{96000.0, 150.0}}) {
        Rig rig(c.rate);
        rig.engine.bpm.store(c.bpm);
        rig.project.setStepOn(0, 0, 4, true);               // step 5 is one beat in
        rig.publish();
        rig.setClip(0, Rig::dc(100, c.rate, 1.0f));
        rig.engine.patternMode.store(3);
        rig.engine.playing.store(true);
        const int beat = static_cast<int>(std::llround(c.rate * 60.0 / c.bpm));
        const auto heard = rig.capture(beat + 300);
        int first = -1;
        for (std::size_t i = 0; i < heard.size() && first < 0; ++i) if (std::abs(heard[i]) > 0.05f) first = static_cast<int>(i);
        require(first == beat, "a step lands exactly where the device's sample rate and the project's tempo put it");
    }
}

static void tracksThatAreNotInUseFallBackToTheMaster() {
    Rig rig;
    auto channel = rig.project.channels[0]; channel.output = 9;
    rig.project.setChannel(0, channel);
    rig.project.setStepOn(0, 0, 0, true);
    rig.publish();
    rig.engine.setActiveTracks(4);               // track 10 is not part of this session...
    rig.engine.tracks[9].mute.store(true);          // ...so what its strip does is none of the rack's business
    rig.render(4096);
    rig.engine.patternMode.store(3);
    rig.engine.playing.store(true);
    require(rig.render(3000).peak > 0.05f, "a channel routed to a track the session does not have plays through the master, not through that strip");
}

static void tabsChooseTheEngineMode() {
    using namespace alien;
    // Every tab that plays something maps to its own mode, exactly as before the rack existed.
    require(patternModeForView(views::steps, 2) == 0, "Steps plays the 16-step sequencer");
    require(patternModeForView(views::pianoRoll, 0) == 1 && patternModeForView(views::session, 0) == 1, "Piano roll and Session play clips");
    require(patternModeForView(views::song, 0) == 2, "Arrangement plays the song");
    require(patternModeForView(views::rack, 0) == 3 && views::idForLegacyIndex(8) == views::rack, "the Channel Rack tab plays the rack");
    require(patternModeForView(views::rack, 1) == rackMode, "the rack mode is the engine's mode 3");
    // Tabs with no playback of their own leave the current mode alone.
    for (const auto view : {views::mixer, views::drums, views::audioLab, views::plugins, views::Id{"unknown"}, views::Id{}})
        for (int current = 0; current < 4; ++current)
            require(patternModeForView(view, current) == current, "tabs with no playback keep the current mode");
    require(stepsMode == 0 && sessionMode == 1 && songMode == 2 && rackMode == 3, "the mode numbers match the engine's");
}

static void melodicCallback() {
    Rig rig;
    alien::PianoRollPattern notes; notes.loopSteps = 16;
    notes.add(60, 0.25, 2); notes.add(64, 0.25, 4); notes.add(67, 0.25, 6);
    require(rig.project.setChannelNotes(0, 0, notes), "store a melodic chord");
    rig.publish(); rig.setClip(0, Rig::dc(48000 * 2, 48000, 0.2f));
    rig.engine.patternMode.store(alien::rackMode); rig.engine.playing.store(true);
    require(rig.render(1500).peak == 0, "real callback waits for fractional chord onset");
    const auto before = allocationCount;
    const auto sounding = rig.render(6000);
    const auto after = allocationCount;
    require(sounding.peak > 0.05f && before == after, "real callback renders chords without heap allocation");
    rig.engine.playing.store(false);
    rig.render(6000);
    require(rig.render(1000).peak < 0.001f, "real callback releases melodic notes after stop");
    Rig songRig;
    songRig.project.setChannelNotes(0, 0, notes);
    songRig.publish(); songRig.setClip(0, Rig::dc(48000 * 2, 48000, 0.2f));
    auto song = std::make_shared<alien::ArrangementPlayback>();
    alien::timeline::Region region;
    region.row = alien::timeline::rackRowBase; region.source = 0;
    region.start = 0; region.length = alien::timeline::ticksPerStep;
    require(song->timeline.place(region), "place a trimmed melodic rack region");
    songRig.engine.arrangementMailbox.publish(song);
    songRig.engine.patternMode.store(alien::songMode);
    songRig.engine.timelineSeek.store(20); // 500 samples into the enclosing step.
    songRig.engine.playing.store(true);
    require(songRig.render(1000).peak == 0 && songRig.render(1000).peak > 0.05f,
            "Song seek into a partial step retains the upcoming fractional chord");
    songRig.render(7000);
    require(songRig.render(1000).peak < 0.001f, "Song region end releases melodic notes early");
    auto loopSong = std::make_shared<alien::ArrangementPlayback>(*song);
    loopSong->timeline.regions.front().length = 16 * alien::timeline::ticksPerStep;
    loopSong->timeline.setLoop(0, alien::timeline::ticksPerStep); loopSong->timeline.setLoopEnabled(true);
    songRig.engine.arrangementMailbox.publish(loopSong); songRig.engine.timelineSeek.store(0);
    songRig.render(6000 + 1250);
    require(songRig.render(150).peak < 0.001f, "Song loop boundary releases prior notes before the next fractional onset");
}

// PROD-04: a Song region counts its pattern's passes from its content start, trims included.
static void songTriggerConditions() {
    auto run = [](std::int64_t offsetSteps) {
        Rig rig;
        require(rig.project.setStepOn(0, 0, 0, true), "condition step");
        rig.project.setStepField(0, 0, 0, alien::rack::StepField::condition, 11);   // not 1st
        rig.publish(); rig.setClip(0, Rig::dc(2400, 48000, 0.2f));
        auto song = std::make_shared<alien::ArrangementPlayback>();
        alien::timeline::Region region; region.row = alien::timeline::rackRowBase; region.source = 0;
        region.start = 0; region.length = 32 * alien::timeline::ticksPerStep; region.offset = offsetSteps * alien::timeline::ticksPerStep;
        require(song->timeline.place(region), "place a rack region");
        rig.engine.arrangementMailbox.publish(song);
        rig.engine.patternMode.store(alien::songMode);
        rig.engine.timelineSeek.store(0);
        rig.engine.playing.store(true);
        return rig.render(4000).peak;
        };
    require(run(0) < 0.001f, "a not-1st step is silent at the start of a Song region");
    require(run(16) > 0.05f, "and plays at once in a region trimmed to start on the pattern's second pass");
    Rig rig;
    require(rig.project.setStepOn(0, 0, 0, true), "condition step");
    rig.project.setStepField(0, 0, 0, alien::rack::StepField::condition, 11);
    rig.publish(); rig.setClip(0, Rig::dc(2400, 48000, 0.2f));
    auto song = std::make_shared<alien::ArrangementPlayback>();
    alien::timeline::Region region; region.row = alien::timeline::rackRowBase; region.source = 0;
    region.start = 0; region.length = 32 * alien::timeline::ticksPerStep;
    require(song->timeline.place(region), "place a rack region");
    rig.engine.arrangementMailbox.publish(song);
    rig.engine.patternMode.store(alien::songMode);
    rig.engine.timelineSeek.store(0);
    rig.engine.playing.store(true);
    require(rig.render(16 * 6000 - 100).peak < 0.001f && rig.render(4000).peak > 0.05f, "it plays when the region's second pass begins");
}

static void synthCallback() {
    Rig rig;
    rig.project.setInstrumentPreset(0, 9);
    alien::PianoRollPattern notes; notes.loopSteps = 16;
    notes.add(60, 0.25, 8); notes.add(64, 0.25, 8); notes.add(67, 0.25, 8);
    rig.project.setChannelNotes(0, 0, notes); rig.publish();
    require(rig.engine.rackSamples[0].load() == nullptr, "synth channel needs no sample buffer");
    rig.engine.patternMode.store(alien::rackMode); rig.engine.playing.store(true);
    require(rig.render(1500).peak == 0, "synth chord waits for fractional note start");
    const auto before = allocationCount;
    const auto audible = rig.render(30000);
    const auto after = allocationCount;
    require(audible.peak > 0.01f && before == after, "real callback sustains a chord without allocating");
    rig.engine.playing.store(false); rig.render(6000);
    require(rig.render(1000).peak < 0.001f, "stopping the real callback silences the synth");
    rig.engine.rackAuditions.push(ToneEngine::rackAuditionEvent(0, -36, true), 0.8f);
    require(rig.render(30000).peak > 0.001f, "held low-pitch piano-roll preview decodes through the real callback");
    rig.engine.rackAuditions.push(ToneEngine::rackAuditionEvent(0, -36, true), 0);
    rig.render(5000); require(rig.render(1000).peak < 0.001f, "piano-roll note-off releases its instrument preview");
    auto song = std::make_shared<alien::ArrangementPlayback>();
    alien::timeline::Region region; region.row = alien::timeline::rackRowBase; region.source = 0; region.start = 0; region.length = alien::timeline::ticksPerStep;
    require(song->timeline.place(region), "place a synth rack region");
    rig.engine.arrangementMailbox.publish(song); rig.engine.patternMode.store(alien::songMode);
    rig.engine.timelineSeek.store(20); rig.engine.playing.store(true);
    require(rig.render(1000).peak == 0 && rig.render(3000).peak > 0.001f, "Song seek retains upcoming fractional synth chord");
    rig.render(6000); require(rig.render(1000).peak < 0.001f, "Song region sends note-offs with the synth's release envelope");
}

static void rackPortamentoCallback() {
    const auto crossings = [](int slideChannel) {
        auto rig = std::make_unique<Rig>();
        rig->project.setInstrumentPreset(0, 9);
        alien::PianoRollPattern notes; notes.loopSteps = 16;
        notes.add(57, 0, 2, 0.6f); notes.add(69, 0.25, 0.5, 0.6f);
        notes.notes[0].performance.channel = 5;
        notes.notes[1].performance = {slideChannel, 0, true};
        require(rig->project.setChannelNotes(0, 0, notes), "assign grouped rack slide notes");
        rig->publish();
        rig->engine.patternMode.store(alien::rackMode);
        rig->engine.playing.store(true);
        rig->render(5000);
        const auto samples = rig->capture(4800);
        int rising = 0;
        for (std::size_t i = 1; i < samples.size(); ++i)
            if (samples[i - 1] <= 0 && samples[i] > 0) ++rising;
        return rising;
    };
    const auto matching = crossings(5), unmatched = crossings(6);
    require(matching >= 43 && matching <= 45 && unmatched >= 21 && unmatched <= 23,
            "a fractional rack slide glides held voices of the matching colour only");
}

static void performLaunches() {
    for (const auto view : {alien::views::pianoRoll, alien::views::session, alien::views::rack}) {
        require(alien::patternModeForView(view, alien::sessionMode, false, true) == alien::sessionMode,
                "editing the shared source keeps Perform transport");
        require(alien::patternModeForView(view, alien::sessionMode, true, true) == alien::songMode,
                "Song mode still takes precedence over Perform launches");
    }
    Rig rig(8000);
    rig.project.clips[0] = 101;
    require(rig.project.setStepOn(0, 0, 0, true) && rig.project.addPattern(0), "two Perform sources");
    rig.project.clips[1] = 102; rig.project.selectPattern(0); rig.publish();
    rig.engine.patternMode.store(1); rig.engine.launchQuantizationSteps.store(4);
    alien::SessionClipLaunch session;
    session.pattern.add(60, 0, 16); session.clipIndex = 0;
    rig.engine.pianoRollLaunches[0].publish(session);
    rig.engine.requestedRackClip.store(101); rig.engine.playing.store(true);
    rig.render(1500);
    require(rig.engine.activeRackClip.load() == 101 && rig.engine.activePianoRollClip[0].load() == 0,
            "a composite rack clip and a Session track play together");
    rig.project.selectPattern(1); rig.publish();
    rig.engine.requestedRackClip.store(102);
    const auto before = allocationCount;
    rig.render(2500);
    const auto after = allocationCount;
    require(before == after && rig.engine.activeRackClip.load() == 101 && rig.engine.queuedRackClip.load() == 102,
            "callback keeps old identity until beat boundary, without allocation");
    rig.render(1);
    require(rig.engine.activeRackClip.load() == 102 && rig.engine.rackStep.load() == 0,
            "callback launches the requested clip, rather than following selection");
    rig.engine.requestedRackClip.store(0); rig.render(4000);
    require(rig.engine.activeRackClip.load() == 0 && rig.engine.activePianoRollClip[0].load() == 0,
            "rack stop leaves the independently playing Session track alone");
    rig.engine.playing.store(false); rig.render(64);
    rig.engine.playing.store(true); rig.render(8000);
    require(rig.engine.activeRackClip.load() == 0, "Session restart does not launch the editor's selected pattern");
    rig.engine.requestedRackClip.store(101); rig.render(1);
    require(rig.engine.activeRackClip.load() == 101, "rack can be launched again after transport restart");
    rig.engine.resetRackPlayback.store(true); rig.render(64);
    require(rig.engine.activeRackClip.load() == 0,
            "a document reset cannot carry a live clip into a different document's identity namespace");
}

static void overlappingPerformCallback() {
    Rig overlap(8000), reference(8000);
    const auto setup = [](Rig& rig) {
        rig.project.clips[0] = 101;
        rig.project.setInstrumentPreset(0, 9);
        alien::PianoRollPattern notes; notes.loopSteps = 16; notes.add(60, 0, 12);
        require(rig.project.setChannelNotes(0, 0, notes) && rig.project.addPattern(0), "two overlapping synth sources");
        rig.project.clips[1] = 102; rig.publish();
        rig.engine.patternMode.store(1); rig.engine.launchQuantizationSteps.store(4);
        rig.engine.requestedTrackRackClip[1].store(101); rig.engine.playing.store(true);
    };
    setup(overlap); setup(reference);
    overlap.engine.requestedTrackRackClip[0].store(101);
    const auto two = overlap.render(1500), one = reference.render(1500);
    require(two.energy > 1.8 * one.energy && overlap.engine.activeTrackRackClip[0].load() == 101
        && overlap.engine.activeTrackRackClip[1].load() == 101, "same-pitch synth occurrences play together in the real callback");
    overlap.project.selectPattern(1); overlap.publish();
    overlap.engine.requestedTrackRackClip[0].store(0);
    const auto before = allocationCount; overlap.render(4000); const auto after = allocationCount;
    reference.render(4000);
    require(before == after && overlap.engine.activeTrackRackClip[0].load() == 0
        && overlap.engine.activeTrackRackClip[1].load() == 101, "real callback stops only one row without allocating");
    const auto remaining = overlap.capture(1000), expected = reference.capture(1000);
    for (std::size_t n = 0; n < expected.size(); ++n)
        require(std::abs(remaining[n] - expected[n]) < 1.0e-6f, "one occurrence's note-off does not cut or retrigger the other's synth voice");
    overlap.engine.resetRackPlayback.store(true); overlap.render(2000);
    require(overlap.engine.activeTrackRackClip[1].load() == 0 && overlap.render(1000).peak < 0.001f,
        "document reset clears every overlapping occurrence");
    overlap.engine.requestedTrackRackClip[0].store(101); overlap.engine.requestedTrackRackClip[1].store(102);
    overlap.engine.notes.panic.store(true); overlap.render(1000);
    require(overlap.engine.activeTrackRackClip[0].load() == 0 && overlap.engine.activeTrackRackClip[1].load() == 0
        && overlap.engine.queuedTrackRackClip[0].load() == RackPlayer::noLaunchRequest,
        "panic discards unconsumed per-row launch requests");
    overlap.engine.sceneTrackRackClip[0].store(101); overlap.engine.sceneTrackRackClip[1].store(102);
    overlap.engine.synchronizedSceneLaunch.store(true); overlap.engine.requestedRackClip.store(0);
    for (std::size_t t = 0; t < ToneEngine::sessionTracks; ++t) {
        alien::SessionClipLaunch stop; stop.clipIndex = -1; overlap.engine.pianoRollLaunches[t].publish(stop);
    }
    overlap.render(8000);
    require(overlap.engine.activeTrackRackClip[0].load() == 0 && overlap.engine.activeTrackRackClip[1].load() == 0,
        "Stop rack cancels every rack source in a pending scene");
}

static void timelineOverlapLifecycle() {
    using namespace alien::timeline;
    const auto capture = [](int block, bool loop) {
        Rig rig(8000); rig.project.clips[0] = 101;
        alien::PianoRollPattern notes; notes.loopSteps = 16; notes.add(60, 1.05, 8);
        require(rig.project.setChannelNotes(0, 0, notes), "fractional Song note"); rig.publish();
        rig.setClip(0, Rig::dc(20000, 8000, 0.2f));
        auto song = std::make_shared<alien::ArrangementPlayback>();
        Region r; r.row = rackRowBase; r.source = 0; r.length = 16 * ticksPerStep;
        require(song->timeline.place(r), "first Song instance");
        r.id = 0; r.row += 1; require(song->timeline.place(r), "second Song instance");
        if (loop) { song->timeline.setLoop(0, 2 * ticksPerStep); song->timeline.setLoopEnabled(true); }
        else rig.engine.timelineEnd.store(ticksPerStep + 13);
        rig.engine.arrangementMailbox.publish(song); rig.engine.patternMode.store(2); rig.engine.playing.store(true);
        return rig.capture(6000, block);
    };
    const auto endWide = capture(256, false), endNarrow = capture(17, false);
    require(endWide == endNarrow && endWide[1050] > 0.01f && endWide[2000] == 0,
        "Song stop inside a block retains earlier fractional onsets and releases both instances on the exact sample");
    require(capture(256, true) == capture(17, true),
        "Song loop wraps reset instance-owned delayed notes identically across callback sizes");
}

static void stableSongBindingAcrossBankReorder() {
    Rig moved(8000), reference(8000);
    const auto setup = [](Rig& rig) {
        rig.project.clips[0] = 101; rig.project.setStepOn(0, 0, 0, true);
        require(rig.project.addPattern(0), "second Song source"); rig.project.clips[1] = 102;
        rig.project.setStepField(1, 0, 0, StepField::velocity, 40); rig.publish();
        auto song = std::make_shared<alien::ArrangementPlayback>();
        alien::timeline::Region region; region.row = alien::timeline::rackRowBase; region.source = 1; region.rackClip = 102;
        region.length = 32 * alien::timeline::ticksPerStep; require(song->timeline.place(region), "stable Song source placement");
        rig.engine.arrangementMailbox.publish(song); rig.engine.patternMode.store(2); rig.engine.playing.store(true);
    };
    setup(moved); setup(reference);
    require(moved.capture(1500) == reference.capture(1500), "same starting rack placement");
    require(moved.project.deletePattern(0), "remove unused preceding bank slot"); moved.publish();
    // Deliberately do not republish the arrangement: its index cache is stale.
    require(moved.capture(15001) == reference.capture(15001),
        "stable clip identity preserves Song playback when the rack snapshot arrives before remapped Song indices");
}

// Opt-in diagnostic: fixed workloads, warm-up, then individual real callback
// durations. Timing has no pass threshold; allocation and finite-output checks do.
// T1-04 D24: helpers for the repeated capacity report.
static double medianOf(std::vector<double> values) {
    if (values.empty()) return 0.0;
    std::sort(values.begin(), values.end());
    const auto mid = values.size() / 2;
    return values.size() % 2 ? values[mid] : (values[mid - 1] + values[mid]) / 2.0;
}

// The order round `round` visits `cells` measurements in: forward on even rounds, backward on odd
// ones, so slow drift during a run (heat, other desktop activity) falls on every workload alike.
static std::vector<std::size_t> capacityRoundOrder(std::size_t cells, int round) {
    std::vector<std::size_t> order(cells);
    for (std::size_t i = 0; i < cells; ++i) order[i] = round % 2 ? cells - 1 - i : i;
    return order;
}

// Reads `--capacity-report [--repeat N]`. Returns the round count (1 to 50), 0 when the arguments
// are not a capacity report, or -1 when they ask for one with a bad round count.
static int capacityReportRounds(int argc, const char* const* argv) {
    if (argc < 2 || std::string_view(argv[1]) != "--capacity-report") return 0;
    if (argc == 2) return 1;
    if (argc != 4 || std::string_view(argv[2]) != "--repeat") return -1;
    const std::string_view text(argv[3]);
    if (text.empty() || text.size() > 2) return -1;
    int rounds = 0;
    for (char c : text) { if (c < '0' || c > '9') return -1; rounds = rounds * 10 + (c - '0'); }
    return rounds >= 1 && rounds <= 50 ? rounds : -1;
}

static void capacityHelpers() {
    require(medianOf({}) == 0.0 && medianOf({3.0}) == 3.0, "median of none and one");
    require(medianOf({5.0, 1.0, 3.0}) == 3.0 && medianOf({4.0, 1.0, 3.0, 2.0}) == 2.5, "median of odd and even counts");
    require(capacityRoundOrder(3, 0) == std::vector<std::size_t>{0, 1, 2}, "even rounds run forward");
    require(capacityRoundOrder(3, 1) == std::vector<std::size_t>{2, 1, 0}, "odd rounds run backward");
    const char* plain[]{"t", "--capacity-report"};
    const char* five[]{"t", "--capacity-report", "--repeat", "5"};
    const char* none[]{"t"};
    require(capacityReportRounds(2, plain) == 1 && capacityReportRounds(4, five) == 5, "capacity report round counts");
    require(capacityReportRounds(1, none) == 0, "no arguments run the tests");
    for (const char* bad : {"0", "51", "x", "", "-1", "100"}) {
        const char* args[]{"t", "--capacity-report", "--repeat", bad};
        require(capacityReportRounds(4, args) == -1, "bad round counts are refused");
    }
    const char* missing[]{"t", "--capacity-report", "--repeat"};
    const char* other[]{"t", "--capacity-report", "--again", "5"};
    require(capacityReportRounds(3, missing) == -1 && capacityReportRounds(4, other) == -1, "bad report options are refused");
}

// T1-04 D32: the streamed workload the device tool times. Here the engine's streams are served on the
// calling thread, as a render's are, so the result does not depend on how the worker is scheduled.
struct CapacityStreamFile final : alien::DiskAudioFile {
    explicit CapacityStreamFile(bool readable) : DiskAudioFile(48000, 1, 4 * 48000), readable(readable) {}
    struct Reader final : alien::DiskAudioReader {
        explicit Reader(bool readable) : readable(readable) {}
        bool read(std::int64_t start, float* left, float*, int count) override {
            if (!readable || start < 0) return false;
            for (int i = 0; i < count; ++i) left[i] = 0.1f;   // what the in-memory capacity clip holds
            return true;
        }
        bool readable;
    };
    std::unique_ptr<alien::DiskAudioReader> open() const override { return std::make_unique<Reader>(readable); }
    bool readable;
};

static void streamedCapacityWorkload() {
    const auto cases = alien::capacity::cases(16);
    const auto streamed = std::find_if(cases.begin(), cases.end(), [](const alien::capacity::Case& c) { return c.kind == 9; });
    require(streamed != cases.end() && streamed->deviceOnly && streamed->tracks == 16 && streamed->occurrences == 16,
            "the streamed workload is a device-only row where 16 tracks play");
    // D35 adds the disk-recording row, which a writer cannot keep up with offline either, and D36 the VST3
    // row, which this build cannot host.
    for (const auto& c : cases)
        require(c.deviceOnly == (c.kind == 9 || c.kind == 12 || c.kind == 13 || c.kind == 14), "only the streamed, disk-recording and VST3 rows are device-only");
    alien::capacity::Media media;
    {
        alien::capacity::Rig rig;
        require(alien::capacity::configure(rig, *streamed, media) != nullptr, "the streamed row refuses to run without a streamed clip");
    }
    const auto play = [&](bool readable, double& energy, bool& started) {
        auto clip = std::make_shared<alien::SessionAudioClip>();
        auto file = std::make_shared<CapacityStreamFile>(readable);
        clip->sampleRate = file->sampleRate; clip->channels = file->channels;
        clip->frames = static_cast<std::size_t>(file->frames); clip->streamSource = file;
        require(clip->valid() && clip->streamed() && clip->decodedBytes() == 0, "the capacity stream is a streamed clip");
        media.streamed = clip;
        auto rig = std::make_unique<alien::capacity::Rig>();
        rig->engine.renderStreamsDeterministically();
        require(alien::capacity::configure(*rig, *streamed, media) == nullptr, "the streamed row is set up");
        require(!alien::capacity::started(*rig, *streamed), "nothing has started before the transport runs");
        rig->engine.playing.store(true);
        std::array<float, 256> left{}, right{}; float* outputs[]{left.data(), right.data()};
        energy = 0;
        for (int block = 0; block < 375; ++block) {   // 2 s at 48 kHz
            rig->engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 256, {});
            for (int n = 0; n < 256; ++n) energy += left[n] * left[n] + right[n] * right[n];
        }
        started = alien::capacity::started(*rig, *streamed);
        const char* result = alien::capacity::stillPlaying(*rig, *streamed);
        rig.reset();
        media.streamed.reset();
        return result;
    };
    double energy = 0;
    bool started = false;
    const char* result = play(true, energy, started);
    require(started && result == nullptr && energy > 0, "16 streamed clips start and play through without running dry");
    result = play(false, energy, started);
    // The engine still launches a clip whose stream fails (it plays silence and counts the failure, D12),
    // so the row is refused by the failure count, not by a clip that never started.
    require(started && energy == 0 && result != nullptr && std::string_view(result) == "capacity streams are read without failures",
            "a stream that cannot be read is silent, and fails the row as a read failure");
}

// T1-04 D33: the test signal the report plays into the input-monitoring row, on inputs 1 and 2.
struct CapacityInput {
    std::array<float, 1024> left{}, right{};
    CapacityInput() {
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = 0.05f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 330.0 * static_cast<double>(i) / 48000.0));
            right[i] = -left[i];
        }
    }
    const float* channels[2]{left.data(), right.data()};
};

static void inputMonitoringCapacityWorkload() {
    const auto cases = alien::capacity::cases(16);
    const auto monitoring = std::find_if(cases.begin(), cases.end(), [](const alien::capacity::Case& c) { return alien::capacity::monitorsInput(c); });
    require(monitoring != cases.end() && !monitoring->deviceOnly && monitoring->occurrences == 16,
            "the input-monitoring row is timed offline too, with 16 tracks monitoring");
    const alien::capacity::Media media;
    const CapacityInput input;
    const auto play = [&](bool withInput, double& energy) {
        auto rig = std::make_unique<alien::capacity::Rig>();
        require(alien::capacity::configure(*rig, *monitoring, media) == nullptr, "the input-monitoring row is set up");
        for (int t = 0; t < 16; ++t) {
            const auto& track = rig->engine.tracks[static_cast<std::size_t>(t)];
            require(track.monitor.load() == static_cast<int>(alien::InputMonitor::always) && !track.armed.load()
                    && track.input.load() == 0 && track.stereoInput.load(), "every track monitors inputs 1-2 without being armed");
        }
        require(alien::capacity::started(*rig, *monitoring), "monitoring has nothing to wait for");
        rig->engine.playing.store(true);
        std::array<float, 256> left{}, right{}; float* outputs[]{left.data(), right.data()};
        energy = 0;
        for (int block = 0; block < 64; ++block) {
            rig->engine.audioDeviceIOCallbackWithContext(withInput ? input.channels : nullptr, withInput ? 2 : 0, outputs, 2, 256, {});
            for (int n = 0; n < 256; ++n) energy += left[n] * left[n] + right[n] * right[n];
        }
        return alien::capacity::stillPlaying(*rig, *monitoring);
    };
    double energy = 0;
    require(play(true, energy) == nullptr && energy > 0, "16 tracks play their input through their strips");
    const char* missing = play(false, energy);
    require(missing != nullptr && std::string_view(missing) == "capacity input reaches every monitoring track" && energy == 0,
            "without an input the row is silent and fails");
}

// T1-04 D34: the recording row. 16 armed tracks record the test signal into a Song take, each into its own queue.
static void recordingCapacityWorkload() {
    const auto cases = alien::capacity::cases(16);
    const auto recording = std::find_if(cases.begin(), cases.end(), [](const alien::capacity::Case& c) { return c.kind == 11; });
    require(recording != cases.end() && !recording->deviceOnly && recording->occurrences == 16 && alien::capacity::monitorsInput(*recording),
            "the recording row is timed offline, with 16 tracks recording an input");
    const alien::capacity::Media media;
    const CapacityInput input;
    // Plays `blocks` of 256 frames, emptying the queues after each one when `drain` is set.
    // `deviceStart`: the engine is prepared again between setting up and starting, as attaching it to a
    // device does in AlienDeviceTiming.
    const auto play = [&](int blocks, bool drain, std::uint64_t& recorded, bool deviceStart = false) {
        auto rig = std::make_unique<alien::capacity::Rig>();
        require(alien::capacity::configure(*rig, *recording, media) == nullptr && rig->takes.size() == 16, "the recording row is set up");
        if (deviceStart) rig->engine.prepare(48000.0);
        for (int t = 0; t < 16; ++t) {
            const auto& track = rig->engine.tracks[static_cast<std::size_t>(t)];
            require(track.armed.load() && track.input.load() == 0 && track.stereoInput.load()
                    && rig->engine.songTake->sinks[static_cast<std::size_t>(t)].load() == rig->takes[static_cast<std::size_t>(t)].get(),
                    "every track is armed on inputs 1-2 and records into its own queue");
        }
        require(!alien::capacity::started(*rig, *recording), "the take has not started before the first callback");
        alien::capacity::begin(*rig, *recording);
        std::array<float, 256> left{}, right{}; float* outputs[]{left.data(), right.data()};
        for (int block = 0; block < blocks; ++block) {
            rig->engine.audioDeviceIOCallbackWithContext(input.channels, 2, outputs, 2, 256, {});
            if (block == 0) require(alien::capacity::started(*rig, *recording), "the first callback starts the take");
            if (drain) rig->drainTakes();
        }
        recorded = rig->takes.front()->frames.load();
        for (const auto& take : rig->takes) require(take->frames.load() == recorded, "every track recorded the same frames");
        return alien::capacity::stillPlaying(*rig, *recording);
    };
    std::uint64_t recorded = 0;
    // The take begins in the first callback, so it holds all of it or all but part of that block.
    require(play(1200, true, recorded) == nullptr && recorded >= 1199u * 256u && recorded <= 1200u * 256u,
            "16 tracks record 1,200 blocks (6.4 s) without a gap while the queues are emptied");
    // Setting up asks for nothing that a device start would refuse: the take still starts and records.
    require(play(1200, true, recorded, true) == nullptr && recorded >= 1199u * 256u,
            "a take begun after the engine is prepared again (a device start) records every track");
    const char* overran = play(1200, false, recorded);
    require(overran != nullptr && std::string_view(overran) == "capacity takes never overrun their queues"
            && recorded == alien::RecordingQueue::defaultCapacity,
            "a queue nobody empties fills up, and the row fails as an overrun");
}

// T1-04 D35: the disk-recording row, which the device tool times. Here it records 200 blocks (well
// inside a take's queue, so the writers cannot fall behind however fast the blocks run) and checks that
// the app's recording writer turns them into 16 finished files.
static void diskRecordingCapacityWorkload() {
    const auto cases = alien::capacity::cases(16);
    const auto disk = std::find_if(cases.begin(), cases.end(), [](const alien::capacity::Case& c) { return c.kind == 12; });
    require(disk != cases.end() && disk->deviceOnly && alien::capacity::records(*disk) && alien::capacity::monitorsInput(*disk),
            "the disk-recording row is a device-only recording row");
    alien::capacity::Media media;
    {
        alien::capacity::Rig rig;
        require(alien::capacity::configure(rig, *disk, media) != nullptr, "the disk-recording row needs a folder to record into");
    }
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("RackIntegrationTests takes", {}, false);
    require(folder.createDirectory().wasOk(), "a folder for the takes");
    media.recordingFolder = folder;
    const CapacityInput input;
    {
        auto rig = std::make_unique<alien::capacity::Rig>();
        require(alien::capacity::configure(*rig, *disk, media) == nullptr && rig->diskTakes.size() == 16 && rig->takes.empty(),
                "every track records to its own file");
        alien::capacity::begin(*rig, *disk);
        std::array<float, 256> left{}, right{}; float* outputs[]{left.data(), right.data()};
        for (int block = 0; block < 200; ++block) rig->engine.audioDeviceIOCallbackWithContext(input.channels, 2, outputs, 2, 256, {});
        const auto writing = [&] {
            return std::all_of(rig->diskTakes.begin(), rig->diskTakes.end(), [](const auto& t) { return t->writtenFrames.load() > 0; });
        };
        for (int waited = 0; !writing() && waited < 2000; ++waited) juce::Thread::sleep(1);
        require(alien::capacity::stillPlaying(*rig, *disk) == nullptr, "16 tracks record while their writers keep up");
        const auto recorded = rig->diskTakes.front()->frames.load();
        require(recorded >= 199u * 256u && recorded <= 200u * 256u, "the take holds the blocks it was given");
        require(rig->finishDiskTakes() == nullptr, "every take is finished with all it recorded written");
    }
    const auto files = folder.findChildFiles(juce::File::findFiles, false, "*.wav");
    require(files.size() == 16, "16 WAV files are left, and nothing partial");
    for (const auto& file : files) require(file.getSize() > 44, "each file holds its take");
    require(alien::RecordingFile::unfinished(folder.getChildFile("Recovery")).isEmpty(), "no recovery journal is left behind");
    require(folder.deleteRecursively(), "the takes are removed");
}

// T1-04 D36: the VST3 row's wiring, with the stock EQ standing in for the plugin the device tool loads
// (this build hosts no VST3): one instance per playing track, prepared, playing, and no fault.
// `tracks`: 16, or (D38) the compiled maximum, whose full-size row plays every track.
static void pluginEffectCapacityWorkload(int tracks) {
    const auto cases = alien::capacity::cases(alien::maxSessionTracks);
    const auto row = std::find_if(cases.begin(), cases.end(), [tracks](const alien::capacity::Case& c) { return c.kind == 13 && c.tracks == tracks; });
    require(row != cases.end() && row->deviceOnly && alien::capacity::playsMidi(*row) && row->occurrences == tracks,
            "the VST3 row is a device-only row on which every track plays MIDI");
    alien::capacity::Media media;
    {
        alien::capacity::Rig rig;
        require(alien::capacity::configure(rig, *row, media) != nullptr, "the VST3 row needs a plugin to load");
    }
    int made = 0;
    media.effectName = "Stand-in effect";
    media.makeEffect = [&made]() -> std::unique_ptr<juce::AudioProcessor> { ++made; return alien::stock::create(alien::stock::catalog[0].id); };
    auto rig = std::make_unique<alien::capacity::Rig>();
    require(alien::capacity::configure(*rig, *row, media) == nullptr && made == tracks, "one instance is made for each playing track");
    for (int t = 0; t < tracks; ++t) {
        const auto& rack = rig->engine.plugins->racks[static_cast<std::size_t>(t)];
        require(rack.effectCount == 1 && rack.effects[0].processor && rack.effects[0].prepared && rack.effects[0].name == "Stand-in effect",
                "each playing track has its own prepared instance in its first FX slot");
    }
    alien::capacity::begin(*rig, *row);
    std::array<float, 256> left{}, right{}; float* outputs[]{left.data(), right.data()};
    double energy = 0;
    for (int block = 0; block < 64; ++block) {
        rig->engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 256, {});
        for (int n = 0; n < 256; ++n) energy += left[n] * left[n] + right[n] * right[n];
    }
    require(energy > 0 && alien::capacity::stillPlaying(*rig, *row) == nullptr, "every track plays through its effect without a fault");
    media.makeEffect = [] { return std::unique_ptr<juce::AudioProcessor>(); };
    alien::capacity::Rig refused;
    require(alien::capacity::configure(refused, *row, media) != nullptr, "a plugin that cannot be made refuses the row");
}

// T1-04 D37: stands in for the VST3 instrument the device tool loads. It sounds while it holds a note, and
// counts the notes it was given and the ones it still holds, so a note left on after the transport stops shows.
struct StandInInstrument final : juce::AudioProcessor {
    StandInInstrument() : juce::AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo())) {}
    const juce::String getName() const override { return "Stand-in instrument"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override { return true; }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        for (const auto meta : midi) {
            const auto m = meta.getMessage();
            if (m.isNoteOn()) { held[static_cast<std::size_t>(m.getNoteNumber())] = true; ++noteOns; }
            else if (m.isNoteOff()) held[static_cast<std::size_t>(m.getNoteNumber())] = false;
            else if (m.isAllNotesOff() || m.isAllSoundOff()) held.fill(false);
        }
        const float level = holding() > 0 ? 0.05f : 0.0f;
        for (int c = 0; c < buffer.getNumChannels(); ++c) juce::FloatVectorOperations::fill(buffer.getWritePointer(c), level, buffer.getNumSamples());
    }
    int holding() const { return static_cast<int>(std::count(held.begin(), held.end(), true)); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    std::array<bool, 128> held{};
    int noteOns{};
};

static void pluginInstrumentCapacityWorkload(int tracks) {
    const auto cases = alien::capacity::cases(alien::maxSessionTracks);
    const auto row = std::find_if(cases.begin(), cases.end(), [tracks](const alien::capacity::Case& c) { return c.kind == 14 && c.tracks == tracks; });
    require(row != cases.end() && row->deviceOnly && alien::capacity::playsMidi(*row) && row->occurrences == tracks,
            "the VST3 instrument row is a device-only row on which every track plays MIDI");
    alien::capacity::Media media;
    {
        alien::capacity::Rig rig;
        require(alien::capacity::configure(rig, *row, media) != nullptr, "the VST3 instrument row needs a plugin to load");
    }
    std::vector<StandInInstrument*> made;
    media.instrumentName = "Stand-in instrument";
    media.makeInstrument = [&made]() -> std::unique_ptr<juce::AudioProcessor> {
        auto instance = std::make_unique<StandInInstrument>(); made.push_back(instance.get()); return instance;
    };
    auto rig = std::make_unique<alien::capacity::Rig>();
    require(alien::capacity::configure(*rig, *row, media) == nullptr && made.size() == static_cast<std::size_t>(tracks),
            "one instrument is made for each playing track");
    for (int t = 0; t < tracks; ++t) {
        const auto& rack = rig->engine.plugins->racks[static_cast<std::size_t>(t)];
        require(rack.instrumentAssigned && rack.instrument.prepared && rack.instrument.processor.get() == made[static_cast<std::size_t>(t)]
                    && rack.instrument.name == "Stand-in instrument" && rack.effectCount == 0,
                "each playing track plays its own prepared instrument, with no effect");
    }
    alien::capacity::begin(*rig, *row);
    std::array<float, 256> left{}, right{}; float* outputs[]{left.data(), right.data()};
    const auto render = [&](int blocks) {
        double energy = 0;
        for (int block = 0; block < blocks; ++block) {
            rig->engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 256, {});
            for (int n = 0; n < 256; ++n) energy += left[n] * left[n] + right[n] * right[n];
        }
        return energy;
    };
    const double playing = render(64);
    require(playing > 0 && alien::capacity::stillPlaying(*rig, *row) == nullptr, "every track plays its instrument without a fault");
    for (const auto* instrument : made)
        require(instrument->noteOns >= 3 && instrument->holding() == 3, "every instrument is given the clip's chord and holds it");
    // The built-in synth is not played as well: the instrument is all a track sounds.
    rig->engine.playing.store(false);
    const double stopped = render(32);
    for (const auto* instrument : made) require(instrument->holding() == 0, "stopping the transport leaves no instrument holding a note");
    require(stopped < playing * 0.01, "stopped instruments fall silent");
    made.clear();
    rig.reset();
    media.makeInstrument = [] { return std::unique_ptr<juce::AudioProcessor>(); };
    alien::capacity::Rig refused;
    require(alien::capacity::configure(refused, *row, media) != nullptr, "an instrument that cannot be made refuses the row");
}

// T1-04 D38: in a build with more than 16 tracks, every row that gives each of its 16 tracks the same
// work has a row giving all of the build's tracks that work, device-only exactly when the 16-track row is,
// so a larger build is timed on a device doing everything the 16-track rows do. Checked for a 32-track
// list whatever the build, since the list does not depend on it.
static void fullSizeCapacityRows() {
    const auto small = alien::capacity::cases(16), big = alien::capacity::cases(32);
    require(big.size() > small.size(), "a 32-track list has full-size rows");
    for (const auto& s : small) {
        if (s.tracks != 16 || s.occurrences != 16) continue;   // fixed amounts of work (one track, four Song lanes)
        const auto twin = std::find_if(big.begin(), big.end(), [&](const alien::capacity::Case& b) {
            return b.kind == s.kind && b.tracks == 32 && b.occurrences == 32;
        });
        require(twin != big.end(), "every per-track row has a full-size row");
        require(twin->deviceOnly == s.deviceOnly, "a full-size row is device-only exactly when its 16-track row is");
    }
    // The 16-track rows keep their numbers in a larger build; only the closing row (the clip note limit),
    // which is appended after the full-size rows, moves to the end of the longer list.
    for (std::size_t i = 0; i + 1 < small.size(); ++i)
        require(std::string(big[i].name) == small[i].name, "the 16-track rows keep their numbers in a larger build");
    require(std::string(big.back().name) == small.back().name, "and the closing row stays last");
}

// Audit item D: the rows that time fast macro LFOs and a busy Channel Rack. Each plays, is heard and keeps
// playing, and allocates nothing in its callbacks. A fast-LFO row moves its mapped parameters inside one
// device block; a slow one holds one value for the block.
static void baselineCapacityRows() {
    const auto rows = alien::capacity::baselineCases();
    require(rows.size() == 5, "five baseline rows: slow, one fast and eight fast LFOs, a synth rack and a sample rack");
    const alien::capacity::Media media;
    for (const auto& c : rows) {
        auto rig = std::make_unique<alien::capacity::Rig>();
        require(alien::capacity::configure(*rig, c, media) == nullptr, "the baseline row is set up");
        alien::capacity::begin(*rig, c);
        std::array<float, 512> left{}, right{}; float* outputs[]{left.data(), right.data()};
        const auto callback = [&] { rig->engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 512, {}); };
        for (int n = 0; n < 32; ++n) callback();
        const auto before = allocationCount;
        double energy = 0;
        for (int block = 0; block < 64; ++block) {
            callback();
            for (int n = 0; n < 512; ++n) energy += left[n] * left[n] + right[n] * right[n];
        }
        require(allocationCount == before, "a baseline callback allocates nothing");
        require(energy > 0 && alien::capacity::stillPlaying(*rig, c) == nullptr, "the baseline row is heard and keeps playing");
        require(alien::capacity::lfosMoveParameters(*rig, c), "every LFO row moves what its LFOs are mapped to");
    }
}

// LIVE-04: where the callback's time goes, stage by stage. `--capacity-report --stages`, built by the
// RackStageReport target, which compiles the engine with ALIEN_STAGE_TIMING (CallbackStages.h).
#if defined(ALIEN_STAGE_TIMING)
static const char* addStock(alien::capacity::Rig& rig, int rackIndex, std::initializer_list<int> devices) {
    auto& plugins = *rig.engine.plugins;
    auto& rack = plugins.racks[static_cast<std::size_t>(rackIndex)];
    for (const int device : devices) {
        const int at = rack.effectCount;
        auto& slot = rack.effects[static_cast<std::size_t>(at)];
        slot.processor = alien::stock::create(alien::stock::catalog[static_cast<std::size_t>(device)].id);
        slot.name = alien::stock::catalog[static_cast<std::size_t>(device)].name;
        plugins.prepareSlot(slot, rackIndex, at);
        if (!slot.prepared) return "stage report stock effect";
        ++rack.effectCount;
    }
    return nullptr;
}

// Eight buses with a compressor each (tracks shared between them), four returns with a reverb or a delay
// (every track sends to all four) and an EQ, compressor and limiter on the master.
static const char* addRouting(alien::capacity::Rig& rig, int tracks) {
    using Runtime = alien::PluginRuntime;
    auto& engine = rig.engine;
    for (int b = 0; b < alien::maxBuses; ++b) {
        engine.buses[static_cast<std::size_t>(b)].active.store(true);
        if (const char* failed = addStock(rig, Runtime::busIndex(b), {1})) return failed;
    }
    for (int r = 0; r < 4; ++r) {
        engine.returns[static_cast<std::size_t>(r)].active.store(true);
        if (const char* failed = addStock(rig, Runtime::returnIndex(r), {r % 2 ? 3 : 2})) return failed;
    }
    for (int t = 0; t < tracks; ++t) {
        auto& track = engine.tracks[static_cast<std::size_t>(t)];
        track.output.store(t % alien::maxBuses);
        for (int r = 0; r < 4; ++r) track.send[static_cast<std::size_t>(r)].store(0.5f);
    }
    if (const char* failed = addStock(rig, Runtime::masterIndex, {0, 1, 4})) return failed;
    engine.plugins->reserveAlignment();
    return nullptr;
}

static void stageReport() {
    namespace stages = alien::stages;
    struct Workload { const char* name; int kind; bool routing; };
    const Workload workloads[]{{"Transport, no clips", 0, false}, {"MIDI, built-in synth", 4, false}, {"Audio clips", 6, false},
        {"Drum tracks", 8, false}, {"MIDI + stock EQ and compressor per track", 7, false},
        {"MIDI, plug-in instrument (near-free stand-in)", 14, false},
        {"MIDI + inserts + 8 buses, 4 returns, master FX", 7, true}};
    alien::capacity::Media media;
    require(media.valid(), "capacity audio clip and drum hit");
    media.instrumentName = "Stand-in instrument";
    media.makeInstrument = []() -> std::unique_ptr<juce::AudioProcessor> { return std::make_unique<StandInInstrument>(); };
    constexpr int rounds = 3, warmUp = 32, blocks = 256;
    std::cout << "# Callback time by stage\n\n48 kHz, mean microseconds per callback over " << blocks << " callbacks, the median of "
        << rounds << " rounds. No device, no disk I/O.\n\n"
        << "| Workload | Tracks | Block | setup | sources | modulation | instruments | pads+clips | track FX | mixer | buses | returns | master | total | % of block |\n"
        << "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |\n" << std::fixed;
    for (const int frames : {64, 256}) for (const int tracks : {32, 64, 128}) for (const auto& w : workloads) {
        if (tracks > alien::maxSessionTracks) continue;
        std::array<std::vector<double>, stages::count> means;
        std::vector<double> totals;
        for (int round = 0; round < rounds; ++round) {
            auto rig = std::make_unique<alien::capacity::Rig>();
            const alien::capacity::Case c{w.name, w.kind, tracks, w.kind == 0 ? 0 : tracks};
            if (const char* failed = alien::capacity::configure(*rig, c, media)) require(false, failed);
            if (w.routing) if (const char* failed = addRouting(*rig, tracks)) require(false, failed);
            alien::capacity::begin(*rig, c);
            std::array<float, 1024> left{}, right{}; float* outputs[]{left.data(), right.data()};
            const auto callback = [&] { rig->engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, frames, {}); };
            for (int n = 0; n < warmUp; ++n) callback();
            stages::totals.microseconds.fill(0.0);
            double energy = 0;
            for (int n = 0; n < blocks; ++n) {
                callback();
                for (int i = 0; i < frames; ++i) energy += left[i] * left[i] + right[i] * right[i];
            }
            require(w.kind == 0 || energy > 0, "stage workload is audible");
            if (const char* failed = alien::capacity::stillPlaying(*rig, c)) require(false, failed);
            double total = 0;
            for (std::size_t s = 0; s < stages::count; ++s) {
                means[s].push_back(stages::totals.microseconds[s] / blocks);
                total += stages::totals.microseconds[s] / blocks;
            }
            totals.push_back(total);
        }
        std::cout << "| " << w.name << " | " << tracks << " | " << frames << " |" << std::setprecision(0);
        for (const auto& stage : means) std::cout << ' ' << medianOf(stage) << " |";
        std::cout << ' ' << medianOf(totals) << " | " << std::setprecision(1) << medianOf(totals) / (frames * 1.0e6 / 48000.0) * 100.0
            << " |" << std::endl;
    }
}
#endif

static void capacityReport(int rounds) {
    const int full = alien::maxSessionTracks;
    // LIVE-04: ALIEN_CAPACITY_HEAP_ONLY prints the engine's heap at 4, 32, 128 and every track in use, and stops.
    if (std::getenv("ALIEN_CAPACITY_HEAP_ONLY") != nullptr) {
        for (const int count : {4, 32, 128, full}) {
            if (count > full) continue;
            const auto before = allocatedBytes;
            reportLargeAllocations = count == 4;   // names the fixed allocations once
            auto engine = std::make_unique<ToneEngine>();
            engine->prepare(48000.0);
            engine->setActiveTracks(count);
            reportLargeAllocations = false;
            std::cout << "Engine heap with " << count << " tracks in use: " << (allocatedBytes - before) / 1048576.0 << " MiB" << std::endl;
        }
        return;
    }
    {
        const auto before = allocatedBytes;
        auto engine = std::make_unique<ToneEngine>();
        const auto constructed = allocatedBytes - before;
        engine->prepare(48000.0);
        const auto prepared = allocatedBytes - before;
        engine->setActiveTracks(full);   // every slot's stream voices (T1-04 D: reserved as a project grows)
        const auto everySlot = allocatedBytes - before;
        std::cout << "# Shared playback capacity\n\n"
            << "Compiled limits: " << full << " Session tracks, " << alien::maxSessionScenes << " scenes.\n\n"
            << "| Engine heap (C++ new, cumulative) | Bytes | MiB |\n| --- | ---: | ---: |\n" << std::fixed << std::setprecision(3)
            << "| sizeof(ToneEngine) (inline object only) | " << sizeof(ToneEngine) << " | " << sizeof(ToneEngine) / 1048576.0 << " |\n"
            << "| Constructed ToneEngine (incl. object) | " << constructed << " | " << constructed / 1048576.0 << " |\n"
            << "| After prepare(48 kHz) | " << prepared << " | " << prepared / 1048576.0 << " |\n"
            << "| After setActiveTracks(" << full << ") | " << everySlot << " | " << everySlot / 1048576.0 << " |\n\n"
            << "Cumulative bytes requested from operator new; frees and std::vector growth during prepare are not subtracted.\n"
            << "Excludes plugins, media, Song/rack snapshots, document/history, UI and allocator overhead.\n"
            << "A new engine holds stream voices and note state for the default project's tracks; a project reserves more as it grows.\n"
            << "Sample preview audio is reserved by the first preview, not counted here.\n\n";
    }
    std::cout << "# Shared playback callback baseline\n\n"
        << "48 kHz, 120 BPM; stock synth preset 9; no device or disk I/O; no plugins except where a row names them.\n"
        << "Tracks in use are stated per row; default four returns; warm-up 32 blocks, measured 256 blocks.\n"
        << "Session rack cases use three held notes per occurrence (loop 16 steps).\n"
        << "Song case uses four overlapping lanes of that same source.\n"
        << "T1-04 D22 rows: loaded versus playing (one playing track among all in use), sends at 0.5 to returns A-D,\n"
        << "in-memory Session audio clips (one shared 8 s mono clip, no streaming), and the stock EQ and compressor\n"
        << "on every playing track's FX rack (prepared before timing).\n"
        << "T1-04 D33 row: every track monitors inputs 1-2 (monitor \"always\", not armed), fed a 330 Hz test signal.\n"
        << "T1-04 D34 row: every track armed on inputs 1-2 records that signal into a Song take, one queue each,\n"
        << "emptied between callbacks outside the timing (the app's recording thread empties them).\n"
        << "Streamed audio (D32) is timed only on a device, by AlienDeviceTiming.\n"
        << "Times include the whole callback; p95/max are observations, not real-time guarantees.\n"
        << "Output energy is the sum of squared output samples over the measured blocks, printed exactly, so two\n"
        << "builds can be shown to render the same audio (T1-04 D23).\n\n"
        << "| Workload | Tracks in use | Block frames | p50 us | p95 us | max us | p95 / block budget % | Callback allocations | Output energy |\n"
        << "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |\n" << std::fixed << std::setprecision(2);
    // T1-04 D31: the workloads live in CapacityWorkloads.h, shared with the real-device timing tool.
    using Case = alien::capacity::Case;
    auto cases = alien::capacity::cases(full);
    // T1-04 D32: a row only a device can pace (the disk stream) is timed by AlienDeviceTiming alone.
    std::erase_if(cases, [](const Case& c) { return c.deviceOnly; });
    const alien::capacity::Media media;
    require(media.valid(), "capacity audio clip and drum hit");
    struct Run { std::array<double, 256> times{}; std::size_t allocations = 0; double energy = 0; };
    const auto measure = [&](const Case& c, int frames) {
        Run run;
        auto rig = std::make_unique<alien::capacity::Rig>();
        if (const char* failed = alien::capacity::configure(*rig, c, media)) require(false, failed);
        alien::capacity::begin(*rig, c);
        std::array<float, 1024> left{}, right{}; float* outputs[]{left.data(), right.data()};
        // D33: the input-monitoring row is given a test signal on two inputs; every other row none.
        static const CapacityInput input;
        const bool inputs = alien::capacity::monitorsInput(c);
        const auto callback = [&] {
            rig->engine.audioDeviceIOCallbackWithContext(inputs ? input.channels : nullptr, inputs ? 2 : 0, outputs, 2, frames, {});
        };
        // D34: a recording row's queues are emptied between callbacks, outside the timing, as the app's
        // recording thread empties them; for every other row there is nothing to empty.
        for (int n = 0; n < 32; ++n) { callback(); rig->drainTakes(); }
        auto& times = run.times; auto& energy = run.energy; const auto before = allocationCount;
        for (auto& elapsed : times) {
            const auto start = std::chrono::steady_clock::now(); callback();
            elapsed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
            rig->drainTakes();
            for (int n = 0; n < frames; ++n) {
                require(std::isfinite(left[n]) && std::isfinite(right[n]), "capacity finite output");
                energy += left[n] * left[n] + right[n] * right[n];
            }
        }
        const auto allocations = run.allocations = allocationCount - before;
        require(allocations == 0, "capacity callbacks allocate nothing");
        require(c.kind == 0 || energy > 0, "capacity workload is audible");
        if (const char* failed = alien::capacity::stillPlaying(*rig, c)) require(false, failed);
        std::sort(times.begin(), times.end());
        return run;
    };
    const std::array<int, 3> blockSizes{64, 256, 1024};
    const auto budget = [](int frames) { return frames * 1.0e6 / 48000.0; };
    if (rounds == 1) {
        for (const auto& c : cases) for (int frames : blockSizes) {
            const auto run = measure(c, frames); const auto& times = run.times;
            std::cout << "| " << c.name << " | " << c.tracks << " | " << frames << " | " << times[128] << " | " << times[243]
                << " | " << times.back() << " | " << times[243] / budget(frames) * 100.0 << " | " << run.allocations << " | "
                << std::defaultfloat << std::setprecision(17) << run.energy << std::fixed << std::setprecision(2) << " |\n";
        }
        return;
    }

    // T1-04 D24: every row measured `rounds` times, rounds interleaved across the rows (alternating
    // direction), so that drift during a run falls on every row alike and the spread can be seen.
    struct Cell { std::size_t c; int frames; std::vector<double> p50, p95; double energy = -1; };
    std::vector<Cell> cells;
    for (std::size_t c = 0; c < cases.size(); ++c) for (int frames : blockSizes) cells.push_back({c, frames, {}, {}});
    for (int round = 0; round < rounds; ++round)
        for (auto i : capacityRoundOrder(cells.size(), round)) {
            auto& cell = cells[i];
            const auto run = measure(cases[cell.c], cell.frames);
            cell.p50.push_back(run.times[128]); cell.p95.push_back(run.times[243]);
            // The engine is deterministic: every round of a row must render exactly the same audio.
            require(cell.energy < 0 || cell.energy == run.energy, "capacity rounds render identical audio");
            cell.energy = run.energy;
        }
    std::cout << "\nEach row above was measured " << rounds << " times; the rounds are interleaved across rows, alternating\n"
        << "direction. The table gives the median over rounds of each round's p50 and p95, and their range.\n"
        << "Every round of a row rendered identical output energy and made zero callback allocations.\n\n"
        << "| Workload | Tracks in use | Block frames | p50 us, median | p50 us, range | p95 us, median | p95 us, range | median p95 / block budget % |\n"
        << "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |\n";
    for (const auto& cell : cells) {
        const auto& c = cases[cell.c];
        const auto [p50lo, p50hi] = std::minmax_element(cell.p50.begin(), cell.p50.end());
        const auto [p95lo, p95hi] = std::minmax_element(cell.p95.begin(), cell.p95.end());
        std::cout << "| " << c.name << " | " << c.tracks << " | " << cell.frames << " | " << medianOf(cell.p50) << " | "
            << *p50lo << " - " << *p50hi << " | " << medianOf(cell.p95) << " | " << *p95lo << " - " << *p95hi << " | "
            << medianOf(cell.p95) / budget(cell.frames) * 100.0 << " |\n";
    }
    if (full <= 16) return;
    // From 16 tracks in use to all of them: the same workload with every extra track doing the same work.
    std::cout << "\n| Workload (16 tracks, then " << full << ") | Block frames | 16 tracks, median p50 us | " << full
        << " tracks, median p50 us | Ratio | us per added track |\n| --- | ---: | ---: | ---: | ---: | ---: |\n";
    for (const auto& big : cells) {
        const auto& b = cases[big.c];
        if (b.tracks != full) continue;
        for (const auto& small : cells) {
            const auto& s = cases[small.c];
            const bool sameWork = s.kind == b.kind && s.tracks == 16 && small.frames == big.frames
                && (b.occurrences == b.tracks ? s.occurrences == s.tracks : s.occurrences == b.occurrences);
            if (!sameWork) continue;
            const auto lo = medianOf(small.p50), hi = medianOf(big.p50);
            std::cout << "| " << b.name << " | " << big.frames << " | " << lo << " | " << hi << " | " << hi / lo << " | "
                << (hi - lo) / (full - 16) << " |\n";
        }
    }
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--capacity-report" && std::string_view(argv[2]) == "--stages") {
#if defined(ALIEN_STAGE_TIMING)
        stageReport(); return 0;
#else
        std::cerr << "the stage table needs the timing build: build and run RackStageReport\n"; return 2;
#endif
    }
    if (const int rounds = capacityReportRounds(argc, argv); rounds != 0) {
        if (rounds < 0) { std::cerr << "usage: RackIntegrationTests --capacity-report [--repeat 1-50]\n"; return 2; }
        capacityReport(rounds); return 0;
    }

    capacityHelpers();
    streamedCapacityWorkload();
    inputMonitoringCapacityWorkload();
    recordingCapacityWorkload();
    diskRecordingCapacityWorkload();
    pluginEffectCapacityWorkload(16);
    pluginInstrumentCapacityWorkload(16);
    fullSizeCapacityRows();
    baselineCapacityRows();
    // D38: the plugin rows at the compiled maximum, in a larger build (CI's 32/64 build).
    if (alien::maxSessionTracks > 16) {
        pluginEffectCapacityWorkload(alien::maxSessionTracks);
        pluginInstrumentCapacityWorkload(alien::maxSessionTracks);
    }

    callbackDeadlineCoversTheWholeCallback();
    performLaunches();
    overlappingPerformCallback();
    timelineOverlapLifecycle();
    stableSongBindingAcrossBankReorder();
    synthCallback();
    rackPortamentoCallback();
    melodicCallback();
    songTriggerConditions();
    silentInEveryOtherMode();
    patternModePlaysTheSelectedPattern();
    stoppingAndLeavingModeFadeOut();
    trackRoutingUsesTheMixerStrip();
    previewsSoundEvenWhenStopped();
    liveSnapshotSwapsAndAllocations();
    legacyStepSequencerStillWorks();
    leftAndRightStayApart();
    previewsHonourPanicAndChannel();
    rackPanicsAndRewinds();
    timingFollowsTempoAndRate();
    tracksThatAreNotInUseFallBackToTheMaster();
    tabsChooseTheEngineMode();
    std::cout << "RackIntegrationTests passed\n";
}
