#include "CommandEngine.h"
#include "PlaceSongClipFixture.h"
#include "ProjectController.h"
#include "MidiRecording.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <thread>
#include <vector>

// MIDI recording, overdub, count-in and metronome: the pure pieces, the audio
// engine (rendered offline through the real device callback) and the project
// controller that turns a take into one undo step. No audio device, MIDI
// hardware or window is needed.

// Count heap allocation on the calling thread, including real audio callbacks.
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

using alien::PianoRollNote;
using alien::PianoRollPattern;
using alien::RecordEvent;
using alien::RecordEventKind;
using alien::RecordControls;
using alien::RecordSettings;

namespace {

constexpr int loopTicks = 64 * PianoRollPattern::ticksPerStep; // the default 64-step loop

RecordEvent event(RecordEventKind kind, int pitch, float velocity, int cycle, int tick, std::uint32_t take = 0) {
    RecordEvent e;
    e.kind = kind; e.pitch = static_cast<std::uint8_t>(pitch); e.velocity = velocity;
    e.cycle = cycle; e.tick = tick; e.take = take;
    return e;
}
RecordEvent on(int pitch, int cycle, int tick, float velocity = 0.8f) { return event(RecordEventKind::noteOn, pitch, velocity, cycle, tick); }
RecordEvent off(int pitch, int cycle, int tick) { return event(RecordEventKind::noteOff, pitch, 0.0f, cycle, tick); }
RecordEvent endAt(int cycle, int tick) { return event(RecordEventKind::end, 0, 0.0f, cycle, tick); }

bool closeTo(double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; }

// --- Pure pieces -------------------------------------------------------------

void settingsTests() {
    RecordSettings s;
    require(s.valid() && !s.metronome && s.countInBars == 1 && s.latencyOffsetMs == 0 && !s.replace,
        "default recording settings: one bar count-in, metronome off, overdub");
    auto bad = [&](auto change) { RecordSettings t; change(t); return !t.valid(); };
    require(bad([](RecordSettings& t) { t.countInBars = 3; }) && bad([](RecordSettings& t) { t.countInBars = -1; }),
        "count-in is 0 to 2 bars");
    require(bad([](RecordSettings& t) { t.latencyOffsetMs = 101; }) && bad([](RecordSettings& t) { t.latencyOffsetMs = -101; }),
        "latency offset stays within 100 ms");
    require(bad([](RecordSettings& t) { t.metronomeVolume = 1.01f; }) && bad([](RecordSettings& t) { t.metronomeVolume = -0.1f; })
            && bad([](RecordSettings& t) { t.metronomeVolume = std::numeric_limits<float>::quiet_NaN(); }),
        "metronome volume is a finite 0..1");
    RecordSettings a, b;
    require(a == b, "equal settings compare equal");
    b.replace = true;
    require(!(a == b), "different settings compare different");
    std::cout << "PASS: recording settings\n";
}

void ringTests() {
    alien::RecordEventRing ring;
    RecordEvent e;
    require(!ring.pop(e), "an empty ring has nothing to pop");
    for (int i = 0; i < 5; ++i) require(ring.push(on(60 + i, i, i)), "push");
    for (int i = 0; i < 5; ++i) require(ring.pop(e) && e.pitch == 60 + i && e.cycle == i, "events come out in order");
    // Wrap around the end several times.
    for (std::size_t round = 0; round < 3 * alien::RecordEventRing::capacity; ++round) {
        require(ring.push(on(1, static_cast<int>(round), 0)) && ring.pop(e) && e.cycle == static_cast<int>(round), "wraparound keeps order");
    }
    // A full ring drops the event and counts it instead of blocking or overwriting.
    std::size_t accepted = 0;
    while (ring.push(on(2, static_cast<int>(accepted), 0))) ++accepted;
    require(accepted == alien::RecordEventRing::capacity - 1 && ring.droppedCount() == 1, "a full ring refuses and counts the drop");
    require(ring.pop(e) && e.cycle == 0 && ring.push(on(3, 0, 0)), "popping frees room again");
    // One producer and one consumer on separate threads never lose or reorder events that were accepted.
    alien::RecordEventRing shared;
    constexpr int total = 300000;
    std::atomic<bool> producerDone{false};
    std::thread producer([&] {
        for (int i = 0; i < total; ++i) shared.push(on(0, i, 0));
        producerDone.store(true);
    });
    int received = 0, last = -1;
    bool ordered = true;
    for (;;) {
        RecordEvent got;
        if (shared.pop(got)) { ordered = ordered && got.cycle > last; last = got.cycle; ++received; }
        else if (producerDone.load()) { if (!shared.pop(got)) break; ordered = ordered && got.cycle > last; last = got.cycle; ++received; }
        else std::this_thread::yield();
    }
    producer.join();
    require(ordered && static_cast<std::uint64_t>(received) + shared.droppedCount() == total,
        "across threads every event is either received in order or counted as dropped");
    std::cout << "PASS: record event ring\n";
}

void positionTests() {
    auto p = alien::recordPosition(0, 960.0, 0, loopTicks);
    require(p.cycle == 0 && p.tick == 960, "no compensation leaves the position alone");
    p = alien::recordPosition(0, 960.0, 38, loopTicks);
    require(p.cycle == 0 && p.tick == 922, "compensation moves a note earlier");
    p = alien::recordPosition(2, 10.0, 38, loopTicks);
    require(p.cycle == 1 && p.tick == loopTicks - 28, "compensation across the loop start goes back one pass");
    p = alien::recordPosition(0, 10.0, 38, loopTicks);
    require(p.cycle == -1 && p.tick == loopTicks - 28, "before the first downbeat is pass -1, never a negative tick");
    p = alien::recordPosition(0, 960.0, -100, loopTicks);
    require(p.cycle == 0 && p.tick == 1060, "a negative offset moves a note later");
    p = alien::recordPosition(0, loopTicks - 50.0, -100, loopTicks);
    require(p.cycle == 1 && p.tick == 50, "moving later across the loop end goes forward one pass");
    p = alien::recordPosition(3, static_cast<double>(loopTicks), 0, loopTicks);
    require(p.cycle == 4 && p.tick == 0, "a rounded position at the loop end is the next pass");
    p = alien::recordPosition(1, std::numeric_limits<double>::quiet_NaN(), 0, loopTicks);
    require(p.cycle == 1 && p.tick == 0, "a non-finite position is treated as the loop start");
    p = alien::recordPosition(1, 5.0, 0, 0);
    require(p.cycle == 0 && p.tick == 0, "an empty loop gives a harmless position");
    require(closeTo(alien::ticksPerSample(120.0, 48000.0), 0.04, 1e-12) && alien::ticksPerSample(120.0, 0.0) == 0.0,
        "ticks per sample follow tempo and sample rate");
    std::cout << "PASS: record position and latency compensation\n";
}

void assemblerTests() {
    using Assembler = alien::RecordingAssembler;
    {
        Assembler a;
        a.consume(on(60, 0, 960, 0.8f)); a.consume(off(60, 0, 1440));
        require(a.notes().size() == 1 && a.notes()[0].pitch == 60 && a.notes()[0].startTick == 960
                && a.notes()[0].lengthTicks == 480 && closeTo(a.notes()[0].velocity, 0.8, 1e-6), "a played note becomes one note");
        require(!a.isFinished(), "a take is not finished until its end event");
        a.consume(endAt(0, 2000));
        require(a.isFinished(), "the end event finishes the take");
    }
    {
        Assembler a;
        a.consume(on(60, 0, 1000)); a.consume(off(60, 0, 1005));
        require(a.notes().size() == 1 && a.notes()[0].lengthTicks == Assembler::minimumLengthTicks, "a very short note is made long enough to hear");
    }
    {
        Assembler a; // pressing a key that is already down restarts it
        a.consume(on(60, 0, 100)); a.consume(on(60, 0, 300)); a.consume(off(60, 0, 500));
        require(a.notes().size() == 2 && a.notes()[0].startTick == 100 && a.notes()[0].lengthTicks == 200
                && a.notes()[1].startTick == 300 && a.notes()[1].lengthTicks == 200, "a retriggered key closes the earlier note");
    }
    {
        Assembler a;
        a.consume(off(60, 0, 100));
        a.consume(event(RecordEventKind::noteOn, 200, 0.5f, 0, 100)); // not a MIDI note
        a.consume(endAt(0, 200));
        require(a.notes().empty(), "a release without a press and an out-of-range pitch are ignored");
    }
    {
        Assembler a; // held when the take ends
        a.consume(on(64, 0, 15000)); a.consume(on(67, 0, 15100));
        a.consume(endAt(0, 15200));
        require(a.notes().size() == 2 && a.notes()[0].lengthTicks == 200 && a.notes()[1].lengthTicks == 100, "held notes are closed at the end of the take");
    }
    {
        Assembler a; // runs past the end of the loop: cut there
        a.consume(on(60, 0, 15000)); a.consume(off(60, 1, 100));
        require(a.notes().size() == 1 && a.notes()[0].startTick == 15000 && a.notes()[0].lengthTicks == loopTicks - 15000,
            "a note that runs past the loop end is cut at the loop end");
    }
    {
        Assembler a; // later passes land on the same loop position
        a.consume(on(60, 2, 500)); a.consume(off(60, 2, 700));
        require(a.notes()[0].startTick == 500 && a.notes()[0].lengthTicks == 200, "a note from a later pass is placed by its position in the loop");
    }
    {
        Assembler a; // compensation moved it before the downbeat
        a.consume(on(60, -1, loopTicks - 28)); a.consume(off(60, 0, 100));
        require(a.notes().size() == 1 && a.notes()[0].startTick == loopTicks - 28 && a.notes()[0].lengthTicks == 28,
            "a note moved before the downbeat sits at the end of the loop");
    }
    {
        Assembler a;
        a.consume(on(60, 0, 100, 5.0f)); a.consume(off(60, 0, 200));
        a.consume(on(61, 0, 300, 0.0001f)); a.consume(off(61, 0, 400));
        require(a.notes()[0].velocity == 1.0f && closeTo(a.notes()[1].velocity, 1.0 / 127.0, 1e-6), "velocity is kept in the range a note can have");
    }
    {
        Assembler a(16); // loop length decides where notes wrap
        require(a.loopLengthTicks() == 16 * PianoRollPattern::ticksPerStep, "the loop length follows the clip");
        a.consume(on(60, 0, 3800)); a.consume(off(60, 1, 20));
        require(a.notes()[0].lengthTicks == 16 * PianoRollPattern::ticksPerStep - 3800, "the cut uses this clip's loop length");
    }
    {
        Assembler a; // a full clip
        for (int i = 0; i < static_cast<int>(PianoRollPattern::maxNotes) + 6; ++i) { a.consume(on(i % 100, 0, 10)); a.consume(off(i % 100, 0, 100)); }
        require(a.notes().size() == PianoRollPattern::maxNotes && a.noteLimitReached(), "the clip note limit is enforced and reported");
    }
    {
        PianoRollPattern base;
        base.add(60, 0.0, 1.0); base.add(62, 2.0, 1.0);
        Assembler a;
        a.consume(on(64, 0, 960)); a.consume(off(64, 0, 1440));
        bool truncated = true;
        auto overdub = a.mergeInto(base, false, truncated);
        require(!truncated && overdub.notes.size() == 3 && overdub.valid() && overdub.find(base.notes[0].id) != nullptr,
            "overdub keeps the old notes and adds the new ones");
        require(closeTo(overdub.notes[2].startStep, 4.0, 1e-9) && closeTo(overdub.notes[2].lengthSteps, 2.0, 1e-9), "recorded notes land on the right steps");
        auto replaced = a.mergeInto(base, true, truncated);
        require(replaced.notes.size() == 1 && replaced.valid() && replaced.notes[0].pitch == 64 && replaced.loopSteps == base.loopSteps,
            "replace keeps only the new notes and the clip's loop length");
        PianoRollPattern full;
        for (int i = 0; i < static_cast<int>(PianoRollPattern::maxNotes); ++i) full.add(60 + i % 12, i % 64, 0.5);
        require(full.notes.size() == PianoRollPattern::maxNotes, "fixture: a full clip");
        auto limited = a.mergeInto(full, false, truncated);
        require(truncated && limited.notes.size() == PianoRollPattern::maxNotes && limited.valid(), "notes that do not fit are left out and the take says so");
        PianoRollPattern shortLoop;
        shortLoop.setLoopSteps(8);
        Assembler longer(128);
        longer.consume(on(60, 0, 100 * PianoRollPattern::ticksPerStep)); longer.consume(off(60, 0, 101 * PianoRollPattern::ticksPerStep));
        auto skipped = longer.mergeInto(shortLoop, false, truncated);
        require(skipped.notes.size() == 0 && skipped.valid(), "a note beyond a shorter clip's loop is skipped, never invalid");
    }
    std::cout << "PASS: take assembly, overdub and replace merging\n";
}

void metronomeClickTests() {
    alien::MetronomeClick click;
    click.prepare(48000.0);
    require(!click.ringing() && click.next() == 0.0f, "a click is silent until triggered");
    auto render = [&](bool accent, float volume) {
        click.trigger(accent, volume);
        std::vector<float> out;
        while (click.ringing()) out.push_back(click.next());
        return out;
    };
    const auto accent = render(true, 1.0f), beat = render(false, 1.0f);
    require(accent.size() == 1920 && beat.size() == 1920, "a click lasts 40 ms");
    auto peak = [](const std::vector<float>& v) { float m = 0; for (float x : v) m = std::max(m, std::abs(x)); return m; };
    require(peak(accent) > 0.5f && peak(accent) <= 0.6001f, "an accented click at full volume peaks near 0.6");
    require(closeTo(peak(beat) / peak(accent), 0.75, 0.03), "ordinary beats are quieter than the first beat of a bar");
    require(std::abs(accent.back()) < 0.001f, "the click dies away");
    auto crossings = [](const std::vector<float>& v) {
        int n = 0;
        for (std::size_t i = 1; i < v.size(); ++i) n += (v[i - 1] <= 0.0f && v[i] > 0.0f);
        return n;
    };
    require(crossings(accent) > crossings(beat) && crossings(accent) > 55 && crossings(accent) < 70, "the first beat is higher in pitch");
    require(click.next() == 0.0f, "nothing rings after the click ends");
    const auto quiet = render(true, 0.0f), junk = render(true, std::numeric_limits<float>::quiet_NaN());
    require(peak(quiet) == 0.0f && peak(junk) == 0.0f, "volume zero or not a number is silent");
    const auto half = render(true, 0.5f);
    require(closeTo(peak(half) / peak(accent), 0.5, 0.02), "volume scales the click");
    click.trigger(true, 1.0f); click.stop();
    require(!click.ringing() && click.next() == 0.0f, "a click can be stopped");
    click.prepare(0.0);
    click.trigger(false, 1.0f);
    require(click.ringing() && std::isfinite(click.next()), "an invalid sample rate falls back to a usable one");
    std::cout << "PASS: metronome click\n";
}

void menuTests() {
    namespace rm = alien::recordmenu;
    RecordSettings s;
    require(rm::apply(s, rm::countInBase + 0).countInBars == 0 && rm::apply(s, rm::countInBase + 2).countInBars == 2
            && rm::apply(s, rm::countInBase + 3).countInBars == s.countInBars, "count-in choices");
    require(rm::apply(s, rm::volumeBase + 2).metronomeVolume == rm::volumeLevels[2] && rm::apply(s, rm::volumeBase + 3).metronomeVolume == s.metronomeVolume,
        "metronome volume choices");
    require(rm::apply(s, rm::replaceId).replace && !rm::apply(rm::apply(s, rm::replaceId), rm::overdubId).replace, "overdub and replace choices");
    require(rm::apply(s, rm::latencyBase + 8).latencyOffsetMs == 100 && rm::apply(s, rm::latencyBase + 0).latencyOffsetMs == -50, "latency choices");
    auto nudged = rm::apply(s, rm::nudgeEarlierId);
    require(nudged.latencyOffsetMs == 5 && rm::apply(nudged, rm::nudgeLaterId).latencyOffsetMs == 0, "nudges move 5 ms");
    s.latencyOffsetMs = 98;
    require(rm::apply(s, rm::nudgeEarlierId).latencyOffsetMs == 100, "nudging stops at the limit");
    s.latencyOffsetMs = -98;
    require(rm::apply(s, rm::nudgeLaterId).latencyOffsetMs == -100, "nudging stops at the lower limit");
    require(rm::apply(s, 9999) == s && rm::apply(s, 0) == s && rm::apply(s, -5) == s, "unknown choices change nothing");
    for (int id : {rm::countInBase, rm::countInBase + 1, rm::volumeBase, rm::overdubId, rm::replaceId, rm::latencyBase + 4, rm::nudgeEarlierId})
        require(rm::apply(s, id).valid(), "every choice yields valid settings");
    require(rm::closestVolumeIndex(0.5f) == 1 && rm::closestVolumeIndex(0.0f) == 0 && rm::closestVolumeIndex(1.0f) == 2 && rm::closestVolumeIndex(0.7f) == 2,
        "a saved volume is shown as the nearest choice");
    std::cout << "PASS: record options menu choices\n";
}

// --- The engine ----------------------------------------------------------------

struct Rig {
    // Debug builds reserve separate stack slots for the many rigs in each test.
    // Keep the production-sized engine off Windows' default 1 MiB thread stack,
    // just as ControllerRig does below. Allocation still precedes callback checks.
    std::unique_ptr<ToneEngine> engineStorage{std::make_unique<ToneEngine>()};
    ToneEngine& engine{*engineStorage};
    std::array<float, 1024> left{}, right{};
    long long total = 0; // samples rendered
    Rig() { engine.prepare(48000); engine.patternMode.store(1); }
    double render(long long samples, int chunk = 256, std::vector<float>* keep = nullptr) {
        double energy = 0;
        while (samples > 0) {
            const int count = static_cast<int>(std::min<long long>(samples, chunk));
            left.fill(std::numeric_limits<float>::quiet_NaN());
            right.fill(std::numeric_limits<float>::quiet_NaN());
            float* outputs[]{left.data(), right.data()};
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, count, {});
            for (int i = 0; i < count; ++i) {
                const float x = left[static_cast<std::size_t>(i)];
                require(std::isfinite(x) && std::abs(x) <= 1.00001f && x == right[static_cast<std::size_t>(i)], "device callback writes finite matching samples");
                energy += static_cast<double>(x) * x;
                if (keep) keep->push_back(x);
            }
            samples -= count; total += count;
        }
        return energy;
    }
    int phase() const { return engine.recording.phase.load(); }
};
static_assert(sizeof(Rig) < 16 * 1024, "Keep MIDI recording fixtures small enough for the Windows test stack");

void queueClip(ToneEngine& e, int track, int scene, const PianoRollPattern& pattern = {}) {
    e.requestedPianoRollClip[static_cast<std::size_t>(track)].store(scene);
    alien::SessionClipLaunch launch;
    launch.pattern = pattern; launch.clipIndex = scene;
    e.pianoRollLaunches[static_cast<std::size_t>(track)].publish(launch);
}

void startTake(ToneEngine& e, int track, int scene, std::uint32_t take, const RecordSettings& settings, bool launch = true) {
    e.recording.apply(settings);
    e.recording.targetTrack.store(track);
    e.recording.targetScene.store(scene);
    e.recording.take.store(take);
    if (launch) queueClip(e, track, scene);
    e.recording.stopRequested.store(false);
    e.recording.startRequested.store(true);
}

std::vector<RecordEvent> drain(ToneEngine& e) {
    std::vector<RecordEvent> events;
    RecordEvent ev;
    while (e.recording.events.pop(ev)) events.push_back(ev);
    return events;
}

float peakOf(const std::vector<float>& v, std::size_t from, std::size_t count) {
    float m = 0;
    for (std::size_t i = from; i < std::min(v.size(), from + count); ++i) m = std::max(m, std::abs(v[i]));
    return m;
}

void countInTests() {
    // The transport starts on exactly the sample the count-in ends, wherever the host's blocks happen to fall.
    for (int chunk : {256, 193, 1000, 64}) {
        Rig rig;
        RecordSettings s; s.countInBars = 1;
        startTake(rig.engine, 0, 0, 1, s);
        rig.render(256, chunk);
        require(rig.phase() == RecordControls::countIn && !rig.engine.playing.load(), "recording from a stop begins with a count-in");
        rig.render(96000 - 256, chunk);
        require(rig.phase() == RecordControls::countIn && !rig.engine.playing.load() && rig.engine.pianoRollPosition.load() < 0,
            "the count-in lasts one whole bar at 120 bpm and playback has not started");
        rig.render(1, chunk);
        require(rig.phase() == RecordControls::recording && rig.engine.playing.load(), "the take starts the sample after the count-in");
        rig.render(255, chunk);
        const int position = rig.engine.pianoRollPosition.load();
        require(position >= 41 && position <= 43, "playback begins exactly where the count-in ended (not at a later block edge)");
        require(drain(rig.engine).empty(), "a count-in produces no recorded events");
    }
    {
        Rig rig; // two bars at another tempo
        rig.engine.bpm.store(90);
        RecordSettings s; s.countInBars = 2;
        startTake(rig.engine, 0, 0, 1, s);
        rig.render(256000, 300);
        require(rig.phase() == RecordControls::countIn && !rig.engine.playing.load(), "two bars at 90 bpm last 256000 samples");
        rig.render(1, 300);
        require(rig.phase() == RecordControls::recording && rig.engine.playing.load(), "two-bar count-in ends on time");
    }
    {
        Rig rig; // no count-in: start at once
        RecordSettings s; s.countInBars = 0;
        startTake(rig.engine, 0, 0, 1, s);
        rig.render(256);
        require(rig.phase() == RecordControls::recording && rig.engine.playing.load() && rig.engine.pianoRollPosition.load() >= 41,
            "with no count-in recording starts straight away");
    }
    {
        Rig rig; // already playing: no count-in, playback is not restarted
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(10000);
        const int before = rig.engine.pianoRollPosition.load();
        RecordSettings s; s.countInBars = 2;
        startTake(rig.engine, 0, 0, 1, s, false);
        rig.render(256);
        require(rig.phase() == RecordControls::recording && rig.engine.playing.load(), "recording while playing starts at once");
        require(rig.engine.pianoRollPosition.load() > before, "the loop that is already playing carries on without restarting");
    }
    {
        Rig rig; // a repeated start request during the count-in does not restart it
        RecordSettings s; s.countInBars = 1;
        startTake(rig.engine, 0, 0, 1, s);
        rig.render(40000);
        rig.engine.recording.startRequested.store(true);
        rig.render(96000 - 40000);
        require(rig.phase() == RecordControls::countIn && !rig.engine.playing.load(), "fixture: still counting in at the end of the bar");
        rig.render(1);
        require(rig.phase() == RecordControls::recording && rig.engine.playing.load(), "the count-in still ends on time after a repeated start request");
    }
    {
        Rig rig; // cancel during the count-in
        RecordSettings s; s.countInBars = 2;
        startTake(rig.engine, 0, 0, 7, s);
        rig.render(30000);
        require(rig.phase() == RecordControls::countIn, "fixture: counting in");
        rig.engine.recording.stopRequested.store(true);
        rig.render(256);
        require(rig.phase() == RecordControls::idle && !rig.engine.playing.load(), "stopping during the count-in cancels without starting playback");
        const auto events = drain(rig.engine);
        require(events.size() == 1 && events[0].kind == RecordEventKind::end && events[0].take == 7, "a cancelled count-in reports its end for that take");
        require(rig.render(200000) == 0 && rig.engine.pianoRollPosition.load() < 0, "nothing plays or clicks after a cancelled count-in");
    }
    std::cout << "PASS: count-in\n";
}

void clickTests() {
    {
        Rig rig; // the count-in always clicks, even with the metronome switched off
        RecordSettings s; s.countInBars = 1; s.metronome = false; s.metronomeVolume = 0.5f;
        startTake(rig.engine, 0, 0, 1, s);
        std::vector<float> out;
        rig.render(96000, 256, &out);
        float peaks[4];
        for (int k = 0; k < 4; ++k) {
            const auto start = static_cast<std::size_t>(24000 * k);
            peaks[k] = peakOf(out, start, 1920);
            require(peaks[k] > 0.1f, "a click on every beat of the count-in");
            require(std::abs(out[start + 12]) > 0.0f, "each click starts on its beat");
            if (k > 0) require(peakOf(out, start - 3, 3) == 0.0f, "silence right before each click");
            require(peakOf(out, start + 2000, 24000 - 2000) == 0.0f, "nothing but the click is heard");
        }
        require(peaks[0] > peaks[1] * 1.25f && closeTo(peaks[1], peaks[2], 1e-4) && closeTo(peaks[2], peaks[3], 1e-4), "the first beat of the bar is accented");
        require(rig.render(100000) == 0, "after the count-in there is no click when the metronome is off");
    }
    {
        Rig rig; // metronome while the transport plays
        RecordSettings s; s.countInBars = 1; s.metronome = true; s.metronomeVolume = 0.5f;
        rig.engine.recording.apply(s);
        rig.engine.playing.store(true);
        std::vector<float> out;
        rig.render(100000, 256, &out);
        const float accent0 = peakOf(out, 0, 1920), beat1 = peakOf(out, 24000, 1920), beat2 = peakOf(out, 48000, 1920),
                    accent4 = peakOf(out, 96000, 1920);
        require(accent0 > 0.1f && beat1 > 0.1f && beat2 > 0.1f, "the metronome clicks on each beat while playing");
        require(accent0 > beat1 * 1.25f && closeTo(accent0, accent4, 1e-4) && closeTo(beat1, beat2, 1e-4), "and accents the first beat of every bar");
        s.metronome = false;
        rig.engine.recording.apply(s);
        rig.render(2000);
        require(rig.render(60000) == 0, "switching the metronome off silences it");
    }
    {
        Rig rig; // not heard when the transport is stopped
        RecordSettings s; s.metronome = true;
        rig.engine.recording.apply(s);
        require(rig.render(60000) == 0, "the metronome is silent while stopped");
    }
    {
        Rig rig; // independent of the master volume, so it stays audible with the mix turned down
        rig.engine.masterControls.gain.store(0.0f);
        RecordSettings s; s.metronome = true;
        rig.engine.recording.apply(s);
        rig.engine.playing.store(true);
        rig.render(20000);
        std::vector<float> out;
        rig.render(30000, 256, &out);
        require(peakOf(out, 0, out.size()) > 0.1f, "the click does not depend on the master fader");
    }
    {
        Rig rig; // volume
        RecordSettings s; s.metronome = true; s.metronomeVolume = 0.25f;
        rig.engine.recording.apply(s);
        rig.engine.playing.store(true);
        std::vector<float> quiet, loud;
        rig.render(1920, 256, &quiet);
        rig.engine.playing.store(false); rig.render(48000);
        s.metronomeVolume = 0.8f;
        rig.engine.recording.apply(s);
        rig.engine.playing.store(true);
        rig.render(1920, 256, &loud);
        require(peakOf(loud, 0, loud.size()) > peakOf(quiet, 0, quiet.size()) * 2.5f, "metronome volume changes the click level");
    }
    std::cout << "PASS: metronome and count-in clicks\n";
}

void captureTests() {
    // A note pressed when the playhead is at step 4 is recorded at tick 960.
    auto runTake = [](int latencySamples, int offsetMs, int& onTick, int& offTick, std::vector<RecordEvent>& all) {
        Rig rig;
        rig.engine.deviceLatencySamples.store(latencySamples);
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
        RecordSettings s; s.latencyOffsetMs = offsetMs;
        startTake(rig.engine, 0, 0, 3, s, false);
        rig.render(23000);
        rig.engine.notes.push(60, 0.8f);
        rig.render(256);
        rig.render(36000 - rig.total);
        rig.engine.notes.push(60, 0.0f);
        rig.render(256);
        rig.engine.recording.stopRequested.store(true);
        rig.render(256);
        all = drain(rig.engine);
        onTick = offTick = -1;
        for (const auto& e : all) {
            if (e.kind == RecordEventKind::noteOn) onTick = e.tick;
            if (e.kind == RecordEventKind::noteOff) offTick = e.tick;
        }
        require(rig.phase() == RecordControls::idle, "the take is over after a stop request");
    };
    int onTick = 0, offTick = 0;
    std::vector<RecordEvent> events;
    runTake(0, 0, onTick, offTick, events);
    require(events.size() == 3 && events[0].kind == RecordEventKind::noteOn && events[0].pitch == 60 && events[1].kind == RecordEventKind::noteOff
            && events[2].kind == RecordEventKind::end, "a take reports note on, note off, then its end");
    require(onTick == 960 && offTick == 1440, "notes are stamped with where the loop was when they were played");
    require(closeTo(events[0].velocity, 0.8, 1e-6) && events[0].cycle == 0 && events[0].take == 3, "velocity, loop pass and take are reported");
    runTake(480, 10, onTick, offTick, events);
    require(onTick == 922 && offTick == 1402, "device latency plus the offset move recorded notes earlier (38 ticks for 20 ms at 120 bpm)");
    runTake(0, -10, onTick, offTick, events);
    require(onTick == 960 + 19, "a negative offset moves them later");

    // The assembler turns those into the note the player meant.
    {
        alien::RecordingAssembler a;
        runTake(0, 0, onTick, offTick, events);
        for (const auto& e : events) a.consume(e);
        require(a.isFinished() && a.notes().size() == 1 && a.notes()[0].startTick == 960 && a.notes()[0].lengthTicks == 480, "events assemble into the played note");
    }

    {
        Rig rig; // hardware MIDI as well as the computer keyboard, with velocity
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 1, s, false);
        rig.render(23000);
        const auto device = rig.engine.midi.beginSession();
        rig.engine.midi.push(device, 0x90, 64, 100);
        rig.render(256);
        rig.engine.midi.push(device, 0x80, 64, 0);
        rig.render(256);
        rig.engine.midi.push(device, 0x95, 72, 50); // another channel
        rig.render(256);
        const auto events = drain(rig.engine);
        require(events.size() == 3 && events[0].pitch == 64 && closeTo(events[0].velocity, 100.0 / 127.0, 1e-3) && events[1].kind == RecordEventKind::noteOff
                && events[2].pitch == 72 && closeTo(events[2].velocity, 50.0 / 127.0, 1e-3), "hardware MIDI notes are recorded with their velocity on any channel");
    }
    {
        Rig rig; // notes are ignored unless the chosen clip is the one looping on its track
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
        RecordSettings s;
        startTake(rig.engine, 0, 1, 1, s, false); // asks for scene 1 while scene 0 plays
        rig.engine.notes.push(60, 0.8f); rig.render(256); rig.engine.notes.push(60, 0.0f); rig.render(256);
        require(drain(rig.engine).empty(), "notes played while the chosen clip is not the playing one are not recorded");
    }
    {
        Rig rig; // and nothing once a take is over, although its target is still set
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 1, s, false);
        rig.render(256);
        rig.engine.recording.stopRequested.store(true);
        rig.render(256);
        drain(rig.engine);
        rig.engine.notes.push(60, 0.8f); rig.render(256); rig.engine.notes.push(60, 0.0f); rig.render(256);
        const auto midi = rig.engine.midi.beginSession();
        rig.engine.midi.push(midi, 0x90, 62, 100); rig.render(256); rig.engine.midi.push(midi, 0x80, 62, 0); rig.render(256);
        require(drain(rig.engine).empty(), "once a take is over, playing records nothing");
    }
    {
        Rig rig; // nothing is recorded outside a take
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
        rig.engine.notes.push(60, 0.8f); rig.render(256); rig.engine.notes.push(60, 0.0f); rig.render(256);
        require(drain(rig.engine).empty(), "playing normally records nothing");
    }
    std::cout << "PASS: note capture and latency compensation\n";
}

void endOfTakeTests() {
    auto setup = [](Rig& rig, std::uint32_t take) {
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
        RecordSettings s;
        startTake(rig.engine, 0, 0, take, s, false);
        rig.render(256);
        require(rig.phase() == RecordControls::recording, "fixture: recording");
        rig.engine.notes.push(60, 0.8f); rig.render(256); // a note still held at the end
    };
    auto endsOnce = [](Rig& rig, std::uint32_t take, const char* message) {
        const auto events = drain(rig.engine);
        int ends = 0;
        for (const auto& e : events) ends += e.kind == RecordEventKind::end && e.take == take;
        require(ends == 1 && rig.phase() == RecordControls::idle, message);
    };
    { Rig rig; setup(rig, 4); rig.engine.recording.stopRequested.store(true); rig.render(256); endsOnce(rig, 4, "a stop request ends the take once"); }
    { Rig rig; setup(rig, 5); rig.engine.playing.store(false); rig.render(256); endsOnce(rig, 5, "stopping playback ends the take"); }
    { Rig rig; setup(rig, 6); rig.engine.patternMode.store(0); rig.render(256); endsOnce(rig, 6, "leaving the clip views ends the take"); }
    { Rig rig; setup(rig, 8); rig.engine.audioDeviceStopped(); endsOnce(rig, 8, "losing the audio device ends the take"); }
    {
        Rig rig; // a refused start says so instead of leaving the caller waiting
        rig.engine.patternMode.store(0);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 9, s);
        rig.render(256);
        const auto events = drain(rig.engine);
        require(events.size() == 1 && events[0].kind == RecordEventKind::refused && events[0].take == 9 && rig.phase() == RecordControls::idle
                && !rig.engine.playing.load(), "outside the clip views a take is refused and reported");
        rig.engine.patternMode.store(1);
        rig.engine.setActiveTracks(4);
        startTake(rig.engine, 15, 0, 10, s); // the track is not in use
        rig.render(256);
        const auto second = drain(rig.engine);
        require(second.size() == 1 && second[0].kind == RecordEventKind::refused && rig.phase() == RecordControls::idle, "a track that is not in use is refused");
        startTake(rig.engine, -1, 0, 11, s, false);
        rig.render(256);
        require(drain(rig.engine).size() == 1 && rig.phase() == RecordControls::idle, "no target is refused");
    }
    {
        Rig rig; // a second start request while recording does not disturb the take
        setup(rig, 12);
        drain(rig.engine);
        rig.engine.recording.targetTrack.store(1);
        rig.engine.recording.startRequested.store(true);
        rig.render(256);
        require(rig.phase() == RecordControls::recording && rig.engine.recording.targetTrack.load() == 1 && drain(rig.engine).empty(),
            "a start request while recording is ignored (no false end)");
    }
    {
        Rig rig; // start and stop in the same block: the take begins and ends
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 13, s, false);
        rig.engine.recording.stopRequested.store(true);
        rig.render(256);
        endsOnce(rig, 13, "pressing record then stop at once leaves nothing running");
    }
    {
        Rig rig; // a device re-prepare completes an active take before transport state is reset
        setup(rig, 14);
        rig.engine.prepare(44100);
        endsOnce(rig, 14, "preparing a restarted device ends the active take");
        require(rig.engine.recording.targetTrack.load() == -1 && rig.engine.recording.targetScene.load() == -1
                && !rig.engine.recording.startRequested.load() && !rig.engine.recording.stopRequested.load(),
            "device prepare clears the recording target and pending requests");
    }
    {
        Rig rig; // a device transition before the first callback refuses the pending take
        RecordSettings s;
        startTake(rig.engine, 0, 0, 15, s);
        rig.engine.prepare(48000);
        const auto events = drain(rig.engine);
        require(events.size() == 1 && events[0].kind == RecordEventKind::refused && events[0].take == 15
                && rig.phase() == RecordControls::idle && rig.engine.recording.targetTrack.load() == -1
                && rig.engine.recording.targetScene.load() == -1,
            "device prepare refuses a pending take instead of leaving stale state");
    }
    {
        Rig rig; // the audio thread independently rejects an out-of-range scene
        RecordSettings s;
        startTake(rig.engine, 0, alien::maxSessionScenes, 16, s, false);
        rig.render(256);
        const auto events = drain(rig.engine);
        require(events.size() == 1 && events[0].kind == RecordEventKind::refused && events[0].take == 16
                && rig.phase() == RecordControls::idle && rig.engine.recording.targetTrack.load() == -1,
            "an invalid target scene is refused before the callback uses recording state");
    }
    std::cout << "PASS: ending a take\n";
}

void monitoringTests() {
    auto prepare = [](Rig& rig) {
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
    };
    {
        Rig rig; // while recording, played notes go through the target track
        prepare(rig);
        alien::TrackSettings muted; muted.mute = true;
        rig.engine.tracks[0].set(muted);
        rig.render(2000);
        rig.engine.notes.push(60, 0.8f);
        require(rig.render(4000) > 0.001, "fixture: with no take the note is heard on the live synth even though track 1 is muted");
        rig.engine.notes.push(60, 0.0f);
        rig.render(30000);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 1, s, false);
        rig.render(2048);
        rig.engine.notes.push(60, 0.8f);
        const double heard = rig.render(6000);
        require(heard < 1.0e-6, "while recording, notes sound through the armed track, so its mute applies");
        rig.engine.notes.push(60, 0.0f);
        rig.render(256);
        rig.engine.recording.stopRequested.store(true);
        rig.render(30000);
        rig.engine.notes.push(62, 0.8f);
        require(rig.render(4000) > 0.001, "after the take the live synth is back");
        rig.engine.notes.push(62, 0.0f);
        rig.render(30000);
        require(rig.render(2048) == 0, "no note is left sounding after monitoring ends");
    }
    {
        Rig rig; // unmuted: heard through the track, and released cleanly when the take ends with a key still down
        prepare(rig);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 1, s, false);
        rig.render(1024);
        rig.engine.notes.push(60, 0.8f);
        require(rig.render(6000) > 0.001, "the armed track's own sound is heard while recording");
        rig.engine.recording.stopRequested.store(true); // key still held
        rig.render(256);
        rig.render(24000);
        require(rig.render(4096) == 0, "a key held when the take ends does not stick");
        drain(rig.engine);
    }
    {
        Rig rig; // hardware MIDI is monitored the same way, on the target track
        prepare(rig);
        alien::TrackSettings muted; muted.mute = true;
        rig.engine.tracks[0].set(muted);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 1, s, false);
        rig.render(2048);
        const auto device = rig.engine.midi.beginSession();
        rig.engine.midi.push(device, 0x90, 60, 110);
        require(rig.render(6000) < 1.0e-6, "hardware MIDI also sounds through the armed track while recording");
    }
    {
        Rig rig; // a drum-sampler track without samples stays silent and safe
        prepare(rig);
        alien::TrackSettings drums; drums.instrument = 1;
        rig.engine.tracks[0].set(drums);
        rig.render(2048);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 1, s, false);
        rig.render(2048);
        rig.engine.notes.push(36, 0.9f);
        rig.render(4000);
        rig.engine.recording.stopRequested.store(true);
        require(rig.render(4000) >= 0.0, "monitoring a drum track is safe");
    }
    std::cout << "PASS: monitoring through the armed track\n";
}

void realTimeSafetyTests() {
    Rig rig;
    queueClip(rig.engine, 0, 0);
    rig.engine.playing.store(true);
    rig.render(1000);
    RecordSettings s; s.metronome = true; s.countInBars = 1;
    startTake(rig.engine, 0, 0, 1, s, false);
    rig.render(512);
    std::array<float, 256> left{}, right{};
    float* outputs[]{left.data(), right.data()};
    const auto before = allocationCount;
    const auto device = rig.engine.midi.beginSession();
    for (int i = 0; i < 400; ++i) {
        if (i % 7 == 0) rig.engine.notes.push(60 + i % 12, 0.8f);
        if (i % 7 == 3) rig.engine.notes.push(60 + (i - 3) % 12, 0.0f);
        if (i % 11 == 0) rig.engine.midi.push(device, 0x90, 50 + i % 20, 90);
        if (i % 11 == 5) rig.engine.midi.push(device, 0x80, 50 + (i - 5) % 20, 0);
        rig.engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 256, {});
    }
    rig.engine.recording.stopRequested.store(true);
    rig.engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 256, {});
    startTake(rig.engine, 0, 0, 2, s, false);
    rig.engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 256, {});
    rig.engine.audioDeviceStopped();
    require(allocationCount == before, "recording, the count-in and the metronome never allocate on the audio thread");
    // A very busy player cannot overrun the ring unnoticed.
    drain(rig.engine);
    const auto droppedBefore = rig.engine.recording.events.droppedCount();
    std::size_t pushed = 0;
    while (rig.engine.recording.events.droppedCount() == droppedBefore && pushed < 20000) {
        rig.engine.recording.events.push(on(60, 0, 0));
        ++pushed;
    }
    require(rig.engine.recording.events.droppedCount() == droppedBefore + 1 && pushed == alien::RecordEventRing::capacity, "an overrun is counted");
    std::cout << "PASS: recording is real-time safe\n";
}

// --- The controller --------------------------------------------------------------

struct ControllerRig {
    // ProjectController owns several complete project snapshots. Keep the two
    // production-sized fixtures off the small default Windows test stack.
    std::unique_ptr<ToneEngine> engineStorage{std::make_unique<ToneEngine>()};
    ToneEngine& engine{*engineStorage};
    std::unique_ptr<alien::ProjectController> controllerStorage{std::make_unique<alien::ProjectController>(engine)};
    alien::ProjectController& controller{*controllerStorage};
    std::vector<alien::ProjectController::RecordingOutcome> outcomes;
    long long total = 0;
    ControllerRig() {
        engine.prepare(48000);
        alien::command::routeMidiRecordingEdits(controller);
        controller.onRecordingFinished = [this](const alien::ProjectController::RecordingOutcome& o) { outcomes.push_back(o); };
        controller.pushDocumentToEngine();
        engine.patternMode.store(1);
    }
    double render(long long samples, int chunk = 256, std::vector<float>* keep = nullptr) {
        double energy = 0;
        std::array<float, 1024> left{}, right{};
        while (samples > 0) {
            const int count = static_cast<int>(std::min<long long>(samples, chunk));
            float* outputs[]{left.data(), right.data()};
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, count, {});
            for (int i = 0; i < count; ++i) {
                energy += static_cast<double>(left[static_cast<std::size_t>(i)]) * left[static_cast<std::size_t>(i)];
                if (keep) keep->push_back(left[static_cast<std::size_t>(i)]);
            }
            samples -= count; total += count;
            controller.pollRecording();
        }
        return energy;
    }
    // Plays the clip on track 0 and gets it going.
    void playClip(int scene = 0) {
        controller.launchClip(0, scene);
        engine.playing.store(true);
        render(1000);
    }
    void tap(int note, long long holdSamples) {
        engine.notes.push(note, 0.8f);
        render(256);
        render(holdSamples - 256);
        engine.notes.push(note, 0.0f);
        render(256);
    }
    const PianoRollNote* find(int pitch, int track = 0, int scene = 0) const {
        const auto& p = controller.document().clip(track, scene).notes();
        for (std::size_t i = 0; i < p.notes.size(); ++i) if (p.notes[i].pitch == pitch) return &p.notes[i];
        return nullptr;
    }
    int count(int track = 0, int scene = 0) const { return static_cast<int>(controller.document().clip(track, scene).notes().notes.size()); }
};

PianoRollPattern twoNotes() {
    PianoRollPattern p;
    p.add(60, 0.0, 1.0);
    p.add(67, 8.0, 1.0);
    return p;
}

void overdubTests() {
    ControllerRig rig;
    auto& c = rig.controller;
    alien::test::setNotes(c, 0, 0, twoNotes(), "Add notes");
    const auto labelBefore = c.undoLabel();
    const auto submit = c.recordMidiNotes;
    bool submitted = false;
    c.recordMidiNotes = [&](int track, int scene, const PianoRollPattern& notes) {
        submitted = true;
        require(!c.isRecording(), "the take releases note ownership before submitting the command");
        const auto before = c.document();
        const auto prediction = alien::command::CommandEngine(c).preview(alien::command::SetClipNotes{
            track, scene, std::make_shared<const PianoRollPattern>(notes)});
        require(prediction.ok && prediction.changed && alien::sameContent(before, c.document()),
            "completed take Preview is pure");
        const auto error = submit(track, scene, notes);
        require(error.isEmpty(), "take command accepts the finished take");
        require(alien::serializeSessionProject(alien::toProjectData(prediction.after)) == alien::serializeSessionProject(alien::toProjectData(c.document())), "take command values match Preview");
        return error;
    };
    rig.playClip();
    const auto start = c.startRecording();
    require(start.started && start.reason.isEmpty() && c.isRecording() && c.recordingTrack() == 0 && c.recordingScene() == 0, "recording starts on the selected clip");
    require(!c.startRecording().started, "a second start is refused while recording");
    rig.render(23000);
    rig.tap(64, 11744); // pressed when the playhead is at step 4, held 2 steps... (total 36000 at release)
    // Still recording: the note just played is already part of the loop on its next pass.
    rig.render(384000 + 25000 - rig.total);
    require(c.isRecording() && rig.render(2000) > 0.0005, "the loop plays back what has been recorded so far while the take continues");
    c.stopRecording();
    rig.render(512);
    require(!c.isRecording() && rig.outcomes.size() == 1 && submitted, "the take finishes through the command adapter and reports once");
    const auto& outcome = rig.outcomes[0];
    require(outcome.notesAdded == 1 && !outcome.replaced && !outcome.refused && !outcome.discarded && !outcome.noteLimitReached
            && outcome.droppedEvents == 0 && outcome.track == 0 && outcome.scene == 0, "the outcome says one note was added");
    require(rig.count() == 3 && rig.find(60) != nullptr && rig.find(67) != nullptr, "overdub keeps the notes that were already there");
    const auto* played = rig.find(64);
    require(played != nullptr && closeTo(played->startStep, 4.0, 0.005) && played->lengthSteps > 1.5 && played->lengthSteps < 2.6
            && closeTo(played->velocity, 0.8, 0.01), "the recorded note is where and how it was played");
    require(c.canUndo() && c.undoLabel() == "Record MIDI" && c.undoLabel() != labelBefore, "the take is one undo step");
    require(c.undo() && rig.count() == 2 && rig.find(64) == nullptr, "undo removes the whole take at once");
    require(c.undoLabel() == labelBefore, "and nothing else");
    require(c.redo() && rig.count() == 3 && rig.find(64) != nullptr, "redo brings it back");
    // And the finished clip keeps playing it.
    rig.render(2 * 384000 + 25000 - rig.total);
    require(rig.render(2000) > 0.0005, "the recorded note keeps playing on later passes");
    std::cout << "PASS: overdub\n";
}

// T1-04 E1: recording at the compiled limits. With every track and scene in use, a take on the last
// track's clip in the last scene records there, is one undo step, and plays back from that cell.
// REQ-01: notes played onto the Song timeline with an instrument track armed. Each loop pass is a take.
void songMidiTakeTests() {
    {
        alien::SongMidiAssembler a;
        a.reset(3840);
        auto event = [](RecordEventKind kind, int pitch, int cycle, int tick) {
            alien::RecordEvent e; e.kind = kind; e.pitch = static_cast<std::uint8_t>(pitch); e.velocity = 0.8f; e.cycle = cycle; e.tick = tick; return e;
        };
        a.consume(event(RecordEventKind::noteOn, 60, 0, 960));
        a.consume(event(RecordEventKind::noteOff, 60, 0, 1920));
        a.consume(event(RecordEventKind::noteOn, 64, 0, 3000));   // held over the loop's end
        a.consume(event(RecordEventKind::noteOff, 64, 1, 100));
        a.consume(event(RecordEventKind::noteOn, 67, 1, 480));    // still held when recording ends
        a.consume(event(RecordEventKind::end, 0, 1, 1440));
        const auto& passes = a.passes();
        require(passes.size() == 2 && passes.at(0).size() == 2 && passes.at(1).size() == 1, "notes are kept by pass");
        require(passes.at(0)[1].length == 840 && passes.at(1)[0].length == 960, "held notes are cut at the loop's end and at the end");
    }
    ControllerRig rig;
    auto& c = rig.controller;
    alien::command::routeAudioRecordingEdits(c);
    rig.engine.patternMode.store(2);
    require(alien::command::CommandEngine(c).execute(alien::command::InsertDevice{alien::RackStage::track, 0, -1,
                alien::PluginState{"<PLUGIN name=\"Synth\" format=\"VST3\" isInstrument=\"1\"/>", {}}}).ok, "give the track an instrument");
    require(c.setTrackArmed(0, true), "arm it");
    auto settings = c.document().recording; settings.countInBars = 0;
    require(c.applyRecordSettings(settings), "no count-in");
    std::vector<alien::ProjectController::SongTakeOutcome> songOutcomes;
    c.onSongTakeFinished = [&](const alien::ProjectController::SongTakeOutcome& o) { songOutcomes.push_back(o); };
    require(c.startSongTake({}, 48000, 0).started, "a MIDI take starts without any audio input");
    rig.render(48000);
    rig.tap(62, 24000);
    c.stopRecording();
    rig.render(1024);
    const auto& timeline = c.document().timeline;
    require(!c.isRecording() && songOutcomes.size() == 1 && songOutcomes[0].notes == 1, "the take ends with its note");
    require(timeline.takes.size() == 1 && timeline.regions.size() == 1 && timeline.takes[0].ownsClip(), "one take, placed on the Song");
    require(c.document().contentOf(alien::library::ClipId{timeline.takes[0].clip}).pattern->notes.size() == 1, "the take keeps its note");
    auto saved = std::make_unique<alien::SessionProjectData>(); juce::String error;
    auto& loaded = *saved;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(c.document())), loaded, error)
            && loaded.timeline.takes.size() == 1, "a MIDI take saves and loads");
    require(c.undo() && c.document().timeline.takes.empty() && c.document().timeline.regions.empty(), "one Undo removes it");
    std::cout << "PASS: MIDI takes on the Song\n";
}

// REQ-01: armed tracks without a plug-in record notes too, and several in one take, each from its own MIDI input.
void songMultiTrackNoteTests() {
    ControllerRig rig;
    auto& c = rig.controller;
    alien::command::routeAudioRecordingEdits(c);
    rig.engine.patternMode.store(2);
    std::vector<alien::ProjectController::SongTakeOutcome> outcomes;
    c.onSongTakeFinished = [&](const alien::ProjectController::SongTakeOutcome& o) { outcomes.push_back(o); };
    auto settings = c.document().recording; settings.countInBars = 0;
    require(c.applyRecordSettings(settings), "no count-in");

    require(c.recordsSongNotes(0, 0) && !c.recordsSongNotes(0, 2), "a plain empty track records audio when it has an input for it");
    require(c.setTrackInput(1, 1, false) && !c.recordsSongNotes(1, 0), "a chosen audio input records audio");
    require(c.setTrackInput(1, 0, false), "restore the input");
    alien::test::setNotes(c, 2, 0, twoNotes(), "Add notes");
    require(c.recordsSongNotes(2, 2), "a track holding notes records notes");

    require(c.setTrackMidiInput(0, -1, 1) && c.setTrackMidiInput(1, -1, 2), "a MIDI channel for each track");
    require(c.setTrackArmed(0, true) && c.setTrackArmed(1, true), "arm both");
    c.selectClip(1, 0);
    require(c.startSongTake({}, 48000, 2).started && c.songNoteTracks() == std::vector<int>({0, 1}) && c.songTakeTracks().empty(),
            "both tracks record notes");
    rig.render(24000);
    const auto device = rig.engine.midi.beginSession();
    rig.engine.midi.push(device, 0x90, 60, 100);
    rig.engine.midi.push(device, 0x91, 67, 100);
    rig.render(12000);
    rig.engine.midi.push(device, 0x80, 60, 0);
    rig.engine.midi.push(device, 0x81, 67, 0);
    rig.render(512);
    rig.tap(72, 12000);   // the computer keyboard goes to the selected track
    c.stopRecording();
    rig.render(1024);
    require(!c.isRecording() && outcomes.size() == 1 && outcomes[0].noteTracks == 2 && outcomes[0].notes == 3 && outcomes[0].problems.isEmpty(),
            "one take ends with every note");
    const auto& timeline = c.document().timeline;
    std::vector<std::vector<int>> pitches(2);
    for (const auto& region : timeline.regions) {
        if (!region.clip || region.row > 1) continue;
        const auto content = c.document().contentOf(alien::library::ClipId{region.clip});
        for (const auto& note : content.notes().notes) pitches[static_cast<std::size_t>(region.row)].push_back(note.pitch);
        std::sort(pitches[static_cast<std::size_t>(region.row)].begin(), pitches[static_cast<std::size_t>(region.row)].end());
    }
    require(pitches[0] == std::vector<int>({60}) && pitches[1] == std::vector<int>({67, 72}), "each track has its own notes");
    require(c.undo() && c.document().timeline.takes.empty(), "one Undo removes both");
    std::cout << "PASS: notes on several Song tracks\n";
}

// MIDI-02: a track's Notes/Audio switch, controllers and pitch bend in Song takes, and punch on a take of notes.
void songNoteTakeOptionTests() {
    {
        alien::SongMidiAssembler a;
        a.reset(7680, 3840, 7680);   // punch over the second bar
        auto event = [](RecordEventKind kind, int pitch, int tick, int value = 0) {
            alien::RecordEvent e; e.kind = kind; e.pitch = static_cast<std::uint8_t>(pitch); e.velocity = 0.8f; e.tick = tick;
            e.bendCents = static_cast<std::int16_t>(value); return e;
        };
        a.consume(event(RecordEventKind::noteOn, 60, 960));
        a.consume(event(RecordEventKind::noteOff, 60, 1920));     // wholly before the punch-in
        a.consume(event(RecordEventKind::controller, 64, 2000, 127));
        a.consume(event(RecordEventKind::noteOn, 62, 3000));      // held across the punch-in
        a.consume(event(RecordEventKind::noteOff, 62, 4800));
        a.consume(event(RecordEventKind::controller, 128, 5000, 12000));
        a.consume(event(RecordEventKind::noteOn, 65, 7200));      // held across the punch-out
        a.consume(event(RecordEventKind::noteOff, 65, 8000));
        a.consume(event(RecordEventKind::controller, 64, 7800, 0));
        a.consume(event(RecordEventKind::noteOn, 67, 7700));      // wholly after it
        a.consume(event(RecordEventKind::end, 0, 8100));
        const auto& notes = a.passes().at(0);
        require(notes.size() == 2 && notes[0].start == 3840 && notes[0].length == 960 && notes[1].start == 7200 && notes[1].length == 480,
                "notes are cut to the punch range");
        const auto& moved = a.controls().at(0);
        require(moved.size() == 2 && moved[0].tick == 3840 && moved[0].value == 127 && moved[1].controller == 128 && moved[1].value == 12000,
                "a controller held at the punch-in is kept there, and later moves only inside the range");
    }
    {
        ControllerRig rig;
        auto& c = rig.controller;
        alien::command::routeAudioRecordingEdits(c);
        rig.engine.patternMode.store(2);
        require(!c.recordsSongNotes(0, 2), "a plain empty track records audio");
        alien::command::CommandEngine commands(c);
        require(commands.execute(alien::command::SetTrackInput{0, 0, false, 1}).changed && c.recordsSongNotes(0, 2), "switched to notes");
        require(commands.execute(alien::command::InsertDevice{alien::RackStage::track, 1, -1,
                    alien::PluginState{"<PLUGIN name=\"Synth\" format=\"VST3\" isInstrument=\"1\"/>", {}}}).ok, "an instrument on track 2");
        require(commands.execute(alien::command::SetTrackInput{1, 0, false, 2}).changed && !c.recordsSongNotes(1, 2),
                "the switch beats the instrument");
        require(!commands.execute(alien::command::SetTrackInput{1, 0, false, 3}).ok, "only the three choices");
        require(!commands.execute(alien::command::SetTrackInput{1, 0, false}).changed && !c.recordsSongNotes(1, 2),
                "choosing an input leaves the switch alone");
        auto saved = std::make_unique<alien::SessionProjectData>(); juce::String error;
        require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(c.document())), *saved, error)
                && saved->trackSettings[0].recordMode == alien::TrackRecordMode::notes
                && saved->trackSettings[1].recordMode == alien::TrackRecordMode::audio, "the switch saves and loads");
        require(c.undo() && c.recordsSongNotes(1, 2), "undo restores it");
        auto* args = new juce::DynamicObject;
        args->setProperty("track", 0); args->setProperty("input", 0); args->setProperty("stereo", false); args->setProperty("record", 2);
        const auto parsed = alien::command::parse("SetTrackInput", juce::var{args}, error);
        require(parsed && std::get<alien::command::SetTrackInput>(*parsed).record == 2, "a script can set it");
    }
    {
        ControllerRig rig;
        auto& c = rig.controller;
        alien::command::routeAudioRecordingEdits(c);
        rig.engine.patternMode.store(2);
        std::vector<alien::ProjectController::SongTakeOutcome> outcomes;
        c.onSongTakeFinished = [&](const alien::ProjectController::SongTakeOutcome& o) { outcomes.push_back(o); };
        auto settings = c.document().recording; settings.countInBars = 0; settings.punch = true;
        require(c.applyRecordSettings(settings), "punch on, no count-in");
        require(alien::command::CommandEngine(c).batch({alien::command::SetSongLoop{3840, 7680, false}}, "Loop").ok, "the punch range");
        require(c.setTrackArmed(0, true), "arm");
        require(c.startSongTake({}, 48000, 0).started, "start");
        const auto device = rig.engine.midi.beginSession();
        auto send = [&](int status, int data1, int data2) { rig.engine.midi.push(device, status, data1, data2); };
        rig.render(72000);                       // three beats in, before the punch
        send(0xb0, 64, 127); send(0x90, 62, 100);
        rig.render(48000);                       // one beat into the range
        send(0x80, 62, 0); send(0xe0, 0, 96); send(0x90, 64, 100);
        rig.render(24000);
        send(0x80, 64, 0);
        rig.render(36000);
        send(0x90, 65, 100);                     // still held at the punch-out
        rig.render(48000);
        require(!c.isRecording() && outcomes.size() == 1 && outcomes[0].notes == 3, "the take ends by itself at the punch-out");
        const auto& timeline = c.document().timeline;
        require(timeline.takes.size() == 1 && timeline.takes[0].start == 3840 && timeline.takes[0].length == 3840, "the take covers the range");
        const auto content = c.document().contentOf(alien::library::ClipId{timeline.takes[0].clip});
        const auto& pattern = content.notes();
        require(pattern.notes.size() == 3, "three notes");
        int firstStart = 3840, lastEnd = 0;
        for (const auto& note : pattern.notes) {
            const int start = alien::PianoRollPattern::toTicks(note.startStep), held = alien::PianoRollPattern::toTicks(note.lengthSteps);
            firstStart = std::min(firstStart, start); lastEnd = std::max(lastEnd, start + held);
        }
        require(firstStart == 0 && lastEnd == 3840, "notes are cut at the punch-in and the punch-out");
        const auto has = [&](int controller, int value) {
            return std::any_of(pattern.controllers.begin(), pattern.controllers.end(),
                               [&](const auto& p) { return p.controller == controller && p.value == value; });
        };
        require(has(64, 127) && has(128, 12288), "the take keeps the pedal and the pitch bend");
    }
    std::cout << "PASS: Song note take options\n";
}

void recordingAtTheLimitsTests() {
    ControllerRig rig;
    auto& c = rig.controller;
    while (c.addTrack()) {}
    while (c.addScene()) {}
    const int track = alien::maxSessionTracks - 1, scene = alien::maxSessionScenes - 1;
    require(c.document().trackCount() == alien::maxSessionTracks && c.document().sceneCount() == alien::maxSessionScenes,
            "fixture: every track and scene");
    alien::test::setNotes(c, track, scene, twoNotes(), "Add notes");
    c.selectClip(track, scene);
    c.launchClip(track, scene);
    rig.engine.playing.store(true);
    rig.render(1000);
    const auto start = c.startRecording();
    require(start.started && c.recordingTrack() == track && c.recordingScene() == scene, "a take starts on the last track's last-scene clip");
    rig.render(23000);
    rig.tap(64, 11744);
    c.stopRecording();
    rig.render(512);
    require(!c.isRecording() && rig.outcomes.size() == 1 && rig.outcomes[0].notesAdded == 1
            && rig.outcomes[0].track == track && rig.outcomes[0].scene == scene, "the take ends in the last cell");
    require(rig.count(track, scene) == 3 && rig.find(64, track, scene) != nullptr && rig.count(0, 0) == 0,
            "the played note lands in the last cell and nowhere else");
    require(c.undoLabel() == "Record MIDI" && c.undo() && rig.count(track, scene) == 2 && c.redo() && rig.count(track, scene) == 3,
            "the take is one undo step");
    rig.render(2 * 384000);
    require(rig.render(2000) > 0.0005, "the last cell plays back what was recorded");
    std::cout << "PASS: recording at the limits\n";
}

void recordingCommandBoundaryTests() {
    ControllerRig rig;
    auto& c = rig.controller;
    alien::test::setNotes(c, 0, 0, twoNotes(), "Add notes");
    const auto submit = c.recordMidiNotes;
    require(c.undo() && c.canRedo(), "fixture: redo exists before a no-op");
    require(submit(0, 0, c.document().clip(0, 0).notes()).isEmpty() && c.canRedo(),
        "unchanged recorded notes preserve redo");
    require(c.redo(), "restore the clip");
    const auto before = c.document();
    const auto label = c.undoLabel();
    require(submit(-1, 0, twoNotes()).isNotEmpty() && alien::sameContent(before, c.document())
        && c.undoLabel() == label, "the recording adapter returns command refusal without edits");
    c.recordMidiNotes = {};
    require(!c.startRecording().started && !c.isRecording() && !rig.engine.recording.startRequested.load(),
        "a missing command route refuses before starting capture");
    c.recordMidiNotes = submit;
    auto settings = c.document().recording;
    settings.replace = true;
    alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
    rig.playClip();
    const auto historyLabel = c.undoLabel();
    require(c.startRecording().started, "start a replace take through the command route");
    rig.render(12000);
    rig.tap(72, 6000);
    c.setExternalBusy(true); // completion must obey the same command guard as editor changes
    c.stopRecording();
    rig.render(512);
    c.setExternalBusy(false);
    require(rig.outcomes.size() == 1 && rig.outcomes[0].discarded && rig.outcomes[0].notesAdded == 0
        && rig.outcomes[0].error.contains("busy") && rig.count() == 2 && c.undoLabel() == historyLabel,
        "failed take submission reports refusal and preserves notes and history");
    rig.render(384000 + 100 - rig.total);
    require(rig.render(2000) > 0.01, "failed replace submission restores original playback");
}

void replaceTests() {
    // A long first note, so there is plenty of old sound to silence at the start of the take.
    PianoRollPattern oldNotes;
    oldNotes.add(60, 0.0, 8.0);
    oldNotes.add(67, 8.0, 1.0);
    ControllerRig overdub; // reference: an overdub take keeps hearing the old notes
    alien::test::setNotes(overdub.controller, 0, 0, oldNotes, "Add notes");
    overdub.playClip();
    require(overdub.controller.startRecording().started, "fixture: an overdub take");
    overdub.render(12000);
    const double kept = overdub.render(6000);
    require(kept > 0.01, "fixture: the old note is heard during an overdub");

    for (const bool recordNotes : {true, false}) {
        ControllerRig rig;
        auto& c = rig.controller;
        alien::test::setNotes(c, 0, 0, oldNotes, "Add notes");
        RecordSettings s = c.document().recording;
        s.replace = true;
        alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{s}, "recordSettings");
        const auto label = c.undoLabel();
        rig.playClip();
        require(c.startRecording().started, "a replace take starts");
        rig.render(12000);
        const double silenced = rig.render(6000);
        require(silenced < kept * 0.001, "replace plays the clip without its old notes, so only the new take is heard");
        if (recordNotes) {
            rig.tap(72, 6000);
            c.stopRecording();
            rig.render(512);
            require(rig.outcomes.size() == 1 && rig.outcomes[0].replaced && rig.outcomes[0].notesAdded == 1, "a replace take reports the one new note");
            require(rig.count() == 1 && rig.find(72) != nullptr && rig.find(60) == nullptr && rig.find(67) == nullptr, "the old notes are replaced");
            require(c.undoLabel() == "Record MIDI" && c.undo() && rig.count() == 2 && rig.find(60) != nullptr && rig.find(67) != nullptr,
                "undo brings the old notes back");
        } else {
            c.stopRecording();
            rig.render(512);
            require(rig.outcomes.size() == 1 && rig.outcomes[0].notesAdded == 0 && !rig.outcomes[0].refused, "a take with no notes reports that nothing was recorded");
            require(rig.count() == 2 && c.undoLabel() == label, "playing nothing keeps the old notes and adds no undo step");
            rig.render(384000 + 100 - rig.total);
            require(rig.render(2000) > 0.01, "the clip's old notes sound again on the next pass");
        }
    }
    std::cout << "PASS: replace\n";
}

void countInIntegrationTests() {
    ControllerRig rig;
    auto& c = rig.controller;
    require(c.document().recording.countInBars == 1, "the default is a one-bar count-in");
    require(c.startRecording().started, "record from a stop");
    rig.render(96000 + 24000, 193);
    require(rig.engine.playing.load() && rig.engine.recording.phase.load() == RecordControls::recording, "the count-in has ended and the take is running");
    rig.tap(65, 12000);
    c.stopRecording();
    rig.render(512);
    const auto* note = rig.find(65);
    require(rig.outcomes.size() == 1 && rig.count() == 1 && note != nullptr && closeTo(note->startStep, 4.0, 0.005),
        "a note played one beat after the count-in lands one beat into the clip");
    require(rig.engine.playing.load(), "the transport keeps running after a take, like other recorders");

    // Latency compensation reaches the recorded position.
    ControllerRig compensated;
    compensated.engine.deviceLatencySamples.store(960); // 20 ms
    auto s = compensated.controller.document().recording;
    s.countInBars = 0;
    alien::command::CommandEngine(compensated.controller).execute(alien::command::SetRecordSettings{s}, "recordSettings");
    require(compensated.controller.startRecording().started, "record with no count-in");
    compensated.render(24000);
    compensated.tap(65, 6000);
    compensated.controller.stopRecording();
    compensated.render(512);
    const auto* shifted = compensated.find(65);
    require(shifted != nullptr && closeTo(shifted->startStep, (960.0 - 38.0) / 240.0, 0.01), "the device's output latency is compensated automatically");
    std::cout << "PASS: count-in through the controller\n";
}

void refusalAndGuardTests() {
    {
        ControllerRig rig;
        auto& c = rig.controller;
        rig.engine.patternMode.store(0);
        auto r = c.startRecording();
        require(!r.started && r.reason.contains("Piano Roll") && !c.isRecording(), "recording needs a clip view");
        rig.engine.patternMode.store(1);
        auto clip = std::make_shared<alien::SessionAudioClip>();
        clip->sampleRate = 8000; clip->channels = 1; clip->frames = 80; clip->left.assign(80, 0.1f); clip->buildWaveform();
        require(alien::command::installDecodedAudio(c,juce::File("/tmp/not-there.wav"), 1, 2, clip).ok, "fixture: an audio clip");
        c.selectClip(1, 2);
        r = c.startRecording();
        require(!r.started && r.reason.contains("audio") && !c.isRecording() && !rig.engine.recording.active(), "a clip that holds audio cannot be recorded into");
        c.selectClip(0, 0);
        require(c.startRecording().started, "a MIDI clip can");
    }
    {
        ControllerRig rig; // undo, redo and edits to the clip wait until the take ends
        auto& c = rig.controller;
        alien::test::setNotes(c, 0, 0, twoNotes(), "Add notes");
        rig.playClip();
        require(c.startRecording().started, "start");
        rig.render(512);
        PianoRollPattern other;
        other.add(40, 0.0, 1.0);
        alien::test::setNotes(c, 0, 0, other);
        require(rig.count() == 2 && rig.find(60) != nullptr, "the clip being recorded cannot be edited under the take");
        alien::test::setNotes(c, 0, 1, other);
        require(rig.count(0, 1) == 1, "other clips can");
        require(!c.undo() && !c.redo() && c.isRecording(), "undo and redo wait until the take ends");
        c.stopRecording();
        rig.render(512);
        require(!c.isRecording() && c.undo(), "and work again afterwards");
    }
    {
        ControllerRig rig; // opening or starting another project drops the take
        auto& c = rig.controller;
        rig.playClip();
        require(c.startRecording().started, "start");
        rig.render(2000);
        rig.tap(60, 3000);
        c.newProject();
        require(!c.isRecording() && rig.outcomes.empty(), "a new project abandons the take without keeping it");
        rig.render(2000);
        require(!rig.engine.recording.active() && rig.count() == 0, "the engine is idle and the new project is untouched");
        require(c.startRecording().started, "recording works again in the new project");
    }
    {
        // Opening a saved project replaces the whole document, so it drops the take too.
        const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioRecordOpen", "", false);
        require(root.createDirectory().wasOk(), "temp directory");
        const auto song = root.getChildFile("Song.alienstudio");
        {
            ControllerRig saver;
            alien::command::CommandEngine(saver.controller).execute(alien::command::SetTempo{133});
            bool done = false, ok = false;
            saver.controller.writeProject(song, false, [&](bool r) { ok = r; done = true; });
            for (int i = 0; i < 400 && !done; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
            require(done && ok, "fixture: a saved project");
        }
        ControllerRig rig;
        auto& c = rig.controller;
        rig.playClip();
        require(c.startRecording().started, "start");
        rig.render(2000);
        c.openProject(song);
        for (int i = 0; i < 400 && c.isBusy(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        require(!c.isBusy() && c.document().bpm == 133, "fixture: the project opened");
        require(!c.isRecording() && rig.outcomes.empty(), "opening a project abandons the take without keeping it");
        rig.render(2000);
        require(!rig.engine.recording.active(), "and the engine is idle again");
        root.deleteRecursively();
    }
    {
        ControllerRig rig; // deleting a track renumbers everything, so the take is dropped
        auto& c = rig.controller;
        rig.playClip();
        require(c.startRecording().started, "start");
        rig.render(2000);
        require(c.deleteTrack(2) && !c.isRecording() && rig.outcomes.empty(), "removing a track abandons the take");
        rig.render(2000);
        require(!rig.engine.recording.active(), "and the engine stops recording");
    }
    {
        ControllerRig rig; // cancelling before the engine has heard the request
        auto& c = rig.controller;
        require(c.startRecording().started, "start");
        c.stopRecording();
        require(!c.isRecording() && rig.outcomes.size() == 1 && rig.outcomes[0].notesAdded == 0 && !rig.outcomes[0].refused,
            "pressing record twice quickly cancels cleanly");
        rig.render(2000);
        require(!rig.engine.recording.active() && !rig.engine.playing.load(), "and nothing was started");
    }
    {
        ControllerRig rig; // the engine could not start it
        auto& c = rig.controller;
        require(c.startRecording().started, "start");
        rig.engine.patternMode.store(0); // the view changed before the engine looked
        rig.render(512);
        require(!c.isRecording() && rig.outcomes.size() == 1 && rig.outcomes[0].refused, "a refused take is reported as refused");
    }
    {
        ControllerRig rig; // the view changes during a take: what was played is kept
        auto& c = rig.controller;
        rig.playClip();
        require(c.startRecording().started, "start");
        rig.render(23000);
        rig.tap(64, 6000);
        rig.engine.patternMode.store(0);
        rig.render(512);
        require(!c.isRecording() && rig.outcomes.size() == 1 && rig.outcomes[0].notesAdded == 1 && rig.count() == 1,
            "leaving the view ends the take and keeps the notes played so far");
    }
    {
        ControllerRig rig; // a clip that fills up
        auto& c = rig.controller;
        PianoRollPattern full;
        for (int i = 0; i < static_cast<int>(PianoRollPattern::maxNotes); ++i) full.add(60 + i % 12, i % 64, 0.5);
        alien::test::setNotes(c, 0, 0, full, "Fill");
        const auto label = c.undoLabel();
        rig.playClip();
        require(c.startRecording().started, "start");
        rig.render(23000);
        rig.tap(64, 3000);
        c.stopRecording();
        rig.render(512);
        require(rig.outcomes.size() == 1 && rig.outcomes[0].notesAdded == 0 && rig.outcomes[0].noteLimitReached && rig.count() == PianoRollPattern::maxNotes && c.undoLabel() == label,
            "a full clip is left alone and the take says why");
    }
    std::cout << "PASS: refusals, guards and abandoned takes\n";
}

void launchTests() {
    // Recording into a clip that is not the one playing waits for it to launch, and only notes played after that count.
    ControllerRig rig;
    auto& c = rig.controller;
    rig.playClip(0);
    c.selectClip(0, 1);
    require(c.startRecording().started, "record into a clip that is not playing");
    rig.engine.notes.push(60, 0.8f); rig.render(256); rig.engine.notes.push(60, 0.0f);
    rig.render(2000);
    rig.render(96000 - rig.total + 1); // the launch lands on the next bar line
    require(rig.engine.activePianoRollClip[0].load() == 1, "the chosen clip launches at the next bar");
    rig.render(12000 - 1);
    rig.tap(67, 4000);
    c.stopRecording();
    rig.render(512);
    require(rig.outcomes.size() == 1 && rig.outcomes[0].notesAdded == 1 && rig.count(0, 1) == 1 && rig.count(0, 0) == 0,
        "only the note played after the clip launched is recorded, into that clip");
    require(closeTo(rig.find(67, 0, 1)->startStep, 2.0, 0.02), "and it is placed relative to the clip's own start");
    std::cout << "PASS: recording into a clip that is not playing\n";
}

void settingsPersistenceTests() {
    ControllerRig rig;
    auto& c = rig.controller;
    auto s = c.document().recording;
    s.metronome = true; s.countInBars = 2; s.metronomeVolume = 0.8f; s.latencyOffsetMs = 15; s.replace = true;
    alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{s}, "recordSettings");
    require(c.document().recording == s && rig.engine.recording.metronome.load() && rig.engine.recording.countInBars.load() == 2
            && rig.engine.recording.metronomeVolume.load() == 0.8f && rig.engine.recording.latencyOffsetMs.load() == 15, "settings reach the engine");
    require(c.undoLabel() == "Change recording settings" && c.isDirty(), "changing them is an undoable edit that marks the project changed");
    auto invalid = s; invalid.countInBars = 9;
    alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{invalid}, "recordSettings");
    require(c.document().recording == s, "invalid settings are refused");
    const auto label = c.undoLabel();
    alien::command::CommandEngine(c).execute(alien::command::SetRecordSettings{s}, "recordSettings");
    require(c.undoLabel() == label, "setting the same values again adds nothing");
    const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
    alien::SessionProjectData parsed;
    juce::String error;
    require(alien::parseSessionProject(json, parsed, error) && alien::fromProjectData(parsed).recording == s,
        "settings survive saving and opening");
    require(c.undo() && !rig.engine.recording.metronome.load() && rig.engine.recording.countInBars.load() == 1, "undo puts the engine's settings back");
    c.newProject();
    require(c.document().recording == RecordSettings{} && rig.engine.recording.countInBars.load() == 1, "a new project starts with the defaults");
    std::cout << "PASS: recording settings in the project\n";
}

} // namespace

// Loop recording (T2-05): a take with a length ends by itself after it, and the clip plays on. Into an empty clip the
// loop becomes that length, saved with the notes as one Undo step; into a clip with notes, the take lasts as many
// passes of its loop as make up the length. 120 BPM at 48 kHz: a step is 6000 samples, a bar 96000.
void loopRecordingTests() {
    {
        ControllerRig rig;
        auto& c = rig.controller;
        require(c.document().clip(0, 0).notes().notes.size() == 0 && c.document().clip(0, 0).notes().loopSteps == 64, "an empty four-bar clip");
        c.setLoopRecordBars(3);
        require(c.loopRecordLength() == 0, "only the offered lengths are taken");
        c.setLoopRecordBars(1);
        rig.playClip();
        const auto labelBefore = c.undoLabel();
        require(c.startRecording().started && c.isRecording(), "a one-bar loop recording starts");
        rig.render(25000 - rig.total);      // the clip began 1000 samples in (playClip)
        rig.tap(64, 12000);                 // step 4, two steps long
        rig.render(90000 - rig.total);
        require(c.isRecording(), "still recording inside the bar");
        rig.render(100000 - rig.total);
        require(!c.isRecording() && rig.outcomes.size() == 1 && rig.outcomes[0].notesAdded == 1, "the take ends by itself after one bar");
        const auto& clip = c.document().clip(0, 0).notes();
        const auto* played = rig.find(64);
        require(clip.loopSteps == 16 && played != nullptr && closeTo(played->startStep, 4.0, 0.01), "the clip is one bar long, with the note where it was played");
        require(c.undoLabel() == "Record MIDI", "the length and the notes are one Undo step");
        rig.tap(72, 6000);                  // after the take: not recorded
        require(rig.find(72) == nullptr && rig.count() == 1, "a note after the take is not kept");
        require(rig.engine.playing.load() && rig.render(96000) > 0.0005, "the clip plays on, with the recorded note");
        require(c.undo() && c.document().clip(0, 0).notes().loopSteps == 64 && rig.count() == 0 && c.undoLabel() == labelBefore,
                "one Undo puts back the four-bar empty clip");
    }
    {
        ControllerRig rig;
        auto& c = rig.controller;
        PianoRollPattern oneBar; oneBar.loopSteps = 16; oneBar.add(60, 0.0, 1.0);
        alien::test::setNotes(c, 0, 0, oneBar, "Add notes");
        c.setLoopRecordBars(2);
        rig.playClip();
        require(c.startRecording().started, "a two-bar loop recording over a one-bar clip starts");
        rig.render(150000 - rig.total);
        require(c.isRecording(), "it is still recording in the second pass");
        rig.render(200000 - rig.total);
        require(!c.isRecording() && c.document().clip(0, 0).notes().loopSteps == 16, "it ends after two passes; the clip keeps its own length");
    }
    {
        ControllerRig rig;
        auto& c = rig.controller;
        rig.playClip();
        require(c.startRecording().started, "without a length a take records until stopped");
        rig.render(500000);
        require(c.isRecording(), "past several bars it is still recording");
        c.stopRecording(); rig.render(512);
        require(!c.isRecording(), "until it is stopped");
    }
    std::cout << "PASS: loop recording\n";
}

// INTEL-01: the project's musical context (MusicalContext.h), and Play in key snapping live notes to it.
void musicalContextTests() {
    namespace music = alien::music;
    const auto classes = [](std::initializer_list<int> pcs) { std::uint16_t m = 0; for (const int pc : pcs) m |= static_cast<std::uint16_t>(1u << pc); return m; };
    const alien::ProjectMusicalScale cMajor{true, 0, alien::ScaleType::major}, aMinor{true, 9, alien::ScaleType::naturalMinor};
    require(music::scaleClasses(cMajor) == classes({0, 2, 4, 5, 7, 9, 11}) && music::scaleClasses(aMinor) == music::scaleClasses(cMajor),
            "C major and A minor hold the same pitch classes");
    require(music::scaleClasses({}) == music::allClasses, "no project scale allows every pitch class");
    require(music::chordClasses(7, alien::ChordType::dominant7) == classes({7, 11, 2, 5}) && music::chordClasses(9, alien::ChordType::minor) == classes({9, 0, 4}),
            "chord pitch classes from the Piano Roll's chord vocabulary");
    require(music::nearestIn(61, music::scaleClasses(cMajor)) == 60 && music::nearestIn(66, music::scaleClasses(cMajor)) == 65
            && music::nearestIn(63, classes({0, 4, 7})) == 64 && music::nearestIn(62, music::scaleClasses(cMajor)) == 62 && music::nearestIn(61, 0) == 61,
            "the nearest pitch that fits, ties going down");
    require(music::nearestIn(127, classes({0})) == 120 && music::nearestIn(0, classes({11})) == 11, "within the MIDI range");
    alien::timeline::Timeline song;
    song.setLengthBars(8);
    require(song.addChord(0, 2 * alien::timeline::ticksPerBar, 7, alien::ChordType::major) != 0, "a G chord for two bars");
    const auto inChord = music::contextAt(cMajor, song, alien::timeline::ticksPerBar);
    const auto inGap = music::contextAt(cMajor, song, 4 * alien::timeline::ticksPerBar);
    require(inChord.chord && inChord.chord->root == 7 && !inGap.chord && inGap.preferred() == music::scaleClasses(cMajor), "the chord where there is one, the scale in a gap");
    using Role = music::Context::Role;
    require(inChord.roleOf(71) == Role::chordTone && inChord.roleOf(69) == Role::scaleTone && inChord.roleOf(70) == Role::outside,
            "a note is a chord tone, a scale tone or outside");
    music::LiveKeyLock lock;
    require(lock.map(61, 0.8f, 1, music::scaleClasses(cMajor)) == 60, "a held key plays the pitch that fits");
    require(lock.map(61, 0.0f, 1, music::allClasses) == 60 && lock.map(61, 0.0f, 1, music::allClasses) == 61, "its release ends that pitch, even after the context changed");
    require(lock.map(-1, 0.0f, 1, 0) == -1 && lock.map(61, 0.8f, 2, 0) == 61, "a silence passes through; an empty mask plays notes as they are");

    // Through the engine: a take with Play in key on records what was snapped, from the typing keyboard.
    for (const int mode : {1, 2}) {
        ControllerRig rig;
        auto& c = rig.controller;
        rig.engine.liveScaleMask.store(music::scaleClasses(cMajor));
        rig.engine.liveKeyMode.store(mode);   // Song chords outside the Song follow the project scale
        rig.playClip();
        require(c.startRecording().started, "a take with Play in key on");
        rig.render(25000 - rig.total);
        rig.tap(61, 6000);
        c.stopRecording(); rig.render(512);
        require(rig.find(60) != nullptr && rig.find(61) == nullptr, "C sharp is recorded as C, which fits the scale");
    }
    std::cout << "PASS: musical context and Play in key\n";
}

// REQ-33 and REQ-40: one typing key, or a chord pad, records the whole chord of the key.
void chordKeyTests() {
    for (const bool pad : {false, true}) {
        ControllerRig rig;
        auto& c = rig.controller;
        rig.engine.chordKey.store(ToneEngine::chordKeyValue({true, 0, alien::ScaleType::major}));
        rig.engine.chordSmooth.store(false);
        rig.engine.chordKeys.store(!pad);   // pads play chords whether or not one-key chords are on
        rig.playClip();
        require(c.startRecording().started, "a take with chords");
        rig.render(25000 - rig.total);
        auto& queue = pad ? rig.engine.chordPads : rig.engine.notes;
        queue.push(62, 0.8f); rig.render(6000);
        queue.push(62, 0.0f); rig.render(256);
        c.stopRecording(); rig.render(512);
        require(rig.find(62) != nullptr && rig.find(65) != nullptr && rig.find(69) != nullptr && rig.find(66) == nullptr,
                "D in C major records D minor");
    }
    {   // REQ-44: a chord bank's pad records its own chord, outside the key. REQ-33: the engine knows the project scale.
        ControllerRig rig;
        auto& c = rig.controller;
        require(c.applyProjectScale(2, alien::ScaleType::major)
                && rig.engine.projectKey.load() == ToneEngine::chordKeyValue({true, 2, alien::ScaleType::major}), "the engine has the project scale");
        rig.engine.chordSmooth.store(false);
        rig.engine.padChords[1].store(10 * 64 + static_cast<int>(alien::ChordType::major));
        rig.playClip();
        require(c.startRecording().started, "a take with a bank pad");
        rig.render(25000 - rig.total);
        rig.engine.chordPads.push(1, 0.8f); rig.render(6000);
        rig.engine.chordPads.push(1, 0.0f); rig.render(256);
        c.stopRecording(); rig.render(512);
        require(rig.find(70) != nullptr && rig.find(74) != nullptr && rig.find(77) != nullptr && rig.find(1) == nullptr,
                "pad 2 of the bank records A sharp major");
    }
    std::cout << "PASS: chord keys and chord pads\n";
}

// Timing: live notes are placed where they arrived, and MIDI output keeps sample time across render slices.
static double fakeNowMs = 0.0;
static double fakeClock() noexcept { return fakeNowMs; }

void arrivalTimingTests() {
    ControllerRig rig;
    auto& c = rig.controller;
    auto& engine = rig.engine;
    engine.clockMs = fakeClock;
    rig.playClip();
    require(c.startRecording().started, "a take for arrival times");
    rig.render(25000 - rig.total);
    alien::capture::Event captured{};
    while (engine.capturedNotes.pop(captured)) {}
    const auto token = engine.midi.beginSession();
    rig.render(512, 512);

    // Three notes waiting for one 512-frame block: typing 8 ms and 5 ms before it, MIDI 2 ms before it.
    fakeNowMs = 5000.0;
    engine.notes.push(60, 0.8f, 4992.0);
    engine.notes.push(62, 0.8f, 4995.0);
    require(engine.midi.push(token, 0x90, 64, 100, 4998.0), "a MIDI note with its arrival time");
    rig.render(512, 512);
    double seconds[128]{};
    while (engine.capturedNotes.pop(captured)) seconds[captured.pitch] = captured.seconds;
    require(closeTo(seconds[62] - seconds[60], 0.003, 1.0e-9) && closeTo(seconds[64] - seconds[62], 0.003, 1.0e-9),
        "Capture keeps the time between notes of one block");

    fakeNowMs = 6000.0;
    engine.notes.push(60, 0.0f, 5999.0);
    engine.notes.push(62, 0.0f, 5999.0);
    engine.midi.push(token, 0x80, 64, 0, 5999.0);
    rig.render(512, 512);
    c.stopRecording();
    rig.render(512);
    const auto* first = rig.find(60);
    const auto* second = rig.find(62);
    const auto* third = rig.find(64);
    require(first != nullptr && second != nullptr && third != nullptr, "all three notes are recorded");
    const double perMs = 48.0 * alien::ticksPerSample(120.0, 48000.0);
    const auto ticks = [](double steps) { return steps * PianoRollPattern::ticksPerStep; };
    require(closeTo(ticks(second->startStep - first->startStep), 3.0 * perMs, 1.5) && closeTo(ticks(third->startStep - second->startStep), 3.0 * perMs, 1.5),
        "two notes in one block record at different positions");

    // A stale arrival time cannot drag a note far back, and an unknown one stays at the block start.
    fakeNowMs = 20000.0;
    engine.notes.push(65, 0.8f);
    engine.notes.push(67, 0.8f, 1000.0);
    rig.render(512, 512);
    while (engine.capturedNotes.pop(captured)) seconds[captured.pitch] = captured.seconds;
    require(seconds[67] <= seconds[65] && seconds[65] - seconds[67] <= 1024.0 / 48000.0 + 1.0e-9,
        "a stale arrival time is held to two blocks");
    std::cout << "PASS: live arrival times\n";
}

void outputTimingTests() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    engine->clockMs = fakeClock;
    engine->patternMode.store(1);
    engine->bpm.store(120);
    alien::MidiOutputTarget target;
    target.sendClock = true;
    engine->tracks[0].setMidiOutput(target);
    engine->midiOutputs[0].setEnabled(true);
    // The first pulse after the start is one pulse in: 1000 samples at 120 BPM and 48 kHz.
    std::vector<float> left(4096), right(4096);
    float* outputs[]{left.data(), right.data()};
    engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 64, {});
    engine->playing.store(true);
    fakeNowMs = 10000.0;
    engine->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, 4096, {});   // several render slices
    alien::MidiOutputPipe::Event event{};
    std::vector<double> pulses;
    while (engine->midiOutputs[0].popCompleted(event))
        if (event.bytes[0] == 0xf8) pulses.push_back(event.timestampMs);
    require(pulses.size() >= 4, "clock pulses across the slices");
    for (std::size_t i = 0; i < pulses.size(); ++i)
        require(closeTo(pulses[i], 10000.0 + static_cast<double>(i + 1) * 1000.0 / 48.0, 0.05),
            "MIDI output is stamped from the callback time plus the sample offset");
    std::cout << "PASS: MIDI output timing across slices\n";
}

// MIDI-07 Note repeat: held live notes strike again on the beat grid, and stop with their release.
void noteRepeatTests() {
    {   // The grid, without the engine.
        alien::NoteRepeat repeat;
        std::vector<std::tuple<int, float, int>> heard;
        const auto emit = [&](int n, float v, int s) { heard.emplace_back(n, v, s); };
        repeat.press(60, 0.7f, 1, 0.0);
        require(repeat.advance(0.0, 0.2, 4, emit) == 0 && heard.empty(), "no grid line before the first sixteenth");
        require(repeat.advance(0.2, 0.26, 4, emit) == 1 && heard.size() == 2 && std::get<1>(heard[0]) == 0.0f && std::get<1>(heard[1]) == 0.7f
                && std::get<0>(heard[1]) == 60 && std::get<2>(heard[1]) == 1, "the sixteenth line: a note-off, then the note again at its velocity");
        heard.clear();
        require(repeat.advance(0.26, 0.4, 0, emit) == 0 && heard.empty(), "rate off: nothing");
        repeat.press(64, 0.5f, 2, 0.45);
        require(repeat.advance(0.4, 0.51, 4, emit) == 1 && std::get<0>(heard[1]) == 60, "a note pressed just before a line waits for the next one");
        heard.clear();
        require(repeat.advance(0.74, 0.76, 4, emit) == 2, "then both repeat");
        repeat.release(60, 1);
        repeat.releaseAll(2);
        heard.clear();
        require(repeat.heldCount() == 0 && repeat.advance(0.99, 1.01, 4, emit) == 0 && heard.empty(), "released notes stop repeating");
        repeat.press(60, 0.7f, 1, 0.0);
        require(repeat.advance(0.9, 1.1, 3, emit) == 1, "triplet eighths: the line at one beat");
        heard.clear();
        require(repeat.advance(1.1, 1.3, 3, emit) == 0 && repeat.advance(1.3, 1.34, 3, emit) == 1, "and the next at a third of a beat on");
        for (int n = 0; n < alien::NoteRepeat::maxHeld + 4; ++n) repeat.press(40 + n, 0.5f, 1, 2.0 + n);
        require(repeat.heldCount() == alien::NoteRepeat::maxHeld, "a full set of held notes makes way for the newest");
    }
    // Through the engine: a held key with 1/16 repeat records a note on every sixteenth while held, and nothing after.
    for (const int rate : {0, 4}) {
        ControllerRig rig;
        auto& c = rig.controller;
        rig.engine.noteRepeatRate.store(rate);
        rig.playClip();
        require(c.startRecording().started, "a take with note repeat");
        rig.render(25000 - rig.total);
        rig.tap(61, 48000);   // two beats at 120 BPM
        rig.render(48000);     // two more, released
        c.stopRecording(); rig.render(512);
        const auto& p = c.document().clip(0, 0).notes();
        int count = 0;
        double last = -1.0;
        for (std::size_t i = 0; i < p.notes.size(); ++i) if (p.notes[i].pitch == 61) { ++count; require(p.notes[i].lengthSteps > 0.0, "every repeat has a length"); last = std::max(last, p.notes[i].startStep); }
        if (rate == 0) require(count == 1, "without repeat a held key is one note");
        else {
            if (count < 7 || count > 9) std::cout << "repeats recorded: " << count << std::endl;
            require(count >= 7 && count <= 9, "two beats held at 1/16 is about eight notes");
            require(rig.engine.noteRepeatHeld() == 0, "the release ends the repeats");
        }
    }
    std::cout << "PASS: note repeat\n";
}

// INTEL-01 live arpeggiator: held keys play one at a time on the grid, in order, over octaves, and stop with release.
void arpeggiatorTests() {
    using Arp = alien::Arpeggiator;
    using Heard = std::vector<std::tuple<int, float, int>>;
    auto ons = [](const Heard& h) { std::vector<int> n; for (const auto& e : h) if (std::get<1>(e) > 0.0f) n.push_back(std::get<0>(e)); return n; };
    // Runs `lines` sixteenths in quarter-sixteenth blocks from beat `from` and returns the note-ons heard.
    auto run = [&](Arp& arp, double from, int lines, int order, int octaves, Heard* all = nullptr) {
        Heard heard;
        const auto emit = [&](int n, float v, int src) { heard.emplace_back(n, v, src); };
        for (int b = 0; b < lines * 4; ++b) arp.advance(from + b * 0.0625, from + (b + 1) * 0.0625, 4, order, octaves, emit);
        if (all != nullptr) *all = heard;
        return ons(heard);
    };
    {   // Up, as pressed out of order; one note per sixteenth, each with its own note-off before the next.
        Arp arp; arp.press(67, 0.6f, 1); arp.press(60, 0.7f, 1); arp.press(64, 0.8f, 2);
        Heard all;
        const auto up = run(arp, 0.0, 6, 0, 1, &all);
        require((up == std::vector<int>{60, 64, 67, 60, 64, 67}), "up plays the held keys low to high, one per sixteenth");
        require(std::get<1>(all[0]) == 0.7f && std::get<2>(all[1]) == 1 && std::get<0>(all[1]) == 60 && std::get<1>(all[1]) == 0.0f,
                "each note keeps its key's velocity and source and ends (gate) before the next");
        int on = 0, off = 0; for (const auto& e : all) (std::get<1>(e) > 0.0f ? on : off)++;
        // The sixth note lands on the last line run covers, so it is still sounding: every earlier note has ended.
        require(on == 6 && off == 5 && arp.soundingNote() == 67, "every note-on but the sounding one has had its note-off");
    }
    {
        Arp arp; for (int n : {60, 64, 67}) arp.press(n, 0.5f, 1);
        require((run(arp, 0.0, 4, 1, 1) == std::vector<int>{67, 64, 60, 67}), "down plays high to low");
    }
    {
        Arp arp; for (int n : {60, 64, 67}) arp.press(n, 0.5f, 1);
        require((run(arp, 0.0, 6, 2, 1) == std::vector<int>{60, 64, 67, 64, 60, 64}), "up and down does not repeat the ends");
    }
    {
        Arp arp; arp.press(67, 0.5f, 1); arp.press(60, 0.5f, 1); arp.press(64, 0.5f, 1);
        require((run(arp, 0.0, 3, 3, 1) == std::vector<int>{67, 60, 64}), "as played keeps the press order");
    }
    {
        Arp arp; arp.press(60, 0.5f, 1); arp.press(64, 0.5f, 1);
        require((run(arp, 0.0, 6, 0, 3) == std::vector<int>{60, 64, 72, 76, 84, 88}), "octaves climb after the held keys");
        Arp top; top.press(120, 0.5f, 1);
        const auto high = run(top, 0.0, 2, 0, 2);
        require(high.size() == 2 && high[1] <= 127, "an octave past the top folds back down");
    }
    {   // INTEL-01: a held arpeggio follows each chord in a moving Song progression.
        Arp arp; arp.press(60, 0.5f, 1); arp.press(64, 0.5f, 1); arp.press(67, 0.5f, 1);
        Heard heard;
        const auto emit = [&](int n, float v, int src) { heard.emplace_back(n, v, src); };
        const auto cMajor = alien::music::chordClasses(0, alien::ChordType::major);
        const auto gMajor = alien::music::chordClasses(7, alien::ChordType::major);
        arp.advance(0.0, 0.25, 4, 0, 1, emit, cMajor);
        arp.advance(0.25, 0.5, 4, 0, 1, emit, gMajor);
        require(heard.size() == 3 && std::get<0>(heard[0]) == 60 && std::get<1>(heard[0]) == 0.5f
                    && std::get<0>(heard[1]) == 60 && std::get<1>(heard[1]) == 0.0f
                    && std::get<0>(heard[2]) == 62 && std::get<1>(heard[2]) == 0.5f,
                "a changed chord remaps the next arpeggio strike and releases the prior snapped pitch");
    }
    {
        Arp a, b; for (int n : {60, 62, 64, 65, 67}) { a.press(n, 0.5f, 1); b.press(n, 0.5f, 1); }
        const auto first = run(a, 0.0, 16, 4, 2), second = run(b, 0.0, 16, 4, 2);
        bool inRange = true; for (int n : first) inRange = inRange && n >= 60 && n <= 79;
        require(first == second && inRange, "random is repeatable and stays on the held keys and octaves");
    }
    {   // Releases: a key it held is its own; the last release ends the sounding note at the next block.
        Arp arp; arp.press(60, 0.5f, 1);
        require(!arp.release(61, 1) && arp.release(60, 1), "release says whether the key was the arpeggiator's");
        arp.press(60, 0.5f, 1);
        Heard heard; const auto emit = [&](int n, float v, int src) { heard.emplace_back(n, v, src); };
        arp.advance(0.2, 0.26, 4, 0, 1, emit);
        require(arp.soundingNote() == 60, "the key sounds on the line");
        arp.release(60, 1); heard.clear();
        arp.advance(0.26, 0.27, 4, 0, 1, emit);
        require(heard.size() == 1 && std::get<1>(heard[0]) == 0.0f && arp.soundingNote() == -1, "letting go ends the note at once");
        arp.press(64, 0.5f, 1); arp.advance(0.4, 0.51, 4, 0, 1, emit); heard.clear();
        arp.advance(0.51, 0.52, 0, 0, 1, emit);
        require(heard.size() == 1 && std::get<1>(heard[0]) == 0.0f && arp.heldCount() == 0, "turning it off ends the note and lets the keys go");
        for (int n = 0; n < Arp::maxHeld + 4; ++n) arp.press(30 + n, 0.5f, 1);
        require(arp.heldCount() == Arp::maxHeld, "a full set of held keys makes way for the newest");
    }
    // Through the engine: a held chord with the 1/16 arpeggiator records one note per sixteenth cycling up the chord,
    // never the chord itself, and nothing after the keys are let go.
    {
        ControllerRig rig;
        auto& c = rig.controller;
        rig.engine.arpRate.store(4); rig.engine.arpOrder.store(0); rig.engine.arpOctaves.store(1);
        rig.playClip();
        require(c.startRecording().started, "a take with the arpeggiator");
        rig.render(25000 - rig.total);
        for (int n : {60, 64, 67}) rig.engine.notes.push(n, 0.8f);
        rig.render(48000);   // two beats at 120 BPM
        for (int n : {60, 64, 67}) rig.engine.notes.push(n, 0.0f);
        rig.render(48000);
        require(rig.engine.arpeggiatorHeld() == 0 && rig.engine.arpeggiatorSounding() == -1, "the release ends the arpeggio");
        c.stopRecording(); rig.render(512);
        const auto& p = c.document().clip(0, 0).notes();
        std::vector<std::pair<double, int>> played;
        for (std::size_t i = 0; i < p.notes.size(); ++i) {
            require(p.notes[i].lengthSteps > 0.0 && p.notes[i].lengthSteps <= 0.75, "every arpeggio note is short");
            played.emplace_back(p.notes[i].startStep, p.notes[i].pitch);
        }
        std::sort(played.begin(), played.end());
        if (played.size() < 7 || played.size() > 9) std::cout << "arpeggio notes recorded: " << played.size() << std::endl;
        require(played.size() >= 7 && played.size() <= 9, "two beats held at 1/16 is about eight notes");
        bool cycles = true;
        for (std::size_t i = 1; i < played.size(); ++i) {
            const int was = played[i - 1].second, now = played[i].second;
            cycles = cycles && ((was == 60 && now == 64) || (was == 64 && now == 67) || (was == 67 && now == 60));
            cycles = cycles && played[i].first > played[i - 1].first;
        }
        require(cycles, "the recorded notes climb the chord one at a time");
    }
    std::cout << "PASS: arpeggiator" << std::endl;
}

// MIDI-08 part 2: MPE expression recorded with the notes it belongs to.
void expressionRecordingTests() {
    {   // The assembler: a note keeps its own channel's snapshots, reduced to evenly spaced points.
        alien::RecordingAssembler a(4);   // 960 ticks
        auto expr = [](int tick, int channel, int bend, int pressure, int slide) {
            RecordEvent e{RecordEventKind::expression, 0, 0.0f, 0, tick, 0, static_cast<std::uint8_t>(channel)};
            e.bendCents = static_cast<std::int16_t>(bend); e.pressure = static_cast<std::uint8_t>(pressure); e.slide = static_cast<std::uint8_t>(slide);
            return e;
        };
        a.consume(expr(0, 2, 0, 10, 64));
        a.consume({RecordEventKind::noteOn, 60, 0.8f, 0, 0, 0, 2});
        a.consume({RecordEventKind::noteOn, 67, 0.8f, 0, 0, 0, 3});        // channel 3: no expression ever
        a.consume({RecordEventKind::noteOn, 72, 0.8f, 0, 0, 0, 0});        // the computer keyboard
        a.consume(expr(350, 2, 1200, 100, 90));
        a.consume(expr(500, 4, -300, 127, 0));                            // another channel's expression
        a.consume({RecordEventKind::noteOff, 60, 0.0f, 0, 700, 0, 2});
        a.consume(expr(800, 2, 2400, 0, 0));                              // after the note ended
        a.consume({RecordEventKind::end, 0, 0.0f, 0, 959, 0});
        require(a.notes().size() == 3, "three notes assembled");
        const alien::RecordingAssembler::Note* sixty = nullptr;
        for (const auto& n : a.notes()) {
            if (n.pitch == 60) sixty = &n;
            else require(!n.expression.present, "notes on a channel without expression, or from the keyboard, carry none");
        }
        require(sixty != nullptr && sixty->expression.present && sixty->expression.valid(), "the MPE note carries its shape");
        const auto& e = sixty->expression;
        require(e.curveCount >= 2 && e.curve[0].position < e.curve[e.curveCount - 1].position,
                "recording retains timestamped MPE changes as a high-resolution curve");
        // Points at ticks 0, 99.86, ... 699: the first three come before the change at 350, the rest after it.
        require(e.pressure[0] == 10 && e.pressure[3] == 10 && e.pressure[4] == 100 && e.pressure[7] == 100, "pressure follows the note's channel over time");
        require(e.bendCents[0] == 0 && e.bendCents[7] == 1200 && e.slide[0] == 64 && e.slide[7] == 90, "bend and slide too");
        PianoRollPattern base; base.setLoopSteps(4);
        bool truncated = false;
        const auto merged = a.mergeInto(base, false, truncated);
        bool stored = false;
        for (std::size_t i = 0; i < merged.notes.size(); ++i)
            if (merged.notes[i].pitch == 60) stored = merged.notes[i].expression == e;
        require(stored && merged.valid() && !truncated, "the merged clip keeps the shape");
        a.reset(4);
        a.consume({RecordEventKind::noteOn, 60, 0.8f, 0, 0, 0, 2});
        a.consume({RecordEventKind::end, 0, 0.0f, 0, 100, 0});
        require(a.notes().size() == 1 && !a.notes()[0].expression.present, "a new take forgets the last take's channels");
    }
    auto take = [](bool mpe) {
        Rig rig;
        rig.engine.mpeMode.store(mpe);
        queueClip(rig.engine, 0, 0);
        rig.engine.playing.store(true);
        rig.render(1000);
        RecordSettings s;
        startTake(rig.engine, 0, 0, 1, s, false);
        rig.render(23000);
        const auto device = rig.engine.midi.beginSession();
        rig.engine.midi.push(device, 0xD1, 20, 0);        // channel 2 pressure, then its note
        rig.engine.midi.push(device, 0x91, 64, 100);
        rig.render(2048);
        rig.engine.midi.push(device, 0xD1, 120, 0);
        rig.engine.midi.push(device, 0xE1, 0, 96);        // bend 12288: half way up, 24 semitones
        rig.engine.midi.push(device, 0xB1, 74, 100);
        rig.render(2048);
        rig.engine.midi.push(device, 0x81, 64, 0);
        rig.render(256);
        rig.engine.recording.stopRequested.store(true);
        rig.render(256);
        return drain(rig.engine);
    };
    {
        const auto events = take(true);
        int expressions = 0;
        alien::RecordingAssembler a(64);
        for (const auto& e : events) {
            if (e.kind == RecordEventKind::expression) { ++expressions; require(e.channel == 2, "expression is stamped with its MIDI channel"); }
            if (e.kind == RecordEventKind::noteOn) require(e.channel == 2, "the note is stamped with its MIDI channel");
            a.consume(e);
        }
        require(expressions == 2, "one snapshot per block with a change, not one per message");
        require(a.isFinished() && a.notes().size() == 1, "one note recorded");
        const auto& e = a.notes()[0].expression;
        require(e.present && e.pressure[0] == 20 && e.pressure[7] == 120 && e.bendCents[0] == 0 && e.bendCents[7] == 2400
                && e.slide[0] == 64 && e.slide[7] == 100, "the take records the note's pressure, bend and slide");
    }
    {
        const auto events = take(false);
        bool any = false;
        for (const auto& e : events) any = any || e.kind == RecordEventKind::expression;
        alien::RecordingAssembler a(64);
        for (const auto& e : events) a.consume(e);
        require(!any && a.notes().size() == 1 && !a.notes()[0].expression.present, "with live MPE off no expression is recorded");
    }
}

int main() {
    juce::ScopedJuceInitialiser_GUI juce;
    alien::ProjectController::recoveryDirectoryOverride() =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioRecordingTests", "", false);
    settingsTests();
    ringTests();
    positionTests();
    assemblerTests();
    metronomeClickTests();
    menuTests();
    countInTests();
    clickTests();
    captureTests();
    expressionRecordingTests();
    endOfTakeTests();
    monitoringTests();
    realTimeSafetyTests();
    overdubTests();
    loopRecordingTests();
    musicalContextTests();
    chordKeyTests();
    arrivalTimingTests();
    outputTimingTests();
    noteRepeatTests();
    arpeggiatorTests();
    songMidiTakeTests();
    songNoteTakeOptionTests();
    songMultiTrackNoteTests();
    recordingAtTheLimitsTests();
    recordingCommandBoundaryTests();
    replaceTests();
    countInIntegrationTests();
    refusalAndGuardTests();
    launchTests();
    settingsPersistenceTests();
    std::cout << "MIDI recording tests passed\n";
    return 0;
}
