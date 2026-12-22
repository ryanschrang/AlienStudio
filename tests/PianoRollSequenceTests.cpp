#include "PianoRollGroove.h"
#include "PianoRollProcessing.h"
#include "PianoRollSequence.h"
#include "SynthEngine.h"
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <thread>
#include <vector>

static std::atomic<std::size_t> allocations{};
void* operator new(std::size_t size) {
    allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc{};
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
struct Event { int sample{}, pitch{}; float velocity{}; bool on{}; };
struct Recorder {
    std::array<Event, 8192> events{};
    std::size_t count{};
    int sample{};
    void operator()(int pitch, float velocity, bool on) noexcept {
        require(count < events.size(), "event recorder overflow");
        events[count++] = {sample, pitch, velocity, on};
    }
};
using namespace alien;

static void modelTests() {
    PianoRollPattern pattern;
    require(pattern.valid() && pattern.notes.size() == 0 && pattern.loopSteps == 64, "empty four-bar clip");
    const auto first = pattern.add(-12, -9, 0, -2.0f);
    require(first != 0 && pattern.find(first)->pitch == 0 && pattern.find(first)->startStep == 0
        && pattern.find(first)->lengthSteps == PianoRollPattern::minLength && pattern.find(first)->velocity > 0, "creation clamps lower bounds");
    const auto last = pattern.add(200, 100, 200, 2.0f);
    require(pattern.find(last)->pitch == 127 && PianoRollPattern::toTicks(pattern.find(last)->startStep) == 64 * 240 - 1
        && pattern.find(last)->lengthSteps == PianoRollPattern::minLength && pattern.find(last)->velocity == 1, "creation clamps clip and MIDI upper bounds");
    require(pattern.resize(first, 4) && pattern.move(first, 60, 64), "move and resize find stable ID");
    require(pattern.find(first)->startStep == 60 && pattern.find(first)->lengthSteps == 4, "move preserves duration at clip edge");
    require(pattern.resize(first, 100) && pattern.find(first)->lengthSteps == 4, "resize cannot extend beyond clip");
    require(pattern.resize(first, -10) && pattern.find(first)->lengthSteps == PianoRollPattern::minLength, "resize has one-tick minimum");
    require(!pattern.setVelocity(first, std::numeric_limits<float>::quiet_NaN())
        && pattern.setVelocity(first, 0) && pattern.find(first)->velocity > 0, "velocity is finite and audible");
    require(!pattern.setProbability(first, std::numeric_limits<float>::quiet_NaN())
        && pattern.setProbability(first, -1) && pattern.find(first)->probability == 0
        && pattern.setProbability(first, 2) && pattern.find(first)->probability == 1,
        "probability is finite and clamps to its MIDI-editor range");
    require(pattern.add(60, 0, 1, std::numeric_limits<float>::infinity()) == 0, "invalid velocity rejected");
    require(pattern.erase(first) && !pattern.erase(first) && pattern.find(last), "erase preserves other IDs");
    require(!pattern.move(first, 60, 0) && !pattern.resize(first, 1), "stale selection cannot edit another note");
    pattern.setLoopSteps(16);
    require(PianoRollPattern::toTicks(pattern.find(last)->startStep) == 16 * 240 - 1 && pattern.valid(), "shorter clip clamps existing notes");
    pattern.clear();
    for (std::size_t i = 0; i < PianoRollPattern::maxNotes; ++i)
        require(pattern.add(static_cast<int>(i), 0, 1) != 0, "fixed note capacity");
    require(pattern.valid() && pattern.add(0, 0, 1) == 0, "capacity cannot overflow storage");
    pattern.clear(); require(pattern.valid() && pattern.notes.size() == 0, "clear valid empty pattern");
}

static void probabilityTests() {
    PianoRollPattern pattern;
    const auto id = pattern.add(60, 0, 1, 0.8f, 0.5f);
    PianoRollMailbox mailbox;
    mailbox.publish(pattern);
    PianoRollScheduler scheduler;
    Recorder record;
    scheduler.beginBlock(mailbox, true, 800, 120, record); // 100 samples per step.
    for (record.sample = 0; record.sample < 64 * 100 * 20; ++record.sample) scheduler.nextSample(record);
    std::size_t ons = 0, offs = 0;
    for (std::size_t i = 0; i < record.count; ++i) record.events[i].on ? ++ons : ++offs;
    require(ons > 0 && ons < 20 && ons == offs, "probability varies deterministically by loop with balanced note-offs");
    scheduler.stop(record);
    PianoRollMailbox repeatedMailbox;
    repeatedMailbox.publish(pattern);
    PianoRollScheduler repeatedScheduler;
    Recorder repeated;
    repeatedScheduler.beginBlock(repeatedMailbox, true, 800, 120, repeated);
    for (repeated.sample = 0; repeated.sample < 64 * 100 * 20; ++repeated.sample) repeatedScheduler.nextSample(repeated);
    require(repeated.count == record.count, "transport restart repeats the same probability sequence");
    for (std::size_t i = 0; i < repeated.count; ++i)
        require(repeated.events[i].sample == record.events[i].sample && repeated.events[i].on == record.events[i].on,
                "probability sequence is stable across transport restart");
    pattern.setProbability(id, 0);
    mailbox.publish(pattern);
    Recorder muted;
    scheduler.beginBlock(mailbox, true, 800, 120, muted);
    for (muted.sample = 0; muted.sample < 64 * 100 * 3; ++muted.sample) scheduler.nextSample(muted);
    require(muted.count == 0, "zero probability never starts or releases an unowned gate");
}

static void quantizedClipLaunchTests() {
    PianoRollPattern first, second, stopped;
    first.add(60, 0, 1);
    second.add(67, 0, 1);
    PianoRollScheduler scheduler;
    Recorder record;
    require(scheduler.queuePattern(first, 0), "first session clip accepts a launch request");
    scheduler.beginBlock(true, 800, 120, record);
    scheduler.nextSample(record);
    require(scheduler.activeClipIndex() == 0 && record.count == 1
            && record.events[0].on && record.events[0].pitch == 60,
            "initial session clip starts at transport step zero");

    require(scheduler.queuePattern(second, 1), "second session clip accepts a launch request");
    for (record.sample = 1; record.sample < 6400; ++record.sample) scheduler.nextSample(record);
    bool earlySecond = false;
    for (std::size_t i = 0; i < record.count; ++i)
        earlySecond = earlySecond || (record.events[i].on && record.events[i].pitch == 67);
    require(!earlySecond && scheduler.activeClipIndex() == 0,
            "queued clip does not interrupt the active four-bar loop");
    record.sample = 6400;
    scheduler.nextSample(record);
    require(scheduler.activeClipIndex() == 1 && record.events[record.count - 1].on
            && record.events[record.count - 1].pitch == 67,
            "queued clip launches exactly at the next loop boundary");

    require(scheduler.queuePattern(stopped, -1), "quantized clip stop accepts an empty pattern");
    for (record.sample = 6401; record.sample <= 12800; ++record.sample) scheduler.nextSample(record);
    require(scheduler.activeClipIndex() == -1,
            "queued clip stop becomes active at the following loop boundary");
    const auto countAfterStop = record.count;
    for (int i = 0; i < 200; ++i) scheduler.nextSample(record);
    require(record.count == countAfterStop, "stopped session clip produces no stale note events");
    scheduler.stop(record);
    require(scheduler.activeClipIndex() == -1, "transport stop clears the playing clip indicator");
}

// 7.4: a queued clip waits for its own launch quantization, and a legato launch carries on in the playing clip's phase.
// At 800 Hz and 120 BPM one sixteenth is 100 samples, so the tick with index n lands on sample 100 n.
static void clipLaunchQuantizationTests() {
    PianoRollPattern a, b;
    a.setLoopSteps(16); b.setLoopSteps(16);
    a.add(60, 0, 1);
    b.add(67, 0, 1); b.add(69, 8, 1); b.add(71, 4, 8);
    // Plays `a`, queues `b` just before sample `queueAt`, runs on to `until`, and returns the sample `b` became active (-1: never).
    const auto run = [&](int steps, bool legato, int queueAt, int until, Recorder& record) {
        PianoRollScheduler scheduler;
        require(scheduler.queuePattern(a, 0), "the first clip queues");
        scheduler.beginBlock(true, 800, 120, record);
        for (record.sample = 0; record.sample < queueAt; ++record.sample) scheduler.nextSample(record);
        require(scheduler.queuePattern(b, 1, false, steps, legato), "the second clip queues");
        int active = -1;
        for (; record.sample < until; ++record.sample) {
            scheduler.nextSample(record);
            if (active < 0 && scheduler.activeClipIndex() == 1) active = record.sample;
        }
        return active;
    };
    struct Case { int steps, sample; };
    for (const Case c : {Case{0, 300}, Case{1, 300}, Case{2, 400}, Case{4, 400}, Case{8, 800}, Case{16, 1600}, Case{32, 3200}, Case{48, 4800}}) {
        Recorder record;
        require(run(c.steps, false, 250, 6000, record) == c.sample, "a clip waits for its own launch quantization");
    }
    // 7.4 part 3: with a 12-step bar (3/4) a one-bar launch waits for step 12, and two bars for step 24.
    for (const Case c : {Case{16, 1200}, Case{32, 2400}}) {
        Recorder record;
        PianoRollScheduler scheduler;
        scheduler.barSteps = 12;
        require(scheduler.queuePattern(a, 0), "the first clip queues");
        scheduler.beginBlock(true, 800, 120, record);
        for (record.sample = 0; record.sample < 250; ++record.sample) scheduler.nextSample(record);
        require(scheduler.queuePattern(b, 1, false, c.steps, false), "the second clip queues");
        int active = -1;
        for (; record.sample < 6000; ++record.sample) {
            scheduler.nextSample(record);
            if (active < 0 && scheduler.activeClipIndex() == 1) active = record.sample;
        }
        require(active == c.sample, "a bar launch waits for the bar of the scene's time signature");
    }
    const auto played = [](const Recorder& record, int pitch, int sample) {
        for (std::size_t i = 0; i < record.count; ++i)
            if (record.events[i].on && record.events[i].pitch == pitch && record.events[i].sample == sample) return true;
        return false;
    };
    // Queued before tick 6 (sample 600). Without legato the clip starts at its first step; with legato it carries on
    // at step 6, where the old clip was: the note that covers step 6 sounds at once and the next one comes at step 8.
    {
        Recorder record;
        require(run(1, false, 550, 900, record) == 600 && played(record, 67, 600) && !played(record, 71, 600),
                "without legato the clip starts at its first step");
    }
    {
        Recorder record;
        require(run(1, true, 550, 900, record) == 600, "a legato launch is on the same boundary");
        require(!played(record, 67, 600), "legato does not restart the clip");
        require(played(record, 71, 600), "a note that covers the carried position sounds at once");
        require(played(record, 69, 800), "and the clip goes on from there");
    }
}

static void fractionalModelTests() {
    PianoRollPattern pattern;
    const auto id = pattern.add(60, 0.503, 0.127);
    require(id != 0 && PianoRollPattern::toTicks(pattern.find(id)->startStep) == 121
        && PianoRollPattern::toTicks(pattern.find(id)->lengthSteps) == 30,
        "fractional note geometry rounds to nearest 960-PPQ tick");
    require(pattern.move(id, 61, 1.0 / 240) && pattern.find(id)->startStep == PianoRollPattern::timeQuantum,
        "moving retains genuine sub-sixteenth timing");
    require(pattern.resize(id, 0.01) && PianoRollPattern::toTicks(pattern.find(id)->lengthSteps) == 2,
        "short chopped duration is represented by multiple ticks");
    require(!pattern.move(id, 70, std::numeric_limits<double>::quiet_NaN())
        && !pattern.resize(id, std::numeric_limits<double>::infinity())
        && pattern.add(60, std::numeric_limits<double>::infinity(), 1) == 0,
        "non-finite timing rejected without corrupting a valid clip");
    auto malformed = pattern;
    malformed.find(id)->startStep = 0.001;
    require(!malformed.valid(), "off-tick snapshot rejected");
    require(pattern.resize(id, -1) && pattern.find(id)->lengthSteps == PianoRollPattern::minLength,
        "minimum length is one tick rather than a whole sixteenth");
    require(pattern.move(id, 61, 1000)
        && PianoRollPattern::toTicks(pattern.find(id)->startStep) == 64 * 240 - 1,
        "fractional move respects final legal tick");
    pattern.setLoopSteps(4);
    require(pattern.valid() && PianoRollPattern::toTicks(pattern.find(id)->startStep) == 4 * 240 - 1,
        "clip-length change preserves final one-tick note without cropping its duration to zero");
}

static void mailboxTests() {
    PianoRollMailbox mailbox;
    PianoRollPattern pattern, received;
    const auto id = pattern.add(60, 0, 1);
    require(!mailbox.consume(received), "mailbox initially unchanged");
    for (int i = 0; i < 10000; ++i) {
        pattern.move(id, i % 128, i % 64);
        require(mailbox.publish(pattern), "publish accepts valid pattern");
    }
    require(mailbox.consume(received) && received.find(id)->pitch == 9999 % 128
        && received.find(id)->startStep == 9999 % 64, "latest snapshot survives producer overrun");
    require(!mailbox.consume(received), "snapshot consumed once");
    pattern.notes.resize(PianoRollPattern::maxNotes + 1);
    require(!mailbox.publish(pattern) && !mailbox.consume(received), "malformed snapshot never reaches audio");

    // Stress publication/consumption concurrently. Every note encodes the same
    // revision, detecting torn copies and buffer ownership errors.
    PianoRollMailbox concurrent;
    std::atomic<bool> finished{false};
    std::thread producer([&] {
        PianoRollPattern value;
        for (int i = 0; i < 8; ++i) value.add(60, 0, 1);
        for (std::uint32_t revision = 1; revision <= 12000; ++revision) {
            for (std::size_t i = 0; i < value.notes.size(); ++i) {
                value.notes[i].id = revision * 16 + static_cast<std::uint32_t>(i);
                value.notes[i].pitch = static_cast<int>(revision % 128);
                value.notes[i].startStep = static_cast<int>(revision % 64);
            }
            require(concurrent.publish(value), "stress snapshot valid");
        }
        finished.store(true, std::memory_order_release);
    });
    std::uint32_t previous{};
    auto read = [&] {
        if (!concurrent.consume(received)) return;
        const auto revision = received.notes[0].id / 16;
        require(revision >= previous && received.notes.size() == 8 && received.valid(), "snapshots are coherent and monotonic");
        for (std::size_t i = 0; i < received.notes.size(); ++i)
            require(received.notes[i].id == revision * 16 + static_cast<std::uint32_t>(i)
                && received.notes[i].pitch == static_cast<int>(revision % 128)
                && received.notes[i].startStep == static_cast<int>(revision % 64), "snapshot not torn");
        previous = revision;
    };
    while (!finished.load(std::memory_order_acquire)) read();
    producer.join();
    read();
    require(previous == 12000, "final edit is eventually delivered without another producer action");
}

static void timingTests() {
    PianoRollPattern pattern;
    pattern.add(60, 0, 1, 0.4f);
    PianoRollMailbox mailbox;
    require(mailbox.publish(pattern), "timing pattern publish");
    PianoRollScheduler scheduler;
    Recorder record;
    scheduler.beginBlock(mailbox, true, 48000, 137, record);
    int ticks{};
    constexpr double interval = 48000.0 * 60 / (137 * 4);
    for (record.sample = 0; record.sample < 1100000; ++record.sample) {
        const int tick = scheduler.nextSample(record);
        if (tick >= 0) {
            const auto ideal = ticks * interval;
            require(record.sample >= ideal - 1e-6 && record.sample < ideal + 1.000001, "sample-accurate fractional tick without drift");
            require(tick == ticks % 64, "four-bar loop step order");
            ++ticks;
        }
    }
    require(ticks == 210 && record.count == 8, "four-bar loop restarts at expected tempo");
    for (std::size_t i = 0; i < record.count; ++i) {
        const double ideal = ((i / 2) * 64 + (i % 2)) * interval;
        const auto& event = record.events[i];
        require(event.sample >= ideal - 1e-6 && event.sample < ideal + 1.000001
            && event.pitch == 60 && event.on == (i % 2 == 0), "note-on and explicit duration note-off are sample accurate");
    }
    scheduler.stop(record);
    require(scheduler.currentStep() == -1 && scheduler.positionStep() == -1, "stop clears playhead");
    scheduler.beginBlock(mailbox, true, 48000, 120, record);
    require(scheduler.nextSample(record) == 0 && record.events[record.count - 1].on, "restart starts clip at step zero");

    PianoRollScheduler changingTempo;
    PianoRollMailbox empty;
    Recorder changes;
    changingTempo.beginBlock(empty, true, 800, 120, changes); // 100 samples/step
    for (int i = 0; i < 50; ++i) changingTempo.nextSample(changes);
    require(std::abs(changingTempo.positionStep() - 0.5) < 1e-9, "fractional GUI playhead");
    changingTempo.beginBlock(empty, true, 800, 60, changes); // next step takes 200 samples
    for (int i = 0; i < 50; ++i) require(changingTempo.nextSample(changes) == -1, "tempo change preserves pending boundary");
    require(changingTempo.nextSample(changes) == 1, "tempo change does not reset transport");
    for (int i = 1; i < 200; ++i) require(changingTempo.nextSample(changes) == -1, "new tempo duration");
    require(changingTempo.nextSample(changes) == 2, "tempo change takes effect at next step without accumulating drift");
}

static void fractionalTimingTests() {
    PianoRollPattern pattern;
    pattern.setLoopSteps(4);
    pattern.add(60, 0.125, 0.25);
    pattern.add(61, 0.5, PianoRollPattern::timeQuantum);
    pattern.add(62, 0.75, 0.125);
    pattern.add(63, 1.75, 0.5);
    pattern.add(64, 3.9, 0.1); // End exactly at the four-step loop boundary.
    pattern.add(67, 0.25, 0.25);
    pattern.add(67, 0.5, 0.25); // Adjacent same-pitch fractional gates.
    PianoRollMailbox mailbox;
    require(mailbox.publish(pattern), "fractional timing clip valid");
    PianoRollScheduler scheduler;
    Recorder record;
    constexpr double interval = 48000.0 * 60 / (137 * 4);
    const int sampleCount = static_cast<int>(std::ceil(12 * interval)) + 1;
    for (record.sample = 0; record.sample < sampleCount; ++record.sample) {
        if (record.sample % 113 == 0) scheduler.beginBlock(mailbox, true, 48000, 137, record);
        scheduler.nextSample(record);
    }
    require(record.count == pattern.notes.size() * 2 * 3, "all fractional notes release across three loop wraps");
    for (int cycle = 0; cycle < 3; ++cycle) {
        for (std::size_t n = 0; n < pattern.notes.size(); ++n) {
            const auto& note = pattern.notes[n];
            for (int gate = 0; gate < 2; ++gate) {
                const double ideal = (cycle * 4 + note.startStep + (gate == 0 ? 0 : note.lengthSteps)) * interval;
                int matches = 0;
                for (std::size_t e = 0; e < record.count; ++e) {
                    const auto& event = record.events[e];
                    if (event.pitch == note.pitch && event.on == (gate == 0)
                        && event.sample >= ideal - 1e-6 && event.sample < ideal + 1.000001) ++matches;
                }
                require(matches == 1, "fractional start and duration release occur at first sample on or after ideal tick");
            }
        }
    }
    bool sawOn = false;
    int sample = -1;
    for (std::size_t i = 0; i < record.count; ++i) {
        const auto& event = record.events[i];
        if (event.sample != sample) { sample = event.sample; sawOn = false; }
        require(event.on || !sawOn, "all same-sample fractional note-offs precede note-ons");
        sawOn |= event.on;
    }
    const auto beforeStop = record.count;
    scheduler.stop(record);
    require(record.count == beforeStop, "fractional final-loop releases leave no held pitches");

    PianoRollPattern tempoPattern;
    tempoPattern.setLoopSteps(2);
    tempoPattern.add(70, 0.75, 0.5);
    PianoRollMailbox tempoMailbox;
    tempoMailbox.publish(tempoPattern);
    PianoRollScheduler changingTempo;
    Recorder changes;
    changingTempo.beginBlock(tempoMailbox, true, 48000, 120, changes);
    for (changes.sample = 0; changes.sample < 10000; ++changes.sample) {
        if (changes.sample == 3000) changingTempo.beginBlock(tempoMailbox, true, 48000, 60, changes);
        changingTempo.nextSample(changes);
    }
    require(changes.count == 2 && changes.events[0].on && changes.events[0].sample == 4500
        && !changes.events[1].on && changes.events[1].sample == 9000,
        "substep start keeps pending tempo interval and note-off follows changed next-step tempo");
}

static void fractionalSnapshotTests() {
    PianoRollPattern pattern;
    const auto edited = pattern.add(60, 0.25, 0.5);
    const auto retained = pattern.add(64, 0, 2);
    const auto beforeEdit = pattern;
    PianoRollMailbox mailbox;
    mailbox.publish(pattern);
    PianoRollScheduler scheduler;
    Recorder record;
    scheduler.beginBlock(mailbox, true, 48000, 120, record);
    for (record.sample = 0; record.sample < 3000; ++record.sample) scheduler.nextSample(record);
    require(record.count == 2 && record.events[1].pitch == 60 && record.events[1].sample == 1500,
        "fractional clip plays before snapshot edit");
    pattern.resize(edited, 0.24); // Edited end now precedes the fractional cursor 0.5.
    pattern.add(67, 0.6, 0.2);
    pattern.add(69, 0.4, 0.2);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 48000, 120, record);
    require(record.count == 3 && !record.events[2].on && record.events[2].pitch == 60,
        "shortening a held note to before fractional cursor releases immediately");
    scheduler.nextSample(record);
    require(record.count == 4 && record.events[3].on && record.events[3].pitch == 69,
        "snapshot catches up only inserted notes covering the actual fractional cursor");
    for (record.sample = 3001; record.sample < 3600; ++record.sample) scheduler.nextSample(record);
    require(record.count == 4, "future fractional note does not start early after snapshot replacement");
    pattern.add(75, 0.6, 0.1);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 48000, 120, record);
    scheduler.nextSample(record);
    require(record.count == 7 && !record.events[4].on && record.events[4].pitch == 69
        && record.events[5].on && record.events[5].pitch == 67
        && record.events[6].on && record.events[6].pitch == 75,
        "snapshot exactly at fractional boundary retains due off and starts each new note once");
    for (record.sample = 3601; record.sample < 3700; ++record.sample) scheduler.nextSample(record);
    mailbox.publish(beforeEdit); // Restoring a history snapshot keeps IDs stable.
    scheduler.beginBlock(mailbox, true, 48000, 120, record);
    scheduler.nextSample(record);
    require(record.count == 10 && !record.events[7].on && !record.events[8].on
        && record.events[9].on && record.events[9].pitch == 60,
        "undo-style snapshot releases removed fractional notes and restores currently covering note");
    int retainedEvents = 0;
    for (std::size_t i = 0; i < record.count; ++i) retainedEvents += record.events[i].pitch == beforeEdit.find(retained)->pitch;
    require(retainedEvents == 1, "unchanged held ID survives fractional edit and undo snapshots without retrigger");
    for (record.sample = 3701; record.sample <= 4500; ++record.sample) scheduler.nextSample(record);
    require(!record.events[record.count - 1].on && record.events[record.count - 1].pitch == 60
        && record.events[record.count - 1].sample == 4500, "restored fractional duration releases at original boundary");
    scheduler.stop(record);
}

static void snapshotCrossedEndTests() {
    PianoRollPattern pattern;
    const auto id = pattern.add(60, 0, PianoRollPattern::fromTicks(119));
    PianoRollMailbox mailbox;
    mailbox.publish(pattern);
    PianoRollScheduler scheduler;
    Recorder record;
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    for (record.sample = 0; record.sample < 50; ++record.sample) scheduler.nextSample(record);
    require(record.count == 1 && std::abs(scheduler.positionStep() - 0.5) < 1e-9,
        "last rendered sample precedes fractional end while upcoming sample follows it");
    pattern.setVelocity(id, 0.2f); // Geometry and ID unchanged in this snapshot.
    pattern.add(64, 0.6, 0.1); // Unrelated edit also must not lose a pending off.
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    require(record.count == 2 && !record.events[1].on && record.events[1].pitch == 60
        && record.events[1].sample == 50,
        "snapshot seek releases geometrically unchanged held note whose end crossed between rendered samples");
    scheduler.nextSample(record);
    require(record.count == 2, "crossed-end note cannot restart during snapshot reconciliation");
    for (record.sample = 51; record.sample <= 70; ++record.sample) scheduler.nextSample(record);
    require(record.count == 4 && record.events[2].on && record.events[2].pitch == 64
        && record.events[2].sample == 60 && !record.events[3].on && record.events[3].sample == 70,
        "unrelated future fractional events survive crossed-end cleanup");
    scheduler.stop(record);
    require(record.count == 4, "snapshot cannot strand a held pitch until loop wrap");
}

static void subSampleGateTests() {
    PianoRollPattern pattern;
    pattern.setLoopSteps(1);
    pattern.add(60, 0, PianoRollPattern::timeQuantum);
    pattern.add(61, PianoRollPattern::fromTicks(1), PianoRollPattern::timeQuantum);
    pattern.add(62, PianoRollPattern::fromTicks(2), PianoRollPattern::fromTicks(2));
    pattern.add(63, PianoRollPattern::fromTicks(3), PianoRollPattern::fromTicks(3));
    pattern.add(64, PianoRollPattern::fromTicks(239), PianoRollPattern::timeQuantum);
    PianoRollMailbox mailbox;
    mailbox.publish(pattern);
    PianoRollScheduler scheduler;
    Recorder record;
    scheduler.beginBlock(mailbox, true, 800, 120, record); // One tick is less than one sample here.
    for (record.sample = 0; record.sample < 105; ++record.sample) scheduler.nextSample(record);
    require(record.count == 12, "two low-rate cycles contain only gates covering rendered samples");
    for (std::size_t i = 0; i < record.count; ++i)
        require(record.events[i].pitch != 61 && record.events[i].pitch != 64,
            "gates falling wholly between samples are silent and never left held");
    for (int cycle = 0; cycle < 2; ++cycle) {
        const auto first = static_cast<std::size_t>(cycle * 6);
        require(record.events[first].on && record.events[first].pitch == 60 && record.events[first].sample == cycle * 100
            && !record.events[first + 1].on && record.events[first + 1].sample == cycle * 100 + 1
            && record.events[first + 2].on && record.events[first + 2].pitch == 62 && record.events[first + 2].sample == cycle * 100 + 1
            && !record.events[first + 3].on && record.events[first + 3].sample == cycle * 100 + 2
            && record.events[first + 4].on && record.events[first + 4].pitch == 63 && record.events[first + 4].sample == cycle * 100 + 2
            && !record.events[first + 5].on && record.events[first + 5].sample == cycle * 100 + 3,
            "different tick times rounded to same sample release before starting notes");
    }
    const auto beforeStop = record.count;
    scheduler.stop(record);
    require(record.count == beforeStop, "subsample and loop-end gates do not leave stuck voices");
}

static void overlapAndLoopTests() {
    PianoRollPattern pattern;
    pattern.setLoopSteps(4);
    pattern.add(60, 0, 2, 0.3f);
    pattern.add(60, 1, 2, 0.9f);
    pattern.add(64, 0, 1);
    pattern.add(67, 1, 1);
    pattern.add(72, 0, 1);
    pattern.add(72, 1, 1);
    pattern.add(127, 3, 1);
    PianoRollMailbox mailbox;
    mailbox.publish(pattern);
    PianoRollScheduler scheduler;
    Recorder record;
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    for (record.sample = 0; record.sample <= 400; ++record.sample) scheduler.nextSample(record);
    int sixtyOn{}, sixtyOff{};
    for (std::size_t i = 0; i < record.count; ++i) {
        const auto& event = record.events[i];
        if (event.pitch == 60) {
            if (event.on) { ++sixtyOn; require(event.sample == 0 || event.sample == 400, "same-pitch overlap does not retrigger"); }
            else { ++sixtyOff; require(event.sample == 300, "same-pitch overlap held until final end"); }
        }
        if (event.sample == 100 && event.pitch == 72 && event.on) {
            bool sawOff = false;
            for (std::size_t j = 0; j < i; ++j)
                sawOff |= record.events[j].sample == 100 && record.events[j].pitch == 72 && !record.events[j].on;
            require(sawOff, "adjacent same-pitch notes send off before on");
        }
        if (event.sample == 400 && event.on) {
            bool sawEndOff = false;
            for (std::size_t j = 0; j < i; ++j)
                sawEndOff |= record.events[j].sample == 400 && record.events[j].pitch == 127 && !record.events[j].on;
            require(sawEndOff, "last-step note-off precedes new loop note-ons");
        }
    }
    require(sixtyOn == 2 && sixtyOff == 1, "overlap refcounts balanced");
    const auto beforeStop = record.count;
    scheduler.stop(record);
    require(record.count == beforeStop + 3, "stop explicitly releases every held pitch once");
    scheduler.stop(record);
    scheduler.nextSample(record);
    require(record.count == beforeStop + 3, "stop is idempotent and silences future events");
}

static void overlapEditAndRestartTests() {
    PianoRollPattern pattern;
    const auto first = pattern.add(60, 0, 8);
    const auto second = pattern.add(60, 0, 8);
    PianoRollMailbox mailbox;
    mailbox.publish(pattern);
    PianoRollScheduler scheduler;
    Recorder record;
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    scheduler.nextSample(record);
    require(record.count == 1 && record.events[0].on, "overlapping unison starts one gate");
    pattern.erase(first);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    scheduler.nextSample(record);
    require(record.count == 1, "deleting one overlapping note retains surviving unison gate");
    scheduler.stop(record);
    require(record.count == 2 && !record.events[1].on, "stop drains overlapping pitch references");
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    scheduler.nextSample(record);
    require(record.count == 3 && record.events[2].on, "restart cannot inherit stale held pitch references");
    pattern.resize(second, 1);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    scheduler.nextSample(record);
    require(record.count == 5 && !record.events[3].on && record.events[4].on,
        "resizing active note explicitly replaces its held gate");
    for (int i = 2; i <= 100; ++i) scheduler.nextSample(record);
    require(record.count == 6 && !record.events[5].on, "resized note ends at edited boundary");
}

static void editingAndAllocationTests() {
    PianoRollPattern pattern;
    const auto changed = pattern.add(60, 0, 8);
    const auto unchanged = pattern.add(64, 0, 8);
    PianoRollMailbox mailbox;
    mailbox.publish(pattern);
    PianoRollScheduler scheduler;
    Recorder record;
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    for (record.sample = 0; record.sample < 50; ++record.sample) scheduler.nextSample(record);
    require(record.count == 2, "initial chord");
    pattern.move(changed, 67, 0);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    require(record.count == 3 && !record.events[2].on && record.events[2].pitch == 60, "moving held note releases original pitch at block boundary");
    scheduler.nextSample(record);
    require(record.count == 4 && record.events[3].on && record.events[3].pitch == 67, "edited note starts at current position");
    pattern.setVelocity(unchanged, 0.2f);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    scheduler.nextSample(record);
    require(record.count == 4, "unmodified held note and velocity edits avoid retriggering");
    pattern.erase(changed);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    require(record.count == 5 && !record.events[4].on && record.events[4].pitch == 67, "deleting active note releases immediately");
    for (int i = 0; i < 1000; ++i) { pattern.move(unchanged, i % 128, 0); mailbox.publish(pattern); }
    pattern.clear();
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    require(record.count == 6 && !record.events[5].on && record.events[5].pitch == 64, "final clear cannot be lost when producer outruns audio");
    scheduler.nextSample(record);
    require(record.count == 6, "cleared snapshot has no stale note-ons");

    pattern.add(0, 0, 64);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    scheduler.nextSample(record);
    require(record.events[record.count - 1].pitch == 0 && record.events[record.count - 1].on, "MIDI pitch zero supported");
    pattern.setLoopSteps(16);
    mailbox.publish(pattern);
    scheduler.beginBlock(mailbox, true, 800, 120, record);
    require(!record.events[record.count - 1].on && scheduler.nextSample(record) == 0, "loop-length edit releases and restarts cleanly");
    scheduler.stop(record);

    // Exercise snapshot replacement, stop/restart, all notes, and rendering
    // under allocation accounting. The synth's dedicated channel keeps live
    // keyboard voices outside the clip lifecycle.
    SynthEngine synth;
    synth.prepare(48000);
    synth.setPatch({Waveform::sine, 0, 0, 1, 0.001, 8000});
    synth.noteOn(60, 1, 0);
    auto send = [&](int pitch, float velocity, bool on) noexcept {
        if (on) synth.noteOn(pitch, velocity, 2); else synth.noteOff(pitch, 2);
    };
    // Editing and publishing run on the message thread and may allocate (the notes
    // live on the heap); only what the audio thread does is counted.
    std::size_t audioAllocations = 0;
    auto audio = [&](auto&& work) { const auto before = allocations.load(); work(); audioAllocations += allocations.load() - before; };
    pattern.clear();
    pattern.add(60, 0, 1);
    mailbox.publish(pattern);
    audio([&] { scheduler.beginBlock(mailbox, true, 48000, 120, send); scheduler.nextSample(send); });
    require(synth.activeVoices() == 2, "clip and computer keyboard can hold same pitch on distinct channels");
    audio([&] { scheduler.stop(send); for (int i = 0; i < 100; ++i) synth.nextSample(); });
    require(synth.activeVoices() == 1, "clip stop leaves computer keyboard note held");
    for (int iteration = 0; iteration < 100; ++iteration) {
        pattern.clear();
        for (int n = 0; n < 16; ++n) pattern.add(n + 48, n % 4 + (n % 3) * PianoRollPattern::timeQuantum,
                0.5 + (n % 5) * PianoRollPattern::timeQuantum, .8f, n % 2 == 0 ? .5f : 1.0f);
        mailbox.publish(pattern);
        audio([&] {
            scheduler.beginBlock(mailbox, true, 48000, 137, send);
            for (int sample = 0; sample < 1000; ++sample) {
                scheduler.nextSample(send);
                synth.nextSample();
            }
            scheduler.stop(send);
        });
    }
    require(audioAllocations == 0, "audio scheduler, snapshot delivery and DSP never allocate");
}

// MIDI-08 part 2: notes that carry recorded MPE expression.
struct ExpressiveEvent { int sample{}, pitch{}, voice{-1}; float velocity{}; bool on{}; NoteExpression::Value value{}; };
struct ExpressiveRecorder {
    std::array<ExpressiveEvent, 512> events{};
    std::size_t count{};
    int sample{};
    void operator()(int pitch, float velocity, bool on) noexcept {
        require(count < events.size(), "expressive recorder overflow");
        events[count++] = {sample, pitch, -1, velocity, on, {}};
    }
    void operator()(int pitch, float velocity, bool on, int voice, NoteExpression::Value value) noexcept {
        require(count < events.size(), "expressive recorder overflow");
        events[count++] = {sample, pitch, voice, velocity, on, value};
    }
};
static NoteExpression rising() {
    NoteExpression e;
    e.present = true;
    for (int k = 0; k < NoteExpression::points; ++k) {
        const auto i = static_cast<std::size_t>(k);
        e.pressure[i] = static_cast<std::uint8_t>(k * 18);         // 0 .. 126
        e.bendCents[i] = static_cast<std::int16_t>(k * 100);       // 0 .. 7 semitones
        e.slide[i] = static_cast<std::uint8_t>(64 + k * 9);        // centre .. 127
    }
    return e;
}
static void expressionTests() {
    const auto e = rising();
    require(e.valid(), "a recorded shape is valid");
    const auto start = e.at(0.0), middle = e.at(0.5), end = e.at(1.0);
    require(start.pressure == 0.0 && start.bendSemitones == 0.0 && start.slide == 0.0, "the shape starts at its first point");
    require(std::abs(end.pressure - 126.0 / 127.0) < 1e-9 && std::abs(end.bendSemitones - 7.0) < 1e-9 && end.slide == 1.0,
            "the shape ends at its last point");
    require(std::abs(middle.bendSemitones - 3.5) < 1e-9 && std::abs(middle.pressure - 63.0 / 127.0) < 1e-9,
            "points between are joined by straight lines");
    require(e.at(-1.0).pressure == 0.0 && e.at(std::numeric_limits<double>::quiet_NaN()).pressure == 0.0
            && e.at(2.0).pressure == end.pressure, "values outside the note are held at its ends");
    auto detailed = e;
    detailed.curveCount = 3;
    detailed.curve[0] = {0, 0, 0, 64};
    detailed.curve[1] = {16384, 1200, 127, 127};
    detailed.curve[2] = {65535, 0, 0, 64};
    const auto fastPeak = detailed.at(0.25);
    require(detailed.valid() && std::abs(fastPeak.pressure - 1.0) < 0.0001 && std::abs(fastPeak.bendSemitones - 12.0) < 0.001
            && std::abs(detailed.at(0.625).pressure - 0.5) < 0.0001,
            "timestamped breakpoints preserve a brief bend and pressure peak between the legacy samples");
    detailed.curve[2].position = detailed.curve[1].position;
    require(!detailed.valid(), "timestamped breakpoints must be strictly ordered");
    auto bad = e; bad.bendCents[3] = 4801;
    require(!bad.valid(), "more than 48 semitones of bend is refused");
    bad = e; bad.pressure[0] = 128;
    require(!bad.valid(), "pressure above 127 is refused");

    auto patternBox = std::make_unique<PianoRollPattern>(); auto& pattern = *patternBox;
    pattern.setLoopSteps(8);
    const auto a = pattern.add(60, 0, 4, 0.5f), b = pattern.add(60, 2, 4, 0.7f), plain = pattern.add(64, 0, 4);
    require(!pattern.setExpression(a, bad) && !pattern.find(a)->expression.present, "an invalid shape is not stored");
    require(pattern.setExpression(a, e) && pattern.setExpression(b, e) && pattern.valid(), "notes take a shape");
    NoteExpression none; none.pressure[2] = 90;   // not present: stored as no expression at all
    auto copyBox = std::make_unique<PianoRollPattern>(pattern); auto& copy = *copyBox;
    require(copy.setExpression(b, none) && !copy.find(b)->expression.present && copy.find(b)->expression == NoteExpression{},
            "taking a shape away leaves an ordinary note");

    // Same-pitch overlapping expressive notes each get a voice of their own; the plain note still uses the held gate.
    auto mailboxBox = std::make_unique<PianoRollMailbox>(); auto& mailbox = *mailboxBox;
    mailbox.publish(pattern);
    auto schedulerBox = std::make_unique<PianoRollScheduler>(); auto& scheduler = *schedulerBox;
    ExpressiveRecorder record;
    scheduler.beginBlock(mailbox, true, 800, 120, record);   // 100 samples a sixteenth
    double lastPressure = -1.0;
    bool risingPressure = true;
    const auto before = allocations.load();
    for (record.sample = 0; record.sample < 800; ++record.sample) {
        scheduler.nextSample(record);
        if (record.sample % 50 == 0 && record.sample < 400) {
            scheduler.expression([&](int voice, NoteExpression::Value value) {
                if (voice != 0) return;
                risingPressure = risingPressure && value.pressure >= lastPressure;
                lastPressure = value.pressure;
            });
        }
        if (record.sample == 250) require(scheduler.expressionVoicesInUse() == 2, "both overlapping notes have voices");
        if (record.sample == 450) require(scheduler.expressionVoicesInUse() == 1, "a finished note gives its voice back");
    }
    require(allocations.load() == before, "expressive playback does not allocate");
    require(risingPressure && lastPressure > 0.7, "the first voice follows its note's pressure along the note");
    int voiceOn[2]{}, voiceOff[2]{}, plainOn{}, plainOff{};
    for (std::size_t i = 0; i < record.count; ++i) {
        const auto& event = record.events[i];
        if (event.pitch == 64) { require(event.voice == -1, "a note without a shape plays as before"); (event.on ? plainOn : plainOff)++; continue; }
        require(event.voice == 0 || event.voice == 1, "expressive notes play on voices");
        (event.on ? voiceOn : voiceOff)[event.voice]++;
        if (event.on) require(event.value.pressure == 0.0 && event.value.bendSemitones == 0.0, "a voice starts at its shape's first point");
    }
    require(voiceOn[0] == 1 && voiceOff[0] == 1 && voiceOn[1] == 1 && voiceOff[1] == 1, "each overlapping note starts and ends once");
    require(plainOn == 1 && plainOff == 1, "the plain note plays once");
    scheduler.stop(record);
    require(scheduler.expressionVoicesInUse() == 0, "stopping frees every voice");

    // A sender without the expression form plays everything through the held gate, as before.
    auto oldStyleBox = std::make_unique<PianoRollScheduler>(); auto& oldStyle = *oldStyleBox;
    auto plainBox = std::make_unique<Recorder>(); auto& plainRecord = *plainBox;
    mailbox.publish(pattern);
    oldStyle.beginBlock(mailbox, true, 800, 120, plainRecord);
    for (plainRecord.sample = 0; plainRecord.sample < 800; ++plainRecord.sample) oldStyle.nextSample(plainRecord);
    int sixtyOn{};
    for (std::size_t i = 0; i < plainRecord.count; ++i) sixtyOn += plainRecord.events[i].pitch == 60 && plainRecord.events[i].on;
    require(sixtyOn == 1 && oldStyle.expressionVoicesInUse() == 0, "without the expression form the overlap is one held gate");

    // More expressive notes at once than there are voices: the rest play without their shape, and nothing sticks.
    auto crowdPattern = std::make_unique<PianoRollPattern>(); auto& crowd = *crowdPattern;
    crowd.setLoopSteps(4);
    for (int k = 0; k < PianoRollScheduler::expressionVoices + 2; ++k) crowd.setExpression(crowd.add(40 + k, 0, 2), e);
    auto crowdMail = std::make_unique<PianoRollMailbox>(); auto& crowdBox = *crowdMail;
    crowdBox.publish(crowd);
    auto busyBox = std::make_unique<PianoRollScheduler>(); auto& busy = *busyBox;
    ExpressiveRecorder busyRecord;
    busy.beginBlock(crowdBox, true, 800, 120, busyRecord);
    for (busyRecord.sample = 0; busyRecord.sample < 150; ++busyRecord.sample) busy.nextSample(busyRecord);
    require(busy.expressionVoicesInUse() == PianoRollScheduler::expressionVoices, "every voice is used");
    for (; busyRecord.sample < 400; ++busyRecord.sample) busy.nextSample(busyRecord);
    int ons{}, offs{}, unvoiced{};
    for (std::size_t i = 0; i < busyRecord.count; ++i) {
        ons += busyRecord.events[i].on; offs += !busyRecord.events[i].on;
        unvoiced += busyRecord.events[i].on && busyRecord.events[i].voice < 0;
    }
    require(ons == offs && ons == PianoRollScheduler::expressionVoices + 2 && unvoiced == 2, "extra notes play plainly and all end");
    busy.stop(busyRecord);

    // An edit that keeps a sounding expressive note keeps its voice; deleting it releases the voice.
    auto editingBox = std::make_unique<PianoRollScheduler>(); auto& editing = *editingBox;
    ExpressiveRecorder editRecord;
    mailbox.publish(pattern);
    editing.beginBlock(mailbox, true, 800, 120, editRecord);
    for (editRecord.sample = 0; editRecord.sample < 100; ++editRecord.sample) editing.nextSample(editRecord);
    auto editedBox = std::make_unique<PianoRollPattern>(pattern); auto& edited = *editedBox;
    edited.setVelocity(plain, 0.2f);
    require(editing.updatePattern(edited, editRecord) && editing.expressionVoicesInUse() == 1, "an unrelated edit keeps the voice");
    edited.erase(a);
    const auto sent = editRecord.count;
    require(editing.updatePattern(edited, editRecord) && editing.expressionVoicesInUse() == 0, "deleting the note frees its voice");
    require(editRecord.count == sent + 1 && !editRecord.events[sent].on && editRecord.events[sent].voice == 0, "its voice is released");
    editing.stop(editRecord);
}

// The clip's controller lanes as they play: order against notes, loop wrap, seek, edit and stop.
struct ControlLog {
    int samples{};
    std::vector<std::array<int, 3>> events;   // sample, controller (-1 note on, -2 note off), value
    std::uint32_t channels{};
    void operator()(int note, float, bool on) { events.push_back({samples, on ? -1 : -2, note}); }
    void operator()(alien::ClipControl c) { events.push_back({samples, c.controller, c.value}); channels = c.channels; }
    bool has(int controller, int value) const {
        for (const auto& e : events) if (e[1] == controller && e[2] == value) return true;
        return false;
    }
};

static void modulationEnvelopeTests() {
    auto pattern = std::make_unique<PianoRollPattern>();
    pattern->loopSteps = 4;
    pattern->add(60, 0, 1, .8f); pattern->add(62, 2, 1, .8f);
    const auto velocity = MidiClipEnvelope::parse("0:0.5,480:1.5", "0", timeline::ClipEnvelopeTarget::velocity, 960);
    const auto cc = MidiClipEnvelope::parse("0:0,240:1,480:0", "480", timeline::ClipEnvelopeTarget::cc, 960);
    require(velocity && cc, "valid MIDI envelopes parse");
    require(!MidiClipEnvelope::parse("2:1,1:0", "0", timeline::ClipEnvelopeTarget::cc, 960)
        && !MidiClipEnvelope::parse("0:nan", "0", timeline::ClipEnvelopeTarget::cc, 960)
        && !MidiClipEnvelope::parse("1000:0", "0", timeline::ClipEnvelopeTarget::cc, 960)
        && !MidiClipEnvelope::parse("0:2", "0", timeline::ClipEnvelopeTarget::cc, 960), "bad envelope data refuses");
    pattern->velocityEnvelope = *velocity; pattern->ccEnvelope = *cc;
    require(pattern->setControllerPoint({0, 1, 99}) && pattern->valid(), "source CC1 envelope can override the recorded controller lane");

    struct Log {
        int sample{}, notes{}, controls{}, lastCc{-1};
        std::array<float, 8> velocity{};
        std::array<int, 8> noteSamples{};
        bool reachedMaximum{}, reachedMinimum{}, heardDiscrete{};
        void operator()(int, float value, bool on) noexcept {
            if (on && notes < static_cast<int>(velocity.size())) {
                velocity[notes] = value; noteSamples[notes++] = sample;
            }
        }
        void operator()(ClipControl c) noexcept {
            if (c.controller == 1) {
                lastCc = c.value; ++controls; reachedMaximum |= c.value == 127; reachedMinimum |= c.value == 0;
                if (sample == 0 && c.value == 99) heardDiscrete = true;
            }
        }
    } log;
    auto scheduler = std::make_unique<PianoRollScheduler>();
    auto mailbox = std::make_unique<PianoRollMailbox>();
    require(mailbox->publish(*pattern), "publish MIDI modulation clip");
    scheduler->beginBlock(*mailbox, true, 48000.0, 120.0, log);
    const auto before = allocations.load();
    for (; log.sample < 24001; ++log.sample) scheduler->nextSample(log);
    require(allocations.load() == before, "MIDI modulation playback is allocation-free");
    require(log.notes == 3 && std::abs(log.velocity[0] - .4f) < .001f
        && log.velocity[1] == 1.0f && std::abs(log.velocity[2] - .4f) < .001f,
        "velocity scales notes at their position and wraps with the clip");
    require(log.reachedMaximum && log.reachedMinimum && !log.heardDiscrete, "CC1 sweeps and supersedes the discrete lane");
    for (; log.sample < 27000; ++log.sample) scheduler->nextSample(log);
    require(log.lastCc > 0, "CC1 is active part-way through a repeat");
    scheduler->stop(log);
    require(log.lastCc == 0, "stopping restores CC1");
    require(scheduler->startAt(*pattern, 0, 1.0, log, false), "a Song region can override source CC1");
    const int controls = log.controls;
    scheduler->nextSample(log);
    require(log.controls > controls && log.lastCc == 99, "disabling source CC1 chases recorded controller points");
    pattern->setLoopSteps(1);
    require(pattern->valid() && pattern->ccEnvelope.repeat == 240 && pattern->ccEnvelope.points.back().tick == 240,
        "shortening a clip trims and bounds modulation points");
}

// PARITY-18: a clip's cc envelope can drive any controller, not only CC1.
static void envelopeControllerTests() {
    auto pattern = std::make_unique<PianoRollPattern>();
    pattern->loopSteps = 4;
    pattern->add(60, 0, 1, .8f);
    const auto cc = MidiClipEnvelope::parse("0:0.5", "0", timeline::ClipEnvelopeTarget::cc, 960);
    require(cc.has_value(), "envelope parses");
    pattern->ccEnvelope = *cc;
    require(pattern->ccController == 1, "a clip drives the modulation wheel unless told otherwise");
    pattern->ccController = 11;
    require(pattern->setControllerPoint({0, 11, 20}) && pattern->setControllerPoint({0, 1, 33}) && pattern->valid(),
            "recorded lanes sit beside the envelope");
    struct Log {
        int lastExpression{-1}, lastWheel{-1};
        bool heardRecorded{};
        void operator()(int, float, bool) noexcept {}
        void operator()(ClipControl c) noexcept {
            if (c.controller == 11) { lastExpression = c.value; heardRecorded |= c.value == 20; }
            if (c.controller == 1) lastWheel = c.value;
        }
    } log;
    auto scheduler = std::make_unique<PianoRollScheduler>();
    auto mailbox = std::make_unique<PianoRollMailbox>();
    require(mailbox->publish(*pattern), "publish");
    scheduler->beginBlock(*mailbox, true, 48000.0, 120.0, log);
    for (int i = 0; i < 100; ++i) scheduler->nextSample(log);
    require(log.lastExpression == 64 && !log.heardRecorded, "the envelope drives CC11 and replaces its recorded lane");
    require(log.lastWheel == 33, "the recorded CC1 lane still plays");
    scheduler->stop(log);
    require(log.lastExpression == 127, "stopping brings expression back to full");
    pattern->ccController = 120;
    require(!pattern->valid(), "channel mode messages are not envelope targets");
}

// PARITY-06: step drawing holds one value per grid cell.
static void controllerStepTests() {
    auto pattern = std::make_unique<PianoRollPattern>();
    pattern->loopSteps = 16;
    require(pattern->setControllerPoint({100, 7, 10}) && pattern->setControllerPoint({300, 7, 20})
            && pattern->setControllerPoint({100, 11, 5}), "step drawing fixture");
    require(pattern->drawControllerSteps(7, 0, 0.0, 720, 1.0, 240), "draw steps");
    std::vector<std::array<int, 3>> points;
    for (const auto& p : pattern->controllers) points.push_back({p.tick, p.controller, p.value});
    require(points == std::vector<std::array<int, 3>>{{0, 7, 0}, {100, 11, 5}, {240, 7, 42}, {480, 7, 85}, {720, 7, 127}},
            "one point per cell, replacing that controller's points only");
    require(!pattern->drawControllerSteps(7, 0, 0.0, 720, 1.0, 240), "drawing the same steps again changes nothing");
    require(pattern->drawControllerSteps(7, 500, 0.5, 250, 0.25, 240), "drag backwards");
    int at240 = -1, at480 = -1;
    for (const auto& p : pattern->controllers) {
        if (p.controller != 7) continue;
        if (p.tick == 240) at240 = p.value;
        if (p.tick == 480) at480 = p.value;
    }
    require(at240 == 32 && at480 == 64 && pattern->valid(), "the cells under both ends take the pointer's values");
    require(!pattern->drawControllerSteps(7, 0, 1.0, 100, 1.0, 0), "no grid, no steps");
}

static void controllerPlaybackTests() {
    constexpr int bend = MidiControllerPoint::pitchBend;
    auto pattern = std::make_unique<PianoRollPattern>();
    pattern->loopSteps = 4;
    pattern->notes.push_back({1, 60, 1.0, 1.0});
    pattern->setControllerPoint({0, 7, 90});
    pattern->setControllerPoint({240, bend, 12000});   // with the note's start
    pattern->setControllerPoint({600, 64, 127});

    auto scheduler = std::make_unique<PianoRollScheduler>();
    auto mailbox = std::make_unique<PianoRollMailbox>();
    require(mailbox->publish(*pattern), "publish controller clip");
    ControlLog log;
    const auto run = [&](int samples) {
        for (int i = 0; i < samples; ++i) { scheduler->nextSample(log); ++log.samples; }
    };
    scheduler->beginBlock(*mailbox, true, 48000.0, 120.0, log);
    run(24000);   // one pass
    require(log.events.size() == 5, "one pass plays three points and one note");
    require(log.events[0] == std::array<int, 3>{0, 7, 90}, "the first point plays at once");
    require(log.events[1][0] == 6000 && log.events[1][1] == bend && log.events[2][1] == -1,
            "a point comes before the note it starts with");
    require(log.events[4][1] == 64 && log.events[4][0] >= 14999 && log.events[4][0] <= 15001, "a point plays at its tick");
    require(log.channels == 1u, "notes with no channel give the plain channel");

    log.events.clear();
    run(1);
    require(log.has(7, 90) && !log.has(bend, 8192), "the loop wrap replays the start and leaves the bend");

    log.events.clear();
    scheduler->stop(log);
    require(log.has(bend, 8192) && log.has(64, 0), "stopping centres the bend and lifts the pedal");
    require(!log.has(7, 0), "other controllers keep their value");
    log.events.clear();
    scheduler->stop(log);
    require(log.events.empty(), "a second stop sends nothing");

    // Entering part-way takes the values playing there would have left.
    log.events.clear();
    scheduler->setTiming(48000.0, 120.0);
    require(scheduler->startAt(*pattern, 0, 3.0, log), "start part-way");
    run(1);
    require(log.has(7, 90) && log.has(bend, 12000) && log.has(64, 127) && log.events.size() == 3, "a seek chases each lane");

    // In a later pass, a point further on in the loop still holds from the pass before.
    scheduler->stop(log);
    log.events.clear();
    require(scheduler->startAt(*pattern, 0, 4.5, log), "start in the second pass");
    run(1);
    require(log.has(7, 90) && log.has(bend, 12000) && log.has(64, 127), "a looped seek chases round the loop");

    // Editing while playing: a changed value is sent, a deleted lane goes back to rest.
    log.events.clear();
    pattern->setControllerPoint({0, 7, 40});
    pattern->eraseControllerPoint({600, 64, 127});
    require(scheduler->updatePattern(*pattern, log), "edit while playing");
    run(1);
    require(log.has(7, 40) && log.has(64, 0), "an edit sends the new value and releases a deleted pedal");

    auto grouped = std::make_unique<PianoRollPattern>(*pattern);
    grouped->notes[0].performance.channel = 3;
    scheduler->stop(log);
    require(scheduler->startAt(*grouped, 0, 0.0, log), "start a clip with a note channel");
    run(1);
    require(log.channels == (1u << 3), "controllers follow the channels the notes name");
    scheduler->stop(log);

    // Channel pressure and program change play like the other lanes; stopping releases only the pressure.
    constexpr int pressure = MidiControllerPoint::channelPressure, program = MidiControllerPoint::programChange;
    auto lanes = std::make_unique<PianoRollPattern>(*pattern);
    require(lanes->setControllerPoint({0, program, 5}) && lanes->setControllerPoint({0, pressure, 80}), "new lanes");
    require(!lanes->setControllerPoint({0, MidiControllerPoint::polyPressureLast + 1, 0}) && !lanes->setControllerPoint({0, program, 128})
            && !lanes->setControllerPoint({0, MidiControllerPoint::polyPressure(60), 128}), "lane limits");
    log.events.clear();
    require(scheduler->startAt(*lanes, 0, 0.0, log), "start a clip with a program");
    run(1);
    require(log.has(program, 5) && log.has(pressure, 80), "program and pressure play");
    log.events.clear();
    scheduler->stop(log);
    require(log.has(pressure, 0) && !log.has(program, 0), "stopping releases pressure and leaves the program");

    // PARITY-41: key pressure is its own lane per key; it plays as set and stopping lets each pressed key go.
    const int keyC = MidiControllerPoint::polyPressure(60), keyD = MidiControllerPoint::polyPressure(62);
    auto keys = std::make_unique<PianoRollPattern>(*pattern);
    require(keys->setControllerPoint({0, keyC, 90}) && keys->setControllerPoint({0, keyD, 40})
            && keys->setControllerPoint({0, keyC, 10}) && keys->controllers.size() >= 2, "key pressure points, one lane per key");
    log.events.clear();
    require(scheduler->startAt(*keys, 0, 0.0, log), "start a clip with key pressure");
    run(1);
    require(log.has(keyC, 10) && log.has(keyD, 40), "each key's pressure plays");
    log.events.clear();
    scheduler->stop(log);
    require(log.has(keyC, 0) && log.has(keyD, 0) && !log.has(MidiControllerPoint::polyPressure(61), 0),
            "stopping lets go of the keys that were pressed, and only those");
}

static void controllerPointTests() {
    PianoRollPattern pattern;
    require(pattern.setControllerPoint({480, 64, 127}), "insert sustain");
    require(pattern.setControllerPoint({120, MidiControllerPoint::pitchBend, 8192}), "insert earlier pitch bend");
    require(pattern.setControllerPoint({480, 64, 0}), "replace sustain at the same tick");
    require(!pattern.setControllerPoint({480, 64, 0}), "an identical point makes no edit");
    require(!pattern.setControllerPoint({480, 11, 128}), "reject values outside the CC range");
    require(pattern.valid() && !pattern.empty() && pattern.controllers.size() == 2
        && pattern.controllers.front().tick == 120, "controller-only patterns are valid and sorted");
    pattern.setLoopSteps(2);
    require(pattern.valid() && pattern.controllers.size() == 1, "shortening drops points outside the loop");
    require(pattern.eraseControllerPoint({120, MidiControllerPoint::pitchBend, 0}) && pattern.empty(),
        "erasing requires only a matching tick and controller");
}

static void performanceNoteTests() {
    PianoRollPattern pattern;
    pattern.setLoopSteps(4);
    const auto glide = pattern.add(72, 0, 0.5);
    const auto first = pattern.add(60, 0, 1);
    const auto second = pattern.add(60, 0, 2);
    pattern.find(glide)->performance = {1, 0, true};
    pattern.find(first)->performance = {1, 12, false};
    pattern.find(second)->performance = {2, 0, false};
    require(pattern.valid(), "valid colour groups and slide notes");
    struct Capture {
        std::array<int, 8> events{};
        std::size_t count{};
        int slideSamples{};
        void operator()(int, float, bool) noexcept {}
        void group(const alien::PianoRollNote& note, float velocity, bool on) noexcept {
            events[count++] = on ? note.performance.channel : -note.performance.channel;
            require(!on || velocity > 0.0f, "velocity deviation keeps a sounding note above zero");
        }
        void slide(const alien::PianoRollNote&, float, int samples) noexcept { events[count++] = 72; slideSamples = samples; }
    } capture;
    PianoRollScheduler scheduler;
    scheduler.setTiming(800, 120);
    require(scheduler.startAt(pattern, 0, 0, capture), "a performance pattern launches");
    for (int sample = 0; sample <= 200; ++sample) scheduler.nextSample(capture);
    require(capture.count == 5 && capture.events[0] == 1 && capture.events[1] == 2 && capture.events[2] == 72
        && capture.events[3] == -1 && capture.events[4] == -2 && capture.slideSamples == 50,
        "group gates release independently and a slide follows note-ons without adding a gate");
    const auto* note = pattern.find(first);
    for (std::uint32_t pass = 0; pass < 64; ++pass) {
        const auto velocity = note->playbackVelocity(pass);
        require(velocity == note->playbackVelocity(pass)
            && std::abs(velocity - note->velocity) <= 12.001f / 127.0f, "velocity deviation is repeatable and bounded");
    }
}

static void densePlaybackTest() {
    PianoRollPattern pattern;
    pattern.loopSteps = PianoRollPattern::maxLoopSteps;
    constexpr auto width = PianoRollPattern::maxNotes / PianoRollPattern::maxLoopSteps;
    for (std::size_t i = 0; i < PianoRollPattern::maxNotes; ++i)
        require(pattern.add(48 + static_cast<int>(i % width), static_cast<double>(i / width), 0.5) != 0,
                "all notes fit in a dense clip");
    auto scheduler = std::make_unique<PianoRollScheduler>();
    scheduler->setTiming(800, 120);
    std::size_t starts = 0, stops = 0;
    auto send = [&](int, float, bool on) { if (on) ++starts; else ++stops; };
    const auto before = allocations.load();
    require(scheduler->startAt(pattern, 0, 0, send), "the dense clip launches");
    for (int sample = 0; sample < 100 * pattern.loopSteps; ++sample) scheduler->nextSample(send);
    require(starts == PianoRollPattern::maxNotes && stops == starts, "the scheduler plays and releases every dense-clip note");
    require(allocations.load() == before, "dense playback allocates nothing");
}

// PARITY-06: controller lane points follow the notes they belong to through moves and transforms.
using Points = std::vector<MidiControllerPoint>;
static int at(double steps) { return PianoRollPattern::toTicks(steps); }
static void controllerFollowTests() {
    constexpr int bend = MidiControllerPoint::pitchBend;
    PianoRollPattern base;
    const auto a = base.add(60, 0, 2);
    const auto b = base.add(64, 4, 2);
    for (const auto point : Points{{0, 1, 10}, {at(2), bend, 8192}, {at(3), 1, 30}, {at(4), 1, 40}, {at(20), 1, 99}})
        base.setControllerPoint(point);
    const auto moved = [&](auto edit) {
        auto after = base;
        edit(after);
        followNotes(base, after);
        require(after.valid(), "the followed pattern is valid");
        return after.controllers;
    };
    require(moved([&](auto& p) { p.move(a, 60, 8); })
        == Points{{at(3), 1, 30}, {at(4), 1, 40}, {at(8), 1, 10}, {at(10), bend, 8192}, {at(20), 1, 99}},
        "a moved note takes its points and its end reset; points outside its time stay");
    require(moved([&](auto& p) { p.move(a, 72, 0); p.resize(b, 3); }) == base.controllers,
        "transposing and resizing leave points alone");
    require(moved([&](auto& p) { p.move(a, 60, 1); p.move(b, 64, 5); })
        == Points{{at(1), 1, 10}, {at(3), bend, 8192}, {at(4), 1, 30}, {at(5), 1, 40}, {at(20), 1, 99}},
        "a group move carries the whole block");

    // Shared with a note that stays.
    PianoRollPattern chord;
    const auto low = chord.add(48, 0, 4);
    chord.add(60, 0, 4);
    chord.setControllerPoint({at(1), 1, 55});
    auto shifted = chord;
    shifted.move(low, 48, 8);
    followNotes(chord, shifted);
    require(shifted.controllers == chord.controllers, "a point under a note that stays is not taken away");

    // The process functions carry the points too.
    auto pattern = base;
    PianoRollSelection all; all.selectAll(pattern);
    require(processStretch(pattern, all, {2.0}).changed(), "stretch");
    require(pattern.controllers == Points{{0, 1, 10}, {at(4), bend, 8192}, {at(6), 1, 30}, {at(8), 1, 40}, {at(20), 1, 99}},
        "stretch scales the points with the notes");
    pattern = base;
    require(processReverse(pattern, all).changed(), "reverse");
    require(pattern.controllers == Points{{at(0), 1, 40}, {at(4), 1, 10}, {at(6), bend, 8192}, {at(7), 1, 30}, {at(20), 1, 99}},
        "reverse keeps each note's points with it");

    PianoRollPattern late;
    const auto off = late.add(60, 1.25, 1);
    late.setControllerPoint({at(1.25), MidiControllerPoint::channelPressure, 70});
    PianoRollSelection one; one.add(off);
    require(processQuantize(late, one, {1.0, 1.0, 0.0}).changed(), "quantize");
    require(late.controllers == Points{{at(1), MidiControllerPoint::channelPressure, 70}}, "quantize carries the point");

    // An arpeggiated chord's points stay with its first note.
    PianoRollPattern strummed;
    strummed.add(60, 0, 4); strummed.add(64, 0, 4);
    strummed.setControllerPoint({at(.5), 1, 12});
    PianoRollSelection both; both.selectAll(strummed);
    require(processArpeggiate(strummed, both).changed(), "arpeggiate");
    require(strummed.controllers == Points{{at(.5), 1, 12}}, "arpeggiate leaves the chord's points");

    // Committing a groove moves notes, so their points go too.
    PianoRollPattern straight;
    straight.add(60, 1, 1);
    straight.setControllerPoint({at(1), 1, 40});
    groove::Template swung; swung.grid[1].timingTicks = 60;
    const auto committed = groove::apply(straight, swung, {100, 0, 0, 100});
    require(committed && committed->controllers == Points{{at(1) + 60, 1, 40}}, "a committed groove carries the point");
}

int main() {
    controllerFollowTests();
    densePlaybackTest();
    performanceNoteTests();
    controllerPointTests();
    controllerStepTests();
    controllerPlaybackTests();
    modulationEnvelopeTests();
    envelopeControllerTests();
    modelTests();
    expressionTests();
    fractionalModelTests();
    mailboxTests();
    probabilityTests();
    quantizedClipLaunchTests();
    clipLaunchQuantizationTests();
    timingTests();
    fractionalTimingTests();
    fractionalSnapshotTests();
    snapshotCrossedEndTests();
    subSampleGateTests();
    overlapAndLoopTests();
    overlapEditAndRestartTests();
    editingAndAllocationTests();
    std::cout << "Piano-roll ticks, fractional timing/edits, mailbox concurrency, overlap, transport and allocation passed\n";
}
