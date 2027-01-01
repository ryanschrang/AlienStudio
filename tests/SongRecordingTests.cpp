#include "ProjectController.h"
#include "CommandEngine.h"
#include "PlaceSongClipFixture.h"
#include "SongRecording.h"
#include "ViewModes.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <tuple>
#include <vector>

// Song-view audio takes (REC-02): where a take lands on the timeline, what the engine captures (count-in,
// punch range, loop wrap, stop) through the real device callback, and the controller turning a take into
// clips in one undo step. No audio device or window is needed: input is a ramp fed to the callback.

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
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

namespace {

constexpr double rate = 48000.0;
constexpr double perSample = 16.0 * 120.0 / rate;   // ticks per sample at 120 BPM: 0.04
constexpr long long samplesPerBar = 96000;           // 3840 ticks

bool closeTo(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }
// The input every test feeds: sample n of the device's channel c is the ramp value ramp(n, c).
float ramp(long long n, int c) { return static_cast<float>((n % 400000) * 2.0e-6) * (c == 0 ? 1.0f : -1.0f); }

// --- Placement --------------------------------------------------------------------------------------

void placementTests() {
    using alien::placeTake;
    auto p = placeTake(0.0, 48000, rate, 120, 0.0);
    require(p.valid && p.start == 0 && p.length == 1920 && p.audioOffset == 0.0, "a take from the song's start lasts as long as it was recorded");
    p = placeTake(3840.0, 48000, rate, 120, 480.0);   // 10 ms of latency = 19.2 ticks
    require(p.valid && p.start == 3821 && p.length == 1920 - 1, "latency moves the take earlier, onto the next whole tick");
    require(closeTo(p.audioOffset, 0.2 / perSample / rate, 1.0e-9), "and skips the part of the audio before that tick");
    p = placeTake(0.0, 48000, rate, 120, 480.0);
    require(p.valid && p.start == 0 && p.length == 1900 && closeTo(p.audioOffset, 0.01, 1.0e-9),
            "a take cannot start before the song: the early audio is skipped instead");
    p = placeTake(1920.0, 96000, rate, 120, 480.0, 1920, 3840);
    require(p.valid && p.start == 1920 && closeTo(p.audioOffset, 0.01, 1.0e-9), "with punch the take starts at the punch-in");
    require(p.length == 1920, "and ends at the punch-out");
    p = placeTake(1920.0, 48000, rate, 120, -480.0);   // a negative offset moves the take later
    require(p.valid && p.start == 1940 && closeTo(p.audioOffset, 0.8 / perSample / rate, 1.0e-9), "a negative offset moves the take later");
    require(!placeTake(-1.0, 4800, rate, 120, 0).valid, "nothing captured: no placement");
    require(!placeTake(0.0, 0, rate, 120, 0).valid && !placeTake(0.0, 10, rate, 120, 0).valid, "no frames, or less than a tick: no placement");
    require(!placeTake(0.0, 4800, 0.0, 120, 0).valid && !placeTake(0.0, 4800, rate, 0, 0).valid, "an invalid rate or tempo: no placement");
    // On a song with tempo changes the latency and the take's length are real time.
    const std::vector<alien::timeline::TempoChange> none, slower{{3840, 60.0}};
    const alien::timeline::TempoMap steady{none, 120.0}, map{slower, 120.0};
    for (const auto& [first, frames, latency] : {std::tuple{0.0, 48000ull, 0.0}, std::tuple{3840.0, 48000ull, 480.0},
                                                  std::tuple{1920.0, 48000ull, -480.0}, std::tuple{0.0, 48000ull, 480.0}}) {
        const auto old = placeTake(first, frames, rate, 120, latency), mapped = placeTake(steady, first, frames, rate, latency);
        require(old.valid == mapped.valid && old.start == mapped.start && old.length == mapped.length
                && closeTo(old.audioOffset, mapped.audioOffset, 1.0e-9), "without tempo changes the map gives the same placement");
    }
    p = placeTake(map, 2880.0, 96000, rate, 0.0);   // half a second at 120 BPM, then a second and a half at 60
    require(p.valid && p.start == 2880 && p.length == 960 + 1440 && p.audioOffset == 0.0, "a take across a tempo change covers the ticks of its seconds");
    p = placeTake(map, 3888.0, 48000, rate, 4800.0);  // 0.1 s of latency reaches back across the change
    require(p.valid && p.start == 3744 && p.length == 1008 && closeTo(p.audioOffset, 0.0, 1.0e-9),
            "latency is measured along the tempo map");
    // A loop recording of two full passes of a one-bar loop and half a third, with 10 ms of latency.
    {
        const std::vector<alien::TakePass> passes{{0, 0.0}, {96000, 0.0}, {192000, 0.0}};
        const auto placed = alien::placePasses(steady, passes, 192000 + 40000, rate, 480.0, 0, -1, 0, 3840);
        require(placed.size() == 3 && placed[0].complete && placed[1].complete && !placed[2].complete, "one placement a pass; the last was cut short");
        require(placed[0].placement.valid && placed[0].placement.start == 0 && placed[0].placement.length == 3840
                && closeTo(placed[0].placement.audioOffset, 0.01, 1.0e-9),
                "the first pass fills the loop: its start skips the latency, its end takes the latency from the next pass");
        require(placed[1].placement.start == 0 && placed[1].placement.length == 3840 && closeTo(placed[1].placement.audioOffset, 2.01, 1.0e-9),
                "the second pass starts at the loop start, two seconds and the latency into the file");
        require(placed[2].placement.start == 0 && placed[2].placement.length == 1580 && closeTo(placed[2].placement.audioOffset, 4.01, 1.0e-9),
                "the last pass ends where the recording did");
        const auto punched = alien::placePasses(steady, passes, 192000 + 40000, rate, 480.0, 960, 1920, 0, 3840);
        require(punched[0].placement.start == 960 && punched[0].placement.length == 3840 - 960 && punched[2].placement.length == 1580
                && alien::placePasses(steady, passes, 50000, rate, 0.0, 0, -1, 0, 3840).size() == 1,
                "the first pass starts at the punch-in; passes that were never reached are left out");
    }
    std::cout << "PASS: take placement\n";
}

// --- The engine -----------------------------------------------------------------------------------

struct Rig {
    std::unique_ptr<ToneEngine> storage{std::make_unique<ToneEngine>()};
    ToneEngine& engine{*storage};
    std::array<float, 1024> left{}, right{}, in0{}, in1{};
    long long total = 0;   // samples rendered
    Rig(bool loop = false, std::int64_t loopStart = 0, std::int64_t loopEnd = 3840) {
        engine.prepare(rate);
        engine.bpm.store(120);
        auto song = std::make_shared<alien::ArrangementPlayback>();
        song->timeline.loopEnabled = loop; song->timeline.loopStart = loopStart; song->timeline.loopEnd = loopEnd;
        require(engine.arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(song)), "fixture: the song");
        engine.patternMode.store(alien::songMode);
        render(256);   // picks up the song
    }
    void render(long long samples, int chunk = 256) {
        while (samples > 0) {
            const int count = static_cast<int>(std::min<long long>(samples, chunk));
            for (int i = 0; i < count; ++i) { in0[static_cast<std::size_t>(i)] = ramp(total + i, 0); in1[static_cast<std::size_t>(i)] = ramp(total + i, 1); }
            const float* inputs[]{in0.data(), in1.data()};
            float* outputs[]{left.data(), right.data()};
            engine.audioDeviceIOCallbackWithContext(inputs, 2, outputs, 2, count, {});
            samples -= count; total += count;
        }
    }
    void start(alien::AudioCaptureSink& sink, int track = 0, int countIn = 0, bool punch = false,
               std::int64_t in = 0, std::int64_t out = 0, std::uint32_t take = 1) {
        alien::RecordSettings settings; settings.countInBars = countIn;
        engine.recording.apply(settings);
        engine.tracks[static_cast<std::size_t>(track)].armed.store(true);
        engine.songTake->sinks[static_cast<std::size_t>(track)].store(&sink);
        engine.songTake->punch.store(punch);
        engine.songTake->punchIn.store(in); engine.songTake->punchOut.store(out);
        engine.recording.take.store(take);
        engine.recording.audioTake.store(true);
        engine.recording.stopRequested.store(false);
        engine.recording.startRequested.store(true);
    }
    // The take's end (or refusal) event, if one arrived.
    int ended(alien::RecordEventKind* kind = nullptr) {
        alien::RecordEvent e;
        bool any = false;
        while (engine.recording.events.pop(e)) { any = true; if (kind) *kind = e.kind; }
        return any ? engine.songTake->ended.load() : -1;
    }
    void detach() {
        for (auto& sink : engine.songTake->sinks) sink.store(nullptr);
        engine.recording.audioTake.store(false);
    }
    int phase() const { return engine.recording.phase.load(); }
};

// The sink holds exactly the input from device sample `from` on.
bool holdsInputFrom(alien::AudioCapture& sink, long long from, int channels) {
    auto clip = sink.finish();
    if (!clip) return false;
    for (std::size_t i = 0; i < clip->frames; ++i) {
        if (clip->left[i] != ramp(from + static_cast<long long>(i), 0)) return false;
        if (channels == 2 && clip->right[i] != ramp(from + static_cast<long long>(i), 1)) return false;
    }
    return true;
}

void captureTests() {
    {
        Rig rig;   // no count-in: the song starts at once and every sample is recorded
        alien::AudioCapture sink(rate, 1, 5);
        rig.start(sink);
        const auto from = rig.total;
        rig.render(4800, 193);
        require(rig.engine.playing.load() && rig.phase() == alien::RecordControls::recording, "the take starts the song");
        require(sink.frames.load() == 4800 && rig.engine.songTake->frames.load() == 4800, "every played sample is captured");
        require(rig.engine.songTake->firstTick.load() == 0.0, "from the song's start");
        rig.engine.recording.stopRequested.store(true);
        rig.render(256);
        require(rig.ended() == alien::SongTakeCapture::stopped && rig.phase() == alien::RecordControls::idle, "stopping ends the take");
        require(sink.frames.load() == 4800, "nothing is captured after the stop");
        rig.detach();
        require(holdsInputFrom(sink, from, 1), "the take is the track's input, sample for sample");
    }
    {
        Rig rig;   // a one-bar count-in: recording starts on the sample where the song starts
        alien::AudioCapture sink(rate, 2, 5);
        rig.engine.tracks[0].stereoInput.store(true);
        rig.start(sink, 0, 1);
        const auto from = rig.total + samplesPerBar;
        rig.render(samplesPerBar - 100, 333);
        require(rig.phase() == alien::RecordControls::countIn && sink.frames.load() == 0 && !rig.engine.playing.load(),
                "nothing is recorded during the count-in");
        rig.render(100 + 4800, 333);
        require(sink.frames.load() == 4800 && rig.engine.songTake->firstTick.load() == 0.0, "recording begins with the song");
        rig.engine.playing.store(false);   // Stop on the transport
        rig.render(256);
        require(rig.ended() == alien::SongTakeCapture::stopped, "stopping the song ends the take");
        rig.detach();
        require(holdsInputFrom(sink, from, 2), "a stereo take holds both channels of its pair");
    }
    {
        Rig rig;   // a count-in counts the bars of the song's meter: one bar of 3/4 is three beats
        auto song = std::make_shared<alien::ArrangementPlayback>();
        require(song->timeline.setMeterChange(0, 3, 4), "fixture: 3/4");
        require(rig.engine.arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(song)), "fixture: the song in 3/4");
        rig.render(256);
        alien::AudioCapture sink(rate, 1, 5);
        rig.start(sink, 0, 1);
        rig.render(3 * 24000 - 100, 333);
        require(rig.phase() == alien::RecordControls::countIn && sink.frames.load() == 0, "still counting in after nearly three beats");
        rig.render(100 + 4800, 333);
        require(rig.phase() == alien::RecordControls::recording && sink.frames.load() == 4800, "recording begins after the third");
        rig.engine.recording.stopRequested.store(true); rig.render(256); rig.ended(); rig.detach();
    }
    {
        Rig rig;   // punch: only the range between the punch-in and the punch-out is recorded
        alien::AudioCapture sink(rate, 1, 5);
        rig.start(sink, 0, 0, true, 1920, 3840);
        const auto from = rig.total + samplesPerBar / 2;
        rig.render(samplesPerBar / 2 - 10, 256);
        require(sink.frames.load() == 0 && rig.engine.songTake->firstTick.load() < 0.0, "the pre-roll is not recorded");
        rig.render(samplesPerBar, 256);
        require(sink.frames.load() == static_cast<std::uint64_t>(samplesPerBar / 2), "the punch range is recorded");
        require(closeTo(rig.engine.songTake->firstTick.load(), 1920.0, 1.0e-6), "from the punch-in");
        require(rig.ended() == alien::SongTakeCapture::punchedOut && rig.phase() == alien::RecordControls::idle, "the take ends at the punch-out");
        require(rig.engine.playing.load(), "and the song plays on");
        rig.detach();
        require(holdsInputFrom(sink, from, 1), "the punched take is the input of that range");
    }
    {
        Rig rig(true);   // a loop without punch: the take goes on through each wrap, one pass after another
        alien::AudioCapture sink(rate, 1, 10);
        rig.start(sink);
        const auto from = rig.total;
        rig.render(2 * samplesPerBar + 5000, 256);
        const auto& take = *rig.engine.songTake;
        require(take.passes.load() == 3 && rig.phase() == alien::RecordControls::recording, "two wraps: three passes, still recording");
        require(std::llabs(static_cast<long long>(take.passFrame[1].load()) - samplesPerBar) <= 1
                && std::llabs(static_cast<long long>(take.passFrame[2].load()) - 2 * samplesPerBar) <= 1, "each pass begins where the loop wrapped");
        require(closeTo(take.passTick[1].load(), 0.0, 0.05) && closeTo(take.passTick[2].load(), 0.0, 0.05), "at the loop's start");
        require(sink.frames.load() == static_cast<std::uint64_t>(2 * samplesPerBar + 5000), "every sample of every pass is recorded");
        rig.engine.recording.stopRequested.store(true);
        rig.render(256);
        require(rig.ended() == alien::SongTakeCapture::stopped, "stopping ends the take");
        rig.detach();
        require(holdsInputFrom(sink, from, 1), "the passes are one unbroken recording of the input");
    }
    {
        Rig rig(true, 0, 240);   // the shortest loop: past the most passes a take can hold, it ends where the loop wraps
        alien::AudioCapture sink(rate, 1, 10);
        rig.start(sink);
        rig.render(6000LL * (alien::SongTakeCapture::maxPasses + 2), 256);
        require(rig.ended() == alien::SongTakeCapture::loopWrapped && rig.engine.songTake->passes.load() == alien::SongTakeCapture::maxPasses,
                "the take ends at the wrap after its last pass");
        require(std::llabs(static_cast<long long>(sink.frames.load()) - 6000LL * alien::SongTakeCapture::maxPasses) <= 1,
                "and holds every one of those passes");
        rig.detach();
    }
    {
        Rig rig;   // a jump of the playhead ends the take, so it stays one piece
        alien::AudioCapture sink(rate, 1, 5);
        rig.start(sink);
        rig.render(4800);
        rig.engine.timelineSeek.store(3840 * 4);
        rig.render(1024);
        require(sink.frames.load() == 4800 && rig.ended() == alien::SongTakeCapture::jumped, "a seek ends the take");
        rig.detach();
    }
    {
        Rig rig;   // already playing: recording starts where the song is, with no count-in
        alien::AudioCapture sink(rate, 1, 5);
        rig.engine.playing.store(true);
        rig.render(4800);
        rig.start(sink, 0, 2);
        rig.render(4800);
        require(rig.phase() == alien::RecordControls::recording && sink.frames.load() == 4800, "a take started while playing records at once");
        require(closeTo(rig.engine.songTake->firstTick.load(), 4800 * perSample, 1.0e-6), "from the playhead");
        rig.engine.recording.stopRequested.store(true); rig.render(256); rig.ended(); rig.detach();
    }
    {
        Rig rig;   // two tracks with sinks record at once, each from its own input
        alien::AudioCapture a(rate, 1, 5), b(rate, 1, 5);
        rig.engine.songTake->sinks[3].store(&b);
        rig.engine.tracks[3].input.store(1);
        rig.start(a);
        const auto from = rig.total;
        rig.render(2400);
        require(a.frames.load() == 2400 && b.frames.load() == 2400, "every armed track records the same frames");
        rig.engine.recording.stopRequested.store(true); rig.render(256); rig.ended(); rig.detach();
        auto clip = b.finish();
        bool second = clip != nullptr;
        for (std::size_t i = 0; second && i < clip->frames; ++i) second = clip->left[i] == ramp(from + static_cast<long long>(i), 1);
        require(second, "each track records its own input");
    }
    {
        Rig rig;   // capture never allocates in the callback
        alien::AudioCapture sink(rate, 2, 5);
        rig.engine.tracks[0].stereoInput.store(true);
        rig.start(sink, 0, 0, true, 0, 3840);
        rig.render(256);
        const auto before = allocationCount;
        rig.render(48000, 256);
        require(allocationCount == before, "recording a take must not allocate on the audio thread");
        rig.engine.recording.stopRequested.store(true); rig.render(256); rig.ended(); rig.detach();
    }
    std::cout << "PASS: engine capture\n";
}

void refusalTests() {
    {
        Rig rig;   // not in the Song view
        alien::AudioCapture sink(rate, 1, 5);
        rig.engine.patternMode.store(alien::sessionMode);
        rig.start(sink);
        rig.render(512);
        alien::RecordEventKind kind{};
        rig.ended(&kind);
        require(kind == alien::RecordEventKind::refused && rig.phase() == alien::RecordControls::idle && sink.frames.load() == 0,
                "an audio take outside the Song view is refused");
        rig.detach();
    }
    {
        Rig rig;   // no sink
        alien::AudioCapture sink(rate, 1, 5);
        rig.start(sink);
        rig.engine.songTake->sinks[0].store(nullptr);
        rig.render(512);
        alien::RecordEventKind kind{};
        rig.ended(&kind);
        require(kind == alien::RecordEventKind::refused && !rig.engine.playing.load(), "a take with no armed track is refused and plays nothing");
        rig.detach();
    }
    {
        Rig rig;   // leaving the Song view ends the take
        alien::AudioCapture sink(rate, 1, 5);
        rig.start(sink);
        rig.render(2400);
        rig.engine.patternMode.store(alien::sessionMode);
        rig.render(512);
        require(rig.ended() == alien::SongTakeCapture::stopped && sink.frames.load() == 2400, "changing the view ends the take");
        rig.detach();
    }
    {
        Rig rig;   // a device restart ends the take with what was captured
        alien::AudioCapture sink(rate, 1, 5);
        rig.start(sink);
        rig.render(2400);
        rig.engine.prepare(rate);
        require(rig.ended() == alien::SongTakeCapture::stopped && rig.phase() == alien::RecordControls::idle, "a device restart ends the take");
        rig.detach();
    }
    std::cout << "PASS: refusals and endings\n";
}

// --- The controller ---------------------------------------------------------------------------------

struct ControllerRig {
    std::unique_ptr<ToneEngine> engineStorage{std::make_unique<ToneEngine>()};
    ToneEngine& engine{*engineStorage};
    std::unique_ptr<alien::ProjectController> controllerStorage{std::make_unique<alien::ProjectController>(engine)};
    alien::ProjectController& controller{*controllerStorage};
    std::vector<alien::ProjectController::SongTakeOutcome> outcomes;
    std::array<float, 1024> in0{}, in1{};
    long long total = 0;
    ControllerRig() {
        alien::command::routeAudioRecordingEdits(controller);
        engine.prepare(rate);
        controller.onSongTakeFinished = [this](const alien::ProjectController::SongTakeOutcome& o) { outcomes.push_back(o); };
        controller.pushDocumentToEngine();
        engine.patternMode.store(alien::songMode);
        render(256);
    }
    void render(long long samples, int chunk = 256) {
        std::array<float, 1024> left{}, right{};
        while (samples > 0) {
            const int count = static_cast<int>(std::min<long long>(samples, chunk));
            for (int i = 0; i < count; ++i) { in0[static_cast<std::size_t>(i)] = ramp(total + i, 0); in1[static_cast<std::size_t>(i)] = ramp(total + i, 1); }
            const float* inputs[]{in0.data(), in1.data()};
            float* outputs[]{left.data(), right.data()};
            engine.audioDeviceIOCallbackWithContext(inputs, 2, outputs, 2, count, {});
            samples -= count; total += count;
            controller.pollRecording();
        }
    }
    void waitForFinish() {
        for (int i = 0; i < 500 && (controller.isBusy() || outcomes.empty()); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    }
    void arm(int track, bool stereo = false, int input = 0) {
        require(controller.setTrackInput(track, input, stereo) && controller.setTrackArmed(track, true), "fixture: arm a track");
        controller.commit("Arm");
    }
};

void controllerTests(const juce::File& root) {
    {
        ControllerRig rig;
        auto& c = rig.controller;
        rig.arm(0);
        c.recordAudioTakes = {};
        const auto folder = root.getChildFile("missing-route");
        const auto before = c.document();
        const auto start = c.startSongTake(folder, rate, 2);
        require(!start.started && start.reason.contains("not connected") && !folder.exists()
            && alien::sameContent(before, c.document()) && !c.isRecording(),
            "missing command route refuses before creating a recording file");
    }
    {
        ControllerRig rig;
        auto& c = rig.controller;
        rig.arm(0);
        auto settings = c.document().recording;
        settings.countInBars = 0;
        require(alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}).ok, "no count-in fixture");
        const auto before = c.document();
        require(c.startSongTake(root.getChildFile("refused-completion"), rate, 2).started, "start completion refusal fixture");
        rig.render(4096);
        c.recordAudioTakes = [](const alien::recorded_take::Prepared&) { return juce::String("test command refusal"); };
        c.stopRecording();
        rig.render(512);
        rig.waitForFinish();
        require(rig.outcomes.size() == 1 && rig.outcomes[0].placed == 0 && rig.outcomes[0].kept.size() == 1
            && rig.outcomes[0].kept[0].existsAsFile() && rig.outcomes[0].problems.contains("test command refusal")
            && alien::sameContent(before, c.document()), "refused completion keeps WAV and reports command refusal without editing");
    }
    {
        ControllerRig rig;
        auto& c = rig.controller;
        auto settings = c.document().recording;
        settings.countInBars = 0; settings.audioLatencyOffsetMs = 10;
        alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
        const auto start = c.startSongTake(root.getChildFile("plain"), rate, 2);
        require(!start.started && start.reason.contains("Arm"), "with no armed track there is nothing to record");
        rig.arm(0);
        rig.arm(2, true);
        const auto scenesBefore = c.document().sceneCount();
        require(c.startSongTake(root.getChildFile("plain"), rate, 2).started && c.isRecording(), "a take starts with two armed tracks");
        require(c.songTakeTracks() == std::vector<int>({0, 2}), "both armed tracks are recorded");
        require(!c.startSongTake(root.getChildFile("plain"), rate, 2).started, "a second take cannot start while one runs");
        require(!c.undo(), "undo waits for the take to end");
        rig.render(9600);
        c.stopRecording();
        rig.render(512);
        rig.waitForFinish();
        require(!c.isRecording() && !c.isBusy() && rig.outcomes.size() == 1, "the take finishes");
        const auto& o = rig.outcomes.back();
        require(o.placed == 2 && o.recorded == 2 && o.problems.isEmpty() && o.kept.empty(), "both takes are placed on the timeline");
        require(c.undoLabel() == "Record take", "the whole take is one undo step");
        std::vector<alien::timeline::Region> regions;
        for (const auto& r : c.timeline().regions) if (!r.isPattern()) regions.push_back(r);
        require(regions.size() == 2, "one region per recorded track");
        for (const auto& r : regions) {
            require(r.start == 0 && closeTo(r.audioOffset, 0.01, 1.0e-9), "a take at the song's start skips its latency instead of moving before 0");
            require(r.length == static_cast<std::int64_t>(std::floor(9600 * perSample - 0.01 * rate * perSample + 1.0e-6)),
                    "the region lasts as long as the recorded audio after the skipped latency");
            const auto& clip = c.document().clip(r.row, r.source);
            require(clip.audio != nullptr && juce::File(clip.audioFilePath).existsAsFile(), "the region plays a Session clip of the new WAV");
            require(clip.audio->channels == (r.row == 2 ? 2 : 1) && clip.audio->frames == 9600, "the clip has the track's channels and every frame");
        }
        require(regions[0].source != regions[1].source || regions[0].row != regions[1].row, "each take has a Session cell of its own");
        const auto file = juce::File(c.document().clip(regions[0].row, regions[0].source).audioFilePath);
        require(c.undo(), "undo");
        bool any = false;
        for (const auto& r : c.timeline().regions) any = any || !r.isPattern();
        require(!any && (regions[0].source >= c.document().sceneCount() || c.document().clip(regions[0].row, regions[0].source).audio == nullptr)
                && c.document().sceneCount() == scenesBefore, "undo removes the takes, their clips and any added scene together");
        require(file.existsAsFile(), "the WAV stays on disk, so redo can bring the take back");
        require(c.redo(), "redo");
        int count = 0;
        for (const auto& r : c.timeline().regions) count += r.isPattern() ? 0 : 1;
        require(count == 2, "redo brings both takes back");
        require(c.timeline().takes.size() == 2, "redo restores preserved recording passes");
        const auto originals = c.timeline().takes;
        require(alien::command::CommandEngine(c).execute(alien::command::CompSongTake{originals[0].id, 48, 96}).changed && c.undoLabel() == "Comp recording take",
            "recorded audio can be comped in one undo step");
        require(c.timeline().takes == originals && file.existsAsFile(), "comp preserves every original pass and WAV");
        require(c.undo() && c.timeline().regions.size() == 2, "undo restores pre-comp arrangement");
        require(c.redo() && c.timeline().takes == originals, "redo restores comp without changing sources");
        rig.engine.timelineSeek.store(0); rig.render(256);
        require(c.startSongTake(root.getChildFile("second-pass"), rate, 2).started, "start another pass");
        rig.render(4800); c.stopRecording(); rig.render(512); rig.waitForFinish();
        require(rig.outcomes.back().placed == 2 && c.timeline().takes.size() == 4,
            "repeated multitrack recording appends passes instead of losing originals");
        require(c.timeline().takes[0] == originals[0] && c.timeline().takes[1] == originals[1]
            && file.existsAsFile(), "later recording preserves original passes and files");


    }
    {
        ControllerRig rig;   // punch and a playhead later in the song
        auto& c = rig.controller;
        auto settings = c.document().recording;
        settings.countInBars = 0; settings.punch = true;
        alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
        require(alien::command::CommandEngine(c).batch({alien::command::SetSongLoop{3840, 7680, c.timeline().loopEnabled}}, "Loop").changed, "fixture: a loop range");
        rig.render(256);
        rig.arm(1);
        rig.engine.timelineSeek.store(1920);
        rig.render(256);
        require(c.startSongTake(root.getChildFile("punch"), rate, 2).started, "start a punched take");
        rig.render(samplesPerBar * 2);
        rig.waitForFinish();
        require(rig.outcomes.size() == 1 && rig.outcomes.back().placed == 1 && rig.outcomes.back().ended == alien::SongTakeCapture::punchedOut,
                "the take ends by itself at the punch-out and is placed");
        const alien::timeline::Region* region = nullptr;
        for (const auto& r : c.timeline().regions) if (r.row == 1) region = &r;
        require(region != nullptr && region->start == 3840 && region->length == 3840 && region->audioOffset == 0.0,
                "the take fills the punch range exactly");
    }
    {
        ControllerRig rig;   // a take over an existing clip replaces that part of it
        auto& c = rig.controller;
        auto settings = c.document().recording;
        settings.countInBars = 0;
        alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
        require(alien::command::CommandEngine(c).execute(alien::command::NewSongClip{0, 0}).changed, "fixture: a MIDI clip on track 0 through the command");
        rig.render(256);
        rig.arm(0);
        require(c.startSongTake(root.getChildFile("over"), rate, 2).started, "start");
        rig.render(48000);
        c.stopRecording(); rig.render(512); rig.waitForFinish();
        int audio = 0, midi = 0;
        for (const auto& r : c.timeline().regions) if (r.row == 0) (c.document().clip(r.row, r.source).isAudioClip() ? audio : midi)++;
        require(audio == 1 && midi == 1, "the take is laid over the clip, which keeps the part after it");
    }
    {
        ControllerRig rig;   // inputs the device does not have, and a take abandoned by a new project
        auto& c = rig.controller;
        auto settings = c.document().recording;
        settings.countInBars = 0;
        alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
        rig.arm(0, true, 1);
        auto start = c.startSongTake(root.getChildFile("missing"), rate, 2);
        require(!start.started && start.reason.contains("inputs"), "an armed track whose input pair is not enabled cannot record");
        rig.arm(1);
        require(c.startSongTake(root.getChildFile("abandon"), rate, 2).started, "start with the track that has its input");
        rig.render(4800);
        c.newProject();
        rig.render(512);
        rig.waitForFinish();
        require(rig.outcomes.size() == 1 && rig.outcomes.back().abandoned && rig.outcomes.back().placed == 0
                && rig.outcomes.back().kept.size() == 1 && rig.outcomes.back().kept[0].existsAsFile(),
                "an abandoned take is kept on disk but not placed");
    }
    {
        ControllerRig rig;   // cancelled before the engine started it: nothing is left behind
        auto& c = rig.controller;
        rig.arm(0);
        const auto folder = root.getChildFile("cancel");
        require(c.startSongTake(folder, rate, 2).started, "start");
        c.stopRecording();
        rig.waitForFinish();
        require(rig.outcomes.size() == 1 && rig.outcomes.back().refused && rig.outcomes.back().recorded == 0, "a cancelled take records nothing");
        require(folder.findChildFiles(juce::File::findFiles, false).isEmpty(), "and leaves no files");
        rig.render(512);
        require(!rig.engine.recording.active() && !rig.engine.playing.load(), "the engine stays idle");
    }
    {
        ControllerRig rig;   // loop recording: every pass becomes a take of one file, the last full pass plays
        auto& c = rig.controller;
        auto settings = c.document().recording;
        settings.countInBars = 0; settings.audioLatencyOffsetMs = 10;
        alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
        require(alien::command::CommandEngine(c).batch({alien::command::SetSongLoop{0, 3840, true}}, "Loop").changed, "fixture: loop a bar");
        rig.render(256);
        rig.arm(0);
        const auto takesBefore = c.timeline().takes.size();
        require(c.startSongTake(root.getChildFile("loop"), rate, 2).started, "start a loop recording");
        rig.render(2 * samplesPerBar + 40000);
        c.stopRecording(); rig.render(512); rig.waitForFinish();
        require(rig.outcomes.size() == 1 && rig.outcomes.back().placed == 1 && rig.outcomes.back().passes == 3, "three passes of one track");
        require(c.undoLabel() == "Record take", "the loop recording is one undo step");
        const auto takes = c.timeline().takes;
        require(takes.size() == takesBefore + 3 && takes[0].source == takes[1].source && takes[1].source == takes[2].source,
                "every pass is a take of the same recording");
        require(takes[0].start == 0 && takes[0].length == 3840 && closeTo(takes[0].audioOffset, 0.01, 1.0e-6)
                && closeTo(takes[1].audioOffset, 2.01, 1.0e-6) && takes[2].length < 3840 && closeTo(takes[2].audioOffset, 4.01, 1.0e-6),
                "each pass starts at its own place in the file");
        std::vector<alien::timeline::Region> playing;
        for (const auto& r : c.timeline().regions) if (r.row == 0) playing.push_back(r);
        require(playing.size() == 1 && playing[0].start == 0 && playing[0].length == 3840 && closeTo(playing[0].audioOffset, 2.01, 1.0e-6),
                "the last full pass is the one on the song");
        require(alien::command::CommandEngine(c).execute(alien::command::CompSongTake{takes[0].id, 0, 1920}).changed && c.timeline().takes.size() == takesBefore + 3,
            "an earlier pass can be comped in through the command");
        require(c.undo() && c.undo() && c.timeline().takes.size() == takesBefore, "undo removes every pass");
    }
    std::cout << "PASS: controller takes\n";
}

// REQ-01: one take records audio on one armed track and notes on another.
void mixedTakeTests(const juce::File& root) {
    ControllerRig rig;
    auto& c = rig.controller;
    auto settings = c.document().recording;
    settings.countInBars = 0;
    alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
    rig.arm(0);
    require(c.setTrackMidiInput(1, -1, 1) && c.setTrackArmed(1, true), "fixture: a note track");
    c.commit("Arm");
    require(c.startSongTake(root.getChildFile("mixed"), rate, 2).started && c.songTakeTracks() == std::vector<int>({0})
            && c.songNoteTracks() == std::vector<int>({1}), "one track takes audio, the other notes");
    rig.render(9600);
    const auto device = rig.engine.midi.beginSession();
    rig.engine.midi.push(device, 0x90, 64, 100);
    rig.render(9600);
    rig.engine.midi.push(device, 0x80, 64, 0);
    rig.render(512);
    c.stopRecording(); rig.render(512); rig.waitForFinish();
    require(rig.outcomes.size() == 1 && rig.outcomes[0].placed == 1 && rig.outcomes[0].notes == 1 && rig.outcomes[0].problems.isEmpty(),
            "both are placed");
    int audio = 0, notes = 0;
    for (const auto& r : c.timeline().regions) {
        if (r.row == 0 && !r.clip) ++audio;
        if (r.row == 1 && r.clip) ++notes;
    }
    require(audio == 1 && notes == 1, "audio on the first track, a note clip on the second");
    require(c.undoLabel() == "Record take" && c.undo() && c.timeline().takes.empty() && c.timeline().regions.empty(), "one Undo removes both");
    std::cout << "PASS: audio and notes in one take\n";
}

// REQ-01: note clips make a track record notes even with a working audio input, unless another input is chosen.
void notesTrackTests(const juce::File& root) {
    ControllerRig rig;
    auto& c = rig.controller;
    alien::PianoRollPattern notes;
    notes.add(60, 0.0, 1.0);
    alien::test::setNotes(c, 0, 0, notes, "Add notes");
    rig.render(256);
    rig.arm(0);
    const auto folder = root.getChildFile("notes-track");
    require(c.startSongTake(folder, rate, 2).started && c.songNoteTracks() == std::vector<int>({0}) && c.songTakeTracks().empty(),
            "a track holding note clips records notes, not audio");
    rig.render(4800);
    c.stopRecording(); rig.render(512); rig.waitForFinish();
    require(!folder.exists() || folder.findChildFiles(juce::File::findFiles, false).isEmpty(), "no audio file is written");
    std::cout << "PASS: a track holding notes records notes\n";
}

// T1-04 E2: an audio take on the last track of a project with every track (and every scene) in use.
void fullProjectTests(const juce::File& root) {
    const auto noCountIn = [](alien::ProjectController& c) {
        auto settings = c.document().recording;
        settings.countInBars = 0;
        alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
    };
    const auto fillTrack = [](alien::ProjectController& c, int track) {
        alien::PianoRollPattern notes;
        notes.add(60, 0.0, 1.0);
        std::vector<alien::command::Command> fill;
        for (int s = 0; s < c.document().sceneCount(); ++s) fill.push_back(alien::test::notes(track, s, notes));
        require(alien::test::run(c, fill, "Fill"), "fixture: fill the track");
    };
    const int last = alien::maxSessionTracks - 1;
    {
        ControllerRig rig;   // every track and scene: the take goes in the last track's first free cell
        auto& c = rig.controller;
        while (c.addTrack()) {}
        while (c.addScene()) {}
        require(c.document().trackCount() == alien::maxSessionTracks && c.document().sceneCount() == alien::maxSessionScenes,
                "fixture: every track and scene");
        noCountIn(c);
        alien::PianoRollPattern notes;
        notes.add(60, 0.0, 1.0);
        alien::test::setNotes(c, last, 0, notes, "Add notes");
        rig.render(256);
        rig.arm(last, false, 1);   // a chosen audio input: the track holds notes, which would otherwise record notes
        require(c.startSongTake(root.getChildFile("full"), rate, 2).started && c.songTakeTracks() == std::vector<int>({last}),
                "a take starts on the last track of a full project");
        rig.render(9600);
        c.stopRecording(); rig.render(512); rig.waitForFinish();
        require(rig.outcomes.size() == 1 && rig.outcomes.back().placed == 1 && rig.outcomes.back().problems.isEmpty(), "the take is placed");
        const alien::timeline::Region* region = nullptr;
        for (const auto& r : c.timeline().regions) if (!r.isPattern()) region = &r;
        require(region != nullptr && region->row == last && region->source == 1, "on the last track, in its first free cell");
        require(c.document().clip(last, 1).audio != nullptr && c.document().clip(last, 0).audio == nullptr
                && c.document().sceneCount() == alien::maxSessionScenes, "beside the clip already there, with no scene added");
        require(c.undoLabel() == "Record take" && c.undo() && c.document().clip(last, 1).audio == nullptr && c.redo()
                && c.document().clip(last, 1).audio != nullptr, "the take is one undo step");
    }
    {
        ControllerRig rig;   // the last track's every cell in use and no scene left: refused before recording
        auto& c = rig.controller;
        while (c.addTrack()) {}
        while (c.addScene()) {}
        noCountIn(c);
        fillTrack(c, last);
        rig.render(256);
        rig.arm(last, false, 1);   // a chosen audio input: the track holds notes, which would otherwise record notes
        const auto folder = root.getChildFile("no-room");
        const auto label = c.undoLabel();
        const auto start = c.startSongTake(folder, rate, 2);
        require(!start.started && start.reason.contains("no free clip slot") && start.reason.contains(juce::String(alien::maxSessionScenes)),
                "a take with nowhere to go is refused with the reason");
        rig.render(4800);
        require(!c.isRecording() && !rig.engine.recording.active() && !rig.engine.playing.load() && rig.outcomes.empty()
                && c.undoLabel() == label, "and nothing starts or changes");
        require(!folder.exists() || folder.findChildFiles(juce::File::findFiles, false).isEmpty(), "no file is written");
        rig.arm(0);
        require(!c.startSongTake(folder, rate, 2).started, "another armed track with room does not let the full one through");
        require(c.setTrackArmed(last, false), "disarm the full track");
        c.commit("Disarm");
        require(c.startSongTake(folder, rate, 2).started && c.songTakeTracks() == std::vector<int>({0}), "then the other track records");
        rig.render(4800);
        c.stopRecording(); rig.render(512); rig.waitForFinish();
        require(rig.outcomes.size() == 1 && rig.outcomes.back().placed == 1, "and its take is placed");
    }
    {
        ControllerRig rig;   // every track, room for a scene: a full track's take adds one, as before
        auto& c = rig.controller;
        while (c.addTrack()) {}
        noCountIn(c);
        fillTrack(c, last);
        const int scenes = c.document().sceneCount();
        require(scenes < alien::maxSessionScenes, "fixture: room for a scene");
        rig.render(256);
        rig.arm(last, false, 1);   // a chosen audio input: the track holds notes, which would otherwise record notes
        require(c.startSongTake(root.getChildFile("add-scene"), rate, 2).started, "a full track records while a scene can be added");
        rig.render(4800);
        c.stopRecording(); rig.render(512); rig.waitForFinish();
        require(rig.outcomes.size() == 1 && rig.outcomes.back().placed == 1 && c.document().sceneCount() == scenes + 1
                && c.document().clip(last, scenes).audio != nullptr, "its take goes in a new scene");
        require(c.undo() && c.document().sceneCount() == scenes, "undo removes the take and the scene together");
    }
    std::cout << "PASS: takes in a full project\n";
}

void settingsTests() {
    namespace rm = alien::recordmenu;
    alien::RecordSettings s;
    require(s.valid() && s.audioLatencyOffsetMs == 0 && !s.punch, "audio takes default to no offset and no punch");
    require(rm::apply(s, rm::punchId).punch && !rm::apply(rm::apply(s, rm::punchId), rm::punchId).punch, "the punch item toggles");
    require(rm::apply(s, rm::audioLatencyBase + 8).audioLatencyOffsetMs == 100 && rm::apply(s, rm::audioLatencyBase).audioLatencyOffsetMs == -50,
            "audio latency choices");
    require(rm::apply(s, rm::audioLatencyBase + 8).latencyOffsetMs == 0, "the audio offset is separate from the MIDI one");
    require(rm::apply(s, rm::audioNudgeEarlierId).audioLatencyOffsetMs == 5 && rm::apply(s, rm::audioNudgeLaterId).audioLatencyOffsetMs == -5, "nudges");
    s.audioLatencyOffsetMs = 101;
    require(!s.valid(), "the audio offset has the same limits");
    std::cout << "PASS: audio take settings\n";
}

} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    alien::ProjectController::recoveryDirectoryOverride() =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioSongRecordingRecovery", "", false);
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioSongRecordingTests", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    settingsTests();
    placementTests();
    captureTests();
    refusalTests();
    controllerTests(root);
    mixedTakeTests(root);
    notesTrackTests(root);
    fullProjectTests(root);
    root.deleteRecursively();
    std::cout << "Song recording tests passed\n";
    return 0;
}
