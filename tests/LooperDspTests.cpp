// Exact tests for the looper kernel. A 1 kHz sample rate keeps frame counts readable: 30 s is 30000 frames,
// a fade is 3 frames and a bar at 120 bpm is 2000 frames.
#include "LooperDsp.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using alien::dsp::Looper;
using State = Looper::State;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}
static void near(double actual, double expected, const std::string& message) {
    if (!(std::abs(actual - expected) <= 1.0e-4)) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s (got %.6f, expected %.6f)\n", message.c_str(), actual, expected);
    }
}

struct Rig {
    Looper looper;
    Looper::Settings s;
    int block{64};
    Rig() { looper.prepare(1000.0); s.snapToBar = false; s.dry = 0.0f; }
    std::vector<float> run(int frames, float input = 0.0f) {
        std::vector<float> l(static_cast<std::size_t>(frames), input), r = l;
        for (int at = 0; at < frames; at += block)
            looper.process(l.data() + at, r.data() + at, std::min(block, frames - at), s);
        return l;
    }
    // A footswitch press: one frame down, then up. The press takes effect on the frame it is seen.
    std::vector<float> press(bool Looper::LaneControls::*button, int lane, float input = 0.0f) {
        s.lane[lane].*button = true;
        auto out = run(1, input);
        s.lane[lane].*button = false;
        return out;
    }
    void record(int lane, float input = 0.0f) { press(&Looper::LaneControls::record, lane, input); }
    void stopAll() { s.stop = true; run(1); s.stop = false; }
    // Records `frames` frames of `value` as one take; the presses are inside the count.
    void take(int lane, int frames, float value) {
        record(lane, value);
        run(frames - 1, value);
        record(lane);
    }
};

static void firstTakeLoops() {
    Rig rig;
    rig.take(0, 1000, 0.5f);
    check(rig.looper.state(0) == State::playing, "second press plays the first take");
    check(rig.looper.length(0) == 1000 && rig.looper.base() == 1000, "first take sets the base cycle");
    const auto out = rig.run(2000);
    near(out[500], 0.5, "loop plays what was recorded");
    near(out[1500], 0.5, "and repeats it");
    check(std::abs(out[999]) < 0.2f && std::abs(out[1000]) < 0.2f, "the wrap is faded, not a step");
}

static void dryPassesInput() {
    Rig rig;
    rig.s.dry = 1.0f;
    near(rig.run(64, 0.25f)[10], 0.25, "an empty looper passes its input");
    rig.s.dry = 0.0f;
    near(rig.run(640, 0.25f)[600], 0.0, "dry at zero silences the input");
}

static void overdubUndoRedo() {
    Rig rig;
    rig.take(0, 1000, 0.25f);
    rig.run(10);
    rig.record(0, 0.5f);
    check(rig.looper.state(0) == State::overdubbing, "third press overdubs");
    rig.run(999, 0.5f);
    rig.record(0);
    rig.run(10);
    check(rig.looper.state(0) == State::playing, "fourth press plays");
    near(rig.run(1000)[500], 0.75, "overdub adds to the loop");
    rig.press(&Looper::LaneControls::undo, 0);
    near(rig.run(1000)[500], 0.25, "undo takes the overdub back");
    rig.press(&Looper::LaneControls::undo, 0);
    near(rig.run(1000)[500], 0.75, "undo again redoes it");
    rig.press(&Looper::LaneControls::undo, 0);
    rig.run(10);
    rig.record(0, 0.125f);
    rig.run(999, 0.125f);
    rig.record(0);
    rig.run(10);
    near(rig.run(1000)[500], 0.375, "an overdub after undo builds on what is heard");
}

static void feedbackDecaysOldLayers() {
    Rig rig;
    rig.take(0, 1000, 0.5f);
    rig.run(10);
    rig.s.feedback = 0.5f;
    rig.record(0);
    rig.run(999);
    rig.record(0);
    rig.run(10);
    near(rig.run(1000)[500], 0.25, "feedback scales what was there once per overdub pass");
}

static void laterLanesRoundToCycles() {
    Rig rig;
    rig.take(0, 1000, 0.25f);
    rig.run(1000 - 1);          // the take's closing press was frame 0 of the cycle; finish it
    rig.run(500);               // half way through a cycle
    rig.record(1, 0.5f);
    rig.run(999, 0.5f);         // one cycle of material, ending half way through the next
    rig.record(1);
    check(rig.looper.length(1) == 2000, "a take crossing a boundary rounds up to two cycles");
    check(rig.looper.length(0) == 1000, "the base lane keeps its length");
}

static void sloppyPressesStayOneCycle() {
    Rig rig;
    rig.take(0, 1000, 0.25f);   // closing press is cycle position 0
    rig.run(20 - 1);            // 20 frames late
    rig.record(1, 0.5f);
    rig.run(999, 0.5f);
    rig.record(1);              // 20 frames into the next cycle
    check(rig.looper.length(1) == 1000, "late press and late release still make one cycle");
    rig.run(1000 - 20 - 1 - 30); // 30 frames before the next boundary
    rig.record(2, 0.5f);
    rig.run(1029, 0.5f);
    rig.record(2);
    check(rig.looper.length(2) == 1000, "an early press waits for the boundary");
}

static void barSnap() {
    Rig down;
    down.s.snapToBar = true;    // 120 bpm, 4/4: a bar is 2000 frames
    down.take(0, 2100, 0.5f);
    check(down.looper.length(0) == 2000 && down.looper.state(0) == State::playing, "a late press trims to the bar");
    Rig up;
    up.s.snapToBar = true;
    up.take(0, 1900, 0.5f);
    check(up.looper.state(0) == State::recording, "an early press keeps recording to the bar line");
    up.run(200, 0.5f);
    check(up.looper.length(0) == 2000 && up.looper.state(0) == State::playing, "and closes exactly on it");
}

static void muteStopClear() {
    Rig rig;
    rig.take(0, 1000, 0.5f);
    rig.press(&Looper::LaneControls::mute, 0);
    check(rig.looper.muted(0), "mute toggles on");
    near(rig.run(1000)[500], 0.0, "a muted lane is silent");
    rig.press(&Looper::LaneControls::mute, 0);
    near(rig.run(1000)[500], 0.5, "and comes back");
    rig.run(300);
    rig.stopAll();
    check(rig.looper.stopped(), "stop all stops");
    near(rig.run(500)[400], 0.0, "stopped is silent");
    rig.stopAll();
    rig.run(1);
    check(rig.looper.position(0) <= 2, "restarting begins at the top");
    rig.press(&Looper::LaneControls::clear, 0);
    check(rig.looper.state(0) == State::empty && rig.looper.base() == 0, "clearing the only lane forgets the cycle");
    rig.take(0, 400, 0.5f);
    check(rig.looper.base() == 400, "so the next take sets a new one");
}

static void clearedAudioDoesNotReturn() {
    Rig rig;
    rig.take(0, 1000, 0.25f);
    rig.run(999);
    rig.take(1, 1000, 0.5f);
    rig.press(&Looper::LaneControls::clear, 1);
    rig.run(1000 - 1 + 500);
    rig.record(1, 0.0f);        // half way: the first half of this take is never written
    rig.run(299);
    rig.record(1);
    rig.run(10);
    rig.s.lane[0].level = 0.0f;
    rig.run(1000);
    const auto out = rig.run(1000);
    double peak = 0; for (float v : out) peak = std::max(peak, static_cast<double>(std::abs(v)));
    near(peak, 0.0, "unwritten parts of a new take are silent, not the cleared one");
}

static void laneStopsAtThirtySeconds() {
    Rig rig;
    rig.record(0, 0.5f);
    rig.run(31000, 0.5f);
    check(rig.looper.state(0) == State::playing && rig.looper.length(0) == 30000, "a take closes at 30 s");
}

static void blockSizeDoesNotMatter() {
    const auto render = [](int block) {
        Rig rig; rig.block = block;
        rig.take(0, 3000, 0.5f);
        rig.run(10);
        rig.record(0, 0.25f);
        rig.run(1500, 0.25f);
        rig.record(0);
        return rig.run(4000);
    };
    check(render(1) == render(480), "output is the same for any block size");
}

static void savedLoopsComeBack() {
    Rig rig;
    rig.take(0, 1000, 0.5f);
    rig.run(999);
    rig.take(1, 1000, 0.25f);
    rig.press(&Looper::LaneControls::mute, 1);
    Looper::Loop a, b;
    check(rig.looper.read(0, a) && rig.looper.read(1, b), "playing lanes can be read");
    check(a.left.size() == 1000 && b.muted, "with their length and mute");
    Rig other;
    other.looper.load(0, a, rig.looper.base(), 1000.0);
    other.looper.load(1, b, rig.looper.base(), 1000.0);
    check(other.looper.length(0) == 1000 && other.looper.muted(1), "and loaded into another looper");
    near(other.run(1000)[500], 0.5, "which plays them");
    Rig fast;
    fast.looper.prepare(2000.0);
    fast.looper.load(0, a, rig.looper.base(), 1000.0);
    check(fast.looper.length(0) == 2000 && fast.looper.base() == 2000, "a different sample rate keeps the duration");
    Rig busy;
    busy.record(0, 0.5f);
    Looper::Loop c;
    check(!busy.looper.read(0, c), "a lane being recorded cannot be read");
}

static void badInputStaysBounded() {
    Rig rig;
    rig.s.feedback = 9.0f;
    rig.s.lane[0].level = -3.0f;
    rig.s.bpm = 0.0;
    rig.s.snapToBar = true;
    rig.take(0, 100, 0.5f);
    for (float v : rig.run(1000)) check(std::isfinite(v), "nonsense settings stay finite");
}

static void pressesOnAnEmptyLooperChangeNothing() {
    Rig rig;
    rig.press(&Looper::LaneControls::clear, 0);
    rig.press(&Looper::LaneControls::mute, 1);
    rig.press(&Looper::LaneControls::undo, 2);
    rig.stopAll();
    rig.run(64);
    check(rig.looper.edits() == 0 && !rig.looper.stopped(), "buttons on an empty looper do nothing");
}

static void ignoredRecordChangesNothing() {
    Rig rig;
    rig.record(0, 0.5f);
    rig.run(100, 0.5f);
    rig.record(1);
    rig.run(100);
    check(rig.looper.state(1) == State::empty && rig.looper.edits() == 0, "a second record waits for the first cycle");
}

static void stopDuringOverdubKeepsTheLoopClean() {
    Rig rig;
    rig.looper.prepare(48000.0);      // a fade long enough for a pile-up to show
    rig.take(0, 48000, 0.25f);
    rig.run(500);
    rig.record(0, 0.5f);
    rig.run(20000, 0.5f);
    rig.s.stop = true;
    rig.run(400, 0.5f);
    rig.s.stop = false;
    rig.run(1);
    rig.stopAll();
    const auto out = rig.run(48000);
    double high = 0; for (float v : out) high = std::max(high, static_cast<double>(v));
    check(high <= 0.75 + 1.0e-4, "stop during an overdub does not pile input on one frame (peak " + std::to_string(high) + ")");
}

static void anOverdubbingLaneReadsAsItWas() {
    Rig rig;
    rig.take(0, 3000, 0.25f);
    rig.run(10);
    rig.record(0, 0.5f);
    rig.run(1500, 0.5f);
    Looper::Loop loop;
    check(rig.looper.read(0, loop) && loop.left.size() == 3000, "a lane being overdubbed can be read");
    if (loop.left.size() == 3000) {
        near(loop.left[500], 0.25, "without the overdub in progress");
        near(loop.left[2500], 0.25, "where the overdub has not reached yet");
    }
    rig.record(0);
    rig.run(10);
    check(rig.looper.read(0, loop), "and afterwards");
    near(loop.left[500], 0.75, "with the overdub in it");
}

static void reloadKeepsLanesAligned() {
    Rig rig;
    rig.take(0, 1000, 0.1f);
    rig.run(999);               // the next take starts on the second cycle: an odd one
    rig.record(1, 0.4f);
    rig.run(999, 0.4f);
    rig.run(999, 0.2f);
    rig.record(1);
    check(rig.looper.length(1) == 2000, "a two-cycle lane");
    Looper::Loop a, b;
    rig.run(10);
    check(rig.looper.read(0, a) && rig.looper.read(1, b), "both lanes read");
    Rig again;
    again.looper.load(0, a, 1000, 1000.0);
    again.looper.load(1, b, 1000, 1000.0);
    // A fresh load starts at clock 0, where the original recording had lane 1's second half playing.
    const auto loaded = again.run(2000);
    near(loaded[500], 0.3, "after a reload the two-cycle lane keeps its place against the base lane");
    near(loaded[1500], 0.5, "in both cycles");
}

int main() {
    stopDuringOverdubKeepsTheLoopClean();
    anOverdubbingLaneReadsAsItWas();
    reloadKeepsLanesAligned();
    ignoredRecordChangesNothing();
    pressesOnAnEmptyLooperChangeNothing();
    firstTakeLoops();
    dryPassesInput();
    overdubUndoRedo();
    feedbackDecaysOldLayers();
    laterLanesRoundToCycles();
    sloppyPressesStayOneCycle();
    barSnap();
    muteStopClear();
    clearedAudioDoesNotReturn();
    laneStopsAtThirtySeconds();
    blockSizeDoesNotMatter();
    savedLoopsComeBack();
    badInputStaysBounded();
    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("Looper DSP tests passed");
    return 0;
}
