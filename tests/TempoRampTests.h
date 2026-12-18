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
    // PARITY-24 part 3: curved ramps. Every shape starts and ends where a straight ramp does and never turns back.
    for (int k = 0; k < ramp::shapeCount; ++k) {
        const auto shape = static_cast<ramp::Shape>(k);
        require(ramp::shaped(shape, 0.0) == 0.0 && ramp::shaped(shape, 1.0) == 1.0 && ramp::shaped(shape, -1.0) == 0.0 && ramp::shaped(shape, 2.0) == 1.0, "a shape runs from 0 to 1");
        const auto curved = ramp::steps(3840, 3840 * 3, 100.0, 140.0, shape);
        require(curved.size() == steps.size() && curved.front().tick == steps.front().tick && curved.back().tick == steps.back().tick && curved.back().bpm == 140.0,
                "a curved ramp has the straight ramp's steps and ends on the target");
        bool up = true;
        for (std::size_t i = 1; i < curved.size(); ++i) up = up && curved[i].bpm >= curved[i - 1].bpm && curved[i].tick > curved[i - 1].tick;
        require(up, "a curved accelerando never slows and its steps are in order");
        const auto curvedDown = ramp::steps(0, 3840, 160.0, 80.0, shape);
        bool down = true;
        for (std::size_t i = 1; i < curvedDown.size(); ++i) down = down && curvedDown[i].bpm <= curvedDown[i - 1].bpm;
        require(down && curvedDown.back().bpm == 80.0, "a curved ritardando never speeds up and lands on the target");
        require(ramp::steps(0, 3840 * 400, 60.0, 180.0, shape).size() <= ramp::maxRampSteps + 1, "a long curved ramp keeps to the step limit");
    }
    require(ramp::steps(0, 3840, 100.0, 140.0, ramp::Shape::straight) == ramp::steps(0, 3840, 100.0, 140.0), "Straight is the part 2 ramp");
    const auto at = [](const std::vector<tl::TempoChange>& r, std::size_t i) { return r[i].bpm; };
    const auto straightRamp = ramp::steps(0, 3840 * 4, 100.0, 200.0);
    const auto easeIn = ramp::steps(0, 3840 * 4, 100.0, 200.0, ramp::Shape::easeIn);
    const auto easeOut = ramp::steps(0, 3840 * 4, 100.0, 200.0, ramp::Shape::easeOut);
    const auto sCurve = ramp::steps(0, 3840 * 4, 100.0, 200.0, ramp::Shape::sCurve);
    const std::size_t quarter = straightRamp.size() / 4, half = (straightRamp.size() - 1) / 2;
    require(at(easeIn, quarter) < at(straightRamp, quarter) && at(easeOut, quarter) > at(straightRamp, quarter), "ease in lags a straight ramp early on and ease out leads it");
    require(at(sCurve, quarter) < at(straightRamp, quarter) && std::abs(at(sCurve, half) - at(straightRamp, half)) < 4.0, "an S-curve starts gently and crosses the line near the middle");
    require(at(easeIn, 1) - at(easeIn, 0) < at(easeIn, easeIn.size() - 2) - at(easeIn, easeIn.size() - 3), "ease in changes slowly first and quickly last");
    require(at(easeOut, 1) - at(easeOut, 0) > at(easeOut, easeOut.size() - 2) - at(easeOut, easeOut.size() - 3), "ease out changes quickly first and slowly last");
    // The curved steps take the time their curve takes: 60 / bpm(beat) summed finely over the ramp.
    for (int k = 1; k < ramp::shapeCount; ++k) {
        const auto shape = static_cast<ramp::Shape>(k);
        const tl::TempoMap curvedMap{ramp::steps(0, 3840 * 4, 80.0, 160.0, shape), 80.0};
        double exactCurve = 0.0;
        constexpr int slices = 20000;
        for (int i = 0; i < slices; ++i) exactCurve += (16.0 / slices) * 60.0 / (80.0 + 80.0 * ramp::shaped(shape, (i + 0.5) / slices));
        require(std::abs(curvedMap.secondsBetween(0.0, 3840.0 * 4.0) - exactCurve) < 0.05, "a curved stepped ramp takes the time its curve takes");
    }
}
