#pragma once
// PARITY-29 part 2: a groove a clip carries shapes how it plays and leaves its notes alone; Commit writes the same
// result into the notes; the same groove always gives the same result.
#include "PianoRollGroove.h"

static void clipGrooveChecks() {
    using namespace alien;
    PianoRollPattern p;
    p.loopSteps = 16;
    const auto a = p.add(60, 0.0, 1.0, 0.8f), b = p.add(62, 1.0, 1.0, 0.8f), c = p.add(64, 2.0, 1.0, 0.8f);
    (void)a; (void)b; (void)c;
    groove::Template swing;
    swing.grid[1] = {60, -0.2};      // odd sixteenths late and softer
    swing.grid[3] = {60, -0.2};
    const auto shaper = groove::toClipGroove(swing, {100, 100, 0, 100, 1});
    require(shaper.valid() && shaper.on(), "a groove with an offset is valid and on");
    require(ClipGroove{}.on() == false && ClipGroove{}.valid(), "the default groove is off");

    const auto& n0 = p.notes[0];
    const auto& n1 = p.notes[1];
    const auto s0 = shaper.shape(n0, 16), s1 = shaper.shape(n1, 16);
    require(s0.startStep == n0.startStep && s0.velocity == n0.velocity, "a note on a cell with no offset is unchanged");
    require(std::abs(s1.startStep - (1.0 + 60.0 / 240.0)) < 1e-9, "an odd sixteenth moves 60 ticks later");
    require(s1.lengthSteps == n1.lengthSteps && s1.velocity < n1.velocity && s1.velocity >= 1.0f / 127.0f, "length is kept and velocity softens inside 1..127");
    require(shaper.shape(n1, 16).startStep == s1.startStep, "shaping twice gives the same result");

    // Amount and timing scale the offset; zero is off.
    auto half = shaper; half.amount = 50;
    require(std::abs(half.shape(n1, 16).startStep - (1.0 + 30.0 / 240.0)) < 1e-9, "50% amount moves half as far");
    auto none = shaper; none.amount = 0;
    require(!none.on() && none.shape(n1, 16).startStep == n1.startStep, "amount 0 changes nothing");

    // A note at the end of the loop never moves past it.
    PianoRollNote last; last.id = 9; last.startStep = 15.0; last.lengthSteps = 1.0;
    require(shaper.shape(last, 16).startStep + last.lengthSteps <= 16.0 + 1e-9, "a late note stays inside the loop");

    // Randomize is fixed per note, within its limits, and differs between notes.
    auto jitter = groove::toClipGroove(groove::Template{}, {100, 100, 100, 100, 7});
    require(jitter.on(), "randomize alone turns a groove on");
    const auto j1 = jitter.shape(n1, 16), j1b = jitter.shape(n1, 16), j2 = jitter.shape(p.notes[2], 16);
    require(j1.startStep == j1b.startStep && j1.velocity == j1b.velocity, "randomize repeats exactly for one note");
    require(std::abs(j1.startStep - n1.startStep) <= 30.0 / 240.0 + 1e-9 && std::abs(j2.startStep - p.notes[2].startStep) <= 30.0 / 240.0 + 1e-9, "jitter stays within 30 ticks");

    // Commit equals playback.
    auto live = p; live.groove = shaper;
    require(live.valid(), "a pattern with a groove is valid");
    const auto baked = groove::apply(p, swing, {100, 100, 0, 100, 1});
    require(baked.has_value() && baked->groove == ClipGroove{}, "Commit drops the groove from the notes it writes");
    for (std::size_t i = 0; i < p.notes.size(); ++i) {
        const auto played = live.groove.shape(live.notes[i], live.loopSteps);
        require(played.startStep == baked->notes[i].startStep && played.velocity == baked->notes[i].velocity, "what plays is what Commit writes");
    }
    require(!samePianoRollPattern(p, live), "a clip with a groove is not the same as one without");
    require(live.notes[1].startStep == 1.0, "the notes themselves stay as written");

    // The scheduler plays the shaped notes: the second note's on-event comes 60 ticks late.
    PianoRollScheduler scheduler;
    struct Rec { std::array<std::pair<int, bool>, 64> ev{}; std::size_t n{}; int sample{};
        void operator()(int pitch, float, bool on) noexcept { if (n < ev.size() && pitch == 62) ev[n++] = {sample, on}; } };
    Rec plain, grooved;
    PianoRollScheduler a1, a2;
    PianoRollMailbox m1, m2;
    m1.publish(p); m2.publish(live);
    a1.beginBlock(m1, true, 800, 120, plain);
    a2.beginBlock(m2, true, 800, 120, grooved);
    for (plain.sample = 0; plain.sample < 1600; ++plain.sample) a1.nextSample(plain);
    for (grooved.sample = 0; grooved.sample < 1600; ++grooved.sample) a2.nextSample(grooved);
    require(plain.n > 0 && grooved.n > 0 && grooved.ev[0].first > plain.ev[0].first, "the player starts the swung note later than the straight one");
}
