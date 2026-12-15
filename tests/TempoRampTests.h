#pragma once
// PARITY-24 part 2: a tempo ramp is a run of stepped tempo changes; they must follow the line, end on the target and
// stay inside the Song's limits, and playing them must take the time a straight tempo ramp takes.
#include "TempoRamp.h"

static void tempoRampChecks() {
    namespace tl = alien::timeline;
    namespace ramp = alien::tempo_ramp;
    const auto steps = ramp::steps(3840, 3840 * 3, 100.0, 140.0);
    require(steps.size() == 33 && steps.front().tick == 3840 && steps.back().tick == 3840 * 3, "two bars are eight beats of four steps, then one change that holds the target");
    require(steps.size() >= 2 && steps[steps.size() - 2].tick < steps.back().tick, "steps are in strict tick order");
    require(std::is_sorted(steps.begin(), steps.end(), [](const tl::TempoChange& a, const tl::TempoChange& b) { return a.tick < b.tick; }), "ramp steps are ascending");
    require(steps.front().bpm > 100.0 && steps.front().bpm < 101.0, "the first step is just above the starting tempo");
    require(steps[steps.size() - 2].bpm < 140.0 && steps[steps.size() - 2].bpm > 139.0 && steps.back().bpm == 140.0, "the last step is just under, then the target holds");
    bool rising = true;
    for (std::size_t i = 1; i < steps.size(); ++i) rising = rising && steps[i].bpm >= steps[i - 1].bpm;
    require(rising, "an accelerando never slows");
    const auto down = ramp::steps(0, 3840, 160.0, 80.0);
    bool falling = true;
    for (std::size_t i = 1; i < down.size(); ++i) falling = falling && down[i].bpm <= down[i - 1].bpm;
    require(falling && down.back().bpm == 80.0 && down.front().bpm < 160.0, "a ritardando never speeds up and lands on the target");
    require(ramp::steps(100, 100, 100.0, 120.0).empty() && ramp::steps(200, 100, 100.0, 120.0).empty() && ramp::steps(-5, 100, 100.0, 120.0).empty(), "an empty, reversed or negative range makes nothing");
    require(ramp::steps(0, 3840, 10.0, 120.0).empty() && ramp::steps(0, 3840, 100.0, 1000.0).empty() && ramp::steps(0, 3840, std::nan(""), 120.0).empty(), "a tempo outside 20 to 999 makes nothing");
    const auto flat = ramp::steps(0, 3840, 120.0, 120.0);
    require(std::all_of(flat.begin(), flat.end(), [](const tl::TempoChange& c) { return c.bpm == 120.0; }), "a ramp between equal tempi stays level");
    const auto tiny = ramp::steps(0, 7, 100.0, 120.0);
    require(!tiny.empty() && tiny.back().tick == 7 && tiny.back().bpm == 120.0, "a ramp shorter than a step still ends on the target");
    const auto huge = ramp::steps(0, 3840 * 400, 60.0, 180.0);
    require(huge.size() <= ramp::maxRampSteps + 1, "a long ramp never uses more than the step limit");
    // Playing the steps takes about as long as a straight tempo line would: tempo is linear in beats, so the time over
    // the ramp is the integral of 60 / bpm(beat) = 60 * ln(end / start) / (end - start) per beat.
    std::vector<tl::TempoChange> changes = ramp::steps(0, 3840 * 4, 80.0, 160.0);
    const tl::TempoMap map{changes, 80.0};
    const double beats = 16.0;
    const double exact = beats * 60.0 * std::log(160.0 / 80.0) / (160.0 - 80.0);
    const double stepped = map.secondsBetween(0.0, 3840.0 * 4.0);
    require(std::abs(stepped - exact) < 0.05, "the stepped ramp takes the time a straight tempo ramp takes");
    require(std::abs(map.tempoAt(0.0) - 80.0) < 1.5 && std::abs(map.tempoAt(3840.0 * 4.0) - 160.0) < 1e-9, "the map reads the start and end tempo");
    const auto back = map.tickAfter(0.0, stepped);
    require(std::abs(back - 3840.0 * 4.0) < 1.0, "seconds map back to the ramp's end tick");
}
