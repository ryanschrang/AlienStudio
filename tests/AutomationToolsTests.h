#pragma once
// PARITY-33 part 1: thinning, scaling and stamping an LFO on a stretch of an automation lane. The tools are pure; the
// lane is changed by WriteAutomationLane (one Undo step), which AutomationWriterTests covers in its own right.
#include "AutomationTools.h"

static void automationToolsChecks() {
    namespace au = alien::automation;
    namespace tools = alien::automation_tools;
    const auto point = [](std::int64_t tick, float value, au::Curve curve = au::Curve::linear) { au::Point p; p.tick = tick; p.value = value; p.curve = curve; return p; };

    // Thinning keeps the shape within the tolerance, the ends, and fewer points.
    {
        std::vector<au::Point> noisy;
        for (int i = 0; i <= 200; ++i) noisy.push_back(point(i * 10, 0.5f + 0.4f * std::sin(i * 0.05f) + ((i % 2) ? 0.002f : -0.002f)));
        const auto thinned = tools::thin(noisy, 0, 2000, 0.01);
        require(thinned.size() < noisy.size() / 3 && thinned.front() == noisy.front() && thinned.back() == noisy.back(), "thinning drops most of a noisy pass and keeps its ends");
        double worst = 0.0;
        for (const auto& p : noisy) {
            const auto right = std::lower_bound(thinned.begin(), thinned.end(), p.tick, [](const au::Point& a, std::int64_t t) { return a.tick < t; });
            const auto& b = *right; const auto& a = right == thinned.begin() ? *right : *(right - 1);
            const double line = b.tick == a.tick ? a.value : a.value + (b.value - a.value) * static_cast<double>(p.tick - a.tick) / static_cast<double>(b.tick - a.tick);
            worst = std::max(worst, std::abs(static_cast<double>(p.value) - line));
        }
        require(worst <= 0.0101, "no original point is further than the tolerance from the thinned line");
        require(tools::thin(noisy, 0, 2000, 0.0).size() >= noisy.size() - 2 && tools::thin(noisy, 0, 2000, 0.0).size() <= noisy.size(), "no tolerance keeps (nearly) every point");
        const auto straight = std::vector<au::Point>{point(0, 0.0f), point(100, 0.25f), point(200, 0.5f), point(300, 0.75f), point(400, 1.0f)};
        require(tools::thin(straight, 0, 400, 0.001).size() == 2, "points on a straight line reduce to its two ends");
        auto stepped = straight; stepped[2].curve = au::Curve::hold;
        const auto kept = tools::thin(stepped, 0, 400, 0.001);
        require(std::any_of(kept.begin(), kept.end(), [](const au::Point& p) { return p.tick == 200; }), "a hold step is never thinned away");
        const auto partial = tools::thin(straight, 100, 300, 0.001);
        require(partial.size() == 2 && partial.front().tick == 100 && partial.back().tick == 300, "only the range is thinned");
        require(tools::thin({}, 0, 100, 0.1).empty() && tools::thin({point(5, 0.1f)}, 0, 100, 0.1).size() == 1 && tools::thin(straight, 0, 400, -1.0).size() == straight.size(), "empty, single and bad-tolerance input is left alone");
    }
    // Scaling moves values about the middle of the range's values, inside the lane's limits.
    {
        const std::vector<au::Point> lane{point(0, 0.2f), point(100, 0.8f), point(200, 0.5f), point(300, 0.9f)};
        const auto same = tools::scale(lane, 0, 300, 1.0, 0.0f, 1.0f);
        require(same == lane, "scaling by 1 changes nothing");
        const auto half = tools::scale(lane, 0, 300, 0.5, 0.0f, 1.0f);   // values 0.2..0.9: middle 0.55
        require(std::abs(half[0].value - 0.375f) < 1e-6f && std::abs(half[3].value - 0.725f) < 1e-6f, "scaling by a half halves the distance from the middle");
        const auto flat = tools::scale(lane, 0, 300, 0.0, 0.0f, 1.0f);
        require(std::all_of(flat.begin(), flat.end(), [&](const au::Point& p) { return std::abs(p.value - 0.55f) < 1e-6f; }), "scaling by 0 flattens to the middle");
        const auto wide = tools::scale(lane, 0, 300, 4.0, 0.0f, 1.0f);
        require(wide[0].value == 0.0f && wide[3].value == 1.0f, "values stop at the lane's limits");
        const auto back = tools::scale(half, 0, 300, 2.0, 0.0f, 1.0f);
        require(std::abs(back[1].value - lane[1].value) < 1e-5f, "scaling by 2 undoes scaling by a half");
        require(tools::scale(lane, 100, 200, 0.5, 0.0f, 1.0f).size() == 2 && tools::scale({}, 0, 10, 2.0, 0.0f, 1.0f).empty() && tools::scale(lane, 0, 300, -1.0, 0.0f, 1.0f) == lane, "only the range, and bad input is left alone");
    }
    // Stamping: points follow the shape, stay in range and in order, and join the range's ends.
    {
        const auto sine = tools::stampLfo(1000, 5000, static_cast<int>(alien::LfoShape::sine), 2.0, 1.0, 0.5f, 0.0f, 1.0f);
        require(sine.size() == 33 && sine.front().tick == 1000 && sine.back().tick == 5000, "two cycles are about sixteen points each, ends included");
        require(std::is_sorted(sine.begin(), sine.end(), [](const au::Point& a, const au::Point& b) { return a.tick < b.tick; })
                && std::adjacent_find(sine.begin(), sine.end(), [](const au::Point& a, const au::Point& b) { return a.tick == b.tick; }) == sine.end(), "stamped points are in strict tick order");
        require(std::all_of(sine.begin(), sine.end(), [](const au::Point& p) { return p.value >= 0.0f && p.value <= 1.0f; }), "stamped values stay in the lane's limits");
        require(std::abs(sine[4].value - 1.0f) < 1e-5f && std::abs(sine[12].value) < 1e-5f && std::abs(sine[8].value - 0.5f) < 1e-5f, "a full-depth sine peaks, dips and crosses the centre where it should");
        const auto shallow = tools::stampLfo(0, 1600, static_cast<int>(alien::LfoShape::square), 1.0, 0.25, 0.5f, 0.0f, 1.0f);
        require(std::abs(shallow[1].value - 0.625f) < 1e-6f && std::abs(shallow[12].value - 0.375f) < 1e-6f, "depth is a share of the lane's half-range");
        const auto pan = tools::stampLfo(0, 1600, static_cast<int>(alien::LfoShape::saw), 1.0, 1.0, 0.0f, -1.0f, 1.0f);
        require(pan.front().value == -1.0f && pan[15].value > 0.8f && pan[15].value < 1.0f, "a pan lane's stamp swings across -1 to 1");
        require(tools::stampLfo(0, 0, 0, 1.0, 1.0, 0.5f, 0, 1).empty() && tools::stampLfo(0, 100, 0, 0.0, 1.0, 0.5f, 0, 1).empty(), "an empty range or no cycles stamps nothing");
        const auto crowded = tools::stampLfo(0, 5, 0, 100.0, 1.0, 0.5f, 0, 1);
        require(std::is_sorted(crowded.begin(), crowded.end(), [](const au::Point& a, const au::Point& b) { return a.tick < b.tick; }) && crowded.back().tick == 5, "a range too short for its points still gives ordered points");
        const auto huge = tools::stampLfo(0, 1000000, 0, 100000.0, 1.0, 0.5f, 0, 1);
        require(huge.size() <= au::maxPoints, "a stamp never exceeds the most points a lane holds");
    }
    // Through the command: a tool's result replaces its range as one Undo step.
    {
        auto engine = std::make_unique<ToneEngine>();
        alien::ProjectController c(*engine);
        cmd::CommandEngine commands(c);
        c.pushDocumentToEngine();
        c.markAsNewBaseline();
        alien::automation_edit::LaneRef lane; lane.track = 0; lane.parameter = au::Parameter::volume;
        std::vector<au::Point> source;
        for (int i = 0; i <= 40; ++i) source.push_back(point(i * 20, 1.0f + 0.4f * std::sin(i * 0.2f)));
        require(commands.execute(cmd::WriteAutomationLane{lane, 0, 800, std::make_shared<const std::vector<au::Point>>(source)}).ok, "a lane to thin");
        const auto held = [&]() { for (const auto& l : c.timeline().automationLanes) if (l.track == 0 && l.parameter == au::Parameter::volume) return l.points; return std::vector<au::Point>{}; };
        require(held() == source, "the lane holds the points");
        const auto thinned = tools::thin(held(), 0, 800, 0.02);
        require(thinned.size() < source.size() && commands.execute(cmd::WriteAutomationLane{lane, 0, 800, std::make_shared<const std::vector<au::Point>>(thinned)}).ok && held() == thinned, "the thinned points replace the range");
        require(c.undo() && held() == source, "one Undo brings every point back");
        const auto stamped = tools::stampLfo(0, 800, static_cast<int>(alien::LfoShape::triangle), 1.0, 0.5, 1.0f, au::minimum(au::Parameter::volume), au::maximum(au::Parameter::volume));
        require(commands.execute(cmd::WriteAutomationLane{lane, 0, 800, std::make_shared<const std::vector<au::Point>>(stamped)}).ok && held() == stamped, "a stamped LFO replaces the range");
        require(alien::toProjectData(c.document()).valid(), "the project stays valid");
    }
    // PARITY-33 part 2: the pencil turns a drawn stroke into points on a grid.
    {
        require(tools::pencil({}, 240, 0.0f, 1.0f).points.empty() && tools::pencil({point(0, 0.5f)}, 0, 0.0f, 1.0f).points.empty(), "no stroke or no step draws nothing");
        require(tools::pencil({point(0, std::numeric_limits<float>::quiet_NaN())}, 240, 0.0f, 1.0f).points.empty(), "a stroke with a value that is not a number draws nothing");
        const auto ramp = tools::pencil({point(0, 0.0f), point(960, 1.0f)}, 240, 0.0f, 1.0f);
        require(ramp.from == 0 && ramp.to == 960 && ramp.points.size() == 5 && ramp.points[2].tick == 480 && std::abs(ramp.points[2].value - 0.5f) < 1e-6f
                && ramp.points.front().value == 0.0f && ramp.points.back().value == 1.0f, "a ramp is drawn on every grid step");
        const auto off = tools::pencil({point(100, 0.2f), point(700, 0.8f)}, 240, 0.0f, 1.0f);
        require(off.from == 0 && off.to == 720 && off.points.front().tick == 0 && off.points.front().value == 0.2f && off.points.back().tick == 720 && off.points.back().value == 0.8f,
                "a stroke off the grid covers the steps around it, holding its ends");
        require(tools::pencil({point(960, 1.0f), point(0, 0.0f)}, 240, 0.0f, 1.0f).points == ramp.points, "a stroke drawn right to left is the same line");
        const auto same = tools::pencil({point(480, 0.1f), point(480, 0.9f)}, 240, 0.0f, 1.0f);
        require(same.points.size() == 1 && same.points[0].value == 0.9f, "of two samples at one tick the later one wins");
        const auto clipped = tools::pencil({point(0, -3.0f), point(480, 7.0f)}, 240, 0.0f, 1.0f);
        require(clipped.points.front().value == 0.0f && clipped.points.back().value == 1.0f, "values stay inside the lane's range");
        const auto huge = tools::pencil({point(0, 0.0f), point(40000000, 1.0f)}, 240, 0.0f, 1.0f);
        require(!huge.points.empty() && huge.points.size() <= static_cast<std::size_t>(au::maxPoints), "a stroke too long for the lane gets a coarser grid");
        bool ordered = true; for (std::size_t i = 1; i < huge.points.size(); ++i) ordered = ordered && huge.points[i].tick > huge.points[i - 1].tick;
        require(ordered, "the drawn points are in tick order");
        auto engine = std::make_unique<ToneEngine>();
        alien::ProjectController c(*engine);
        cmd::CommandEngine commands(c);
        c.pushDocumentToEngine();
        c.markAsNewBaseline();
        alien::automation_edit::LaneRef lane; lane.track = 0; lane.parameter = au::Parameter::volume;
        const auto held = [&]() { for (const auto& l : c.timeline().automationLanes) if (l.track == 0 && l.parameter == au::Parameter::volume) return l.points; return std::vector<au::Point>{}; };
        const auto drawn = tools::pencil({point(0, 0.5f), point(960, 1.5f)}, 240, au::minimum(au::Parameter::volume), au::maximum(au::Parameter::volume));
        require(commands.execute(cmd::WriteAutomationLane{lane, drawn.from, drawn.to, std::make_shared<const std::vector<au::Point>>(drawn.points)}).ok && held() == drawn.points, "a drawn stroke is written to the lane");
        require(c.undo() && held().empty(), "one Undo takes the whole stroke back");
    }
    // PARITY-33 part 3: flip, reverse and tilt.
    {
        const auto valueAt = [](const std::vector<au::Point>& points, std::int64_t tick) { au::Lane l; l.points = points; return l.valueAt(static_cast<double>(tick), 0.0f); };
        const std::vector<au::Point> lane{point(0, 0.2f), point(480, 0.9f, au::Curve::hold), point(960, 0.4f, au::Curve::exponential), point(1440, 0.6f)};
        const auto flipped = tools::flip(lane, 0, 1440, 0.0f, 1.0f);
        require(flipped.size() == lane.size() && std::abs(flipped[0].value - 0.8f) < 1e-6f && std::abs(flipped[1].value - 0.1f) < 1e-6f
                && flipped[1].curve == au::Curve::hold && flipped[2].curve == au::Curve::exponential, "flip turns the values upside down and keeps the curves");
        for (std::int64_t t = 0; t <= 1440; t += 60)
            require(std::abs(valueAt(flipped, t) - (1.0f - valueAt(lane, t))) < 1e-5f, "a flipped lane plays the original upside down at every tick");
        const auto ranged = tools::flip({point(0, 2.0f), point(100, 0.5f)}, 0, 100, 0.0f, 2.0f);
        require(ranged[0].value == 0.0f && ranged[1].value == 1.5f, "flip uses the lane's own range");
        require(tools::flip(lane, 480, 960, 0.0f, 1.0f).size() == 2, "only the range is flipped");

        // Reverse: a straight line and a bezier are exact; a hold jumps at the other end; an exponential follows its shape.
        const auto backwards = tools::reverse({point(0, 0.0f), point(960, 1.0f)}, 0, 960);
        require(backwards.size() == 2 && backwards[0].tick == 0 && backwards[0].value == 1.0f && backwards[1].tick == 960 && backwards[1].value == 0.0f, "a ramp up reversed is a ramp down");
        auto curvy = point(0, 0.0f, au::Curve::bezier); curvy.handle1 = 0.1f; curvy.handle2 = 0.3f;
        const std::vector<au::Point> bent{curvy, point(960, 1.0f)};
        const auto unbent = tools::reverse(bent, 0, 960);
        require(unbent.size() == 2 && unbent[0].curve == au::Curve::bezier && au::validShape(unbent[0]) && au::validShape(unbent[1]), "a reversed bezier is still a valid bezier");
        for (std::int64_t t = 0; t <= 960; t += 40)
            require(std::abs(valueAt(unbent, t) - valueAt(bent, 960 - t)) < 1e-5f, "a reversed bezier plays the original backwards");
        const std::vector<au::Point> step{point(0, 0.2f, au::Curve::hold), point(960, 0.8f)};
        const auto stepBack = tools::reverse(step, 0, 960);
        require(valueAt(stepBack, 0) == 0.8f && std::abs(valueAt(stepBack, 2) - 0.2f) < 1e-6f && std::abs(valueAt(stepBack, 959) - 0.2f) < 1e-6f
                && std::abs(valueAt(stepBack, 960) - 0.2f) < 1e-6f, "a reversed hold jumps at its start and holds the earlier value");
        const std::vector<au::Point> rising{point(0, 0.0f, au::Curve::exponential), point(960, 1.0f)};
        const auto falling = tools::reverse(rising, 0, 960);
        require(falling.size() == static_cast<std::size_t>(tools::exponentialPieces) + 1, "a reversed exponential is written as straight pieces");
        double worst = 0.0;
        for (std::int64_t t = 0; t <= 960; t += 10) worst = std::max(worst, std::abs(static_cast<double>(valueAt(falling, t)) - valueAt(rising, 960 - t)));
        require(worst < 0.05, "the straight pieces follow the reversed exponential closely");
        const auto inner = tools::reverse(lane, 480, 1440);
        require(inner.front().tick == 480 && inner.front().value == 0.6f && inner.back().tick == 1440 && inner.back().value == 0.9f
                && inner.back().curve == au::Curve::linear, "reverse mirrors inside the range and keeps the curve after it");
        bool ordered = true; for (std::size_t i = 1; i < inner.size(); ++i) ordered = ordered && inner[i].tick > inner[i - 1].tick;
        require(ordered, "reversed points are in tick order");
        for (const auto& p : inner) require(au::validShape(p), "reversed points have valid shapes");
        require(tools::reverse({}, 0, 100).empty() && tools::reverse({point(10, 0.3f)}, 0, 100).front().tick == 90, "empty and single-point ranges reverse simply");

        // Tilt lowers the start and raises the end (or the other way), keeps the middle and stays inside the range.
        const std::vector<au::Point> flat{point(0, 0.5f), point(500, 0.5f), point(1000, 0.5f)};
        const auto up = tools::tilt(flat, 0, 1000, 0.5, 0.0f, 1.0f);
        require(std::abs(up[0].value - 0.25f) < 1e-6f && std::abs(up[1].value - 0.5f) < 1e-6f && std::abs(up[2].value - 0.75f) < 1e-6f, "tilting up lowers the start and raises the end");
        const auto down = tools::tilt(flat, 0, 1000, -0.5, 0.0f, 1.0f);
        require(down[0].value > down[2].value, "a negative tilt leans the range down");
        const auto clamped = tools::tilt({point(0, 0.05f), point(1000, 0.95f)}, 0, 1000, 1.0, 0.0f, 1.0f);
        require(clamped[0].value == 0.0f && clamped[1].value == 1.0f, "tilted values stay inside the lane's range");
        require(tools::tilt(flat, 0, 1000, 0.0, 0.0f, 1.0f) == flat, "no tilt changes nothing");

        // PARITY-33 part 4: time skew moves points in time, keeps the ends, values and order.
        const std::vector<au::Point> evenly{point(0, 0.1f), point(250, 0.2f), point(500, 0.3f), point(750, 0.4f), point(1000, 0.5f)};
        const auto early = tools::skew(evenly, 0, 1000, 2.0);
        require(early.size() == 5 && early.front().tick == 0 && early.back().tick == 1000, "skew keeps the first and last points where they are");
        require(early[2].tick == 250 && early[1].tick < 250 && early[3].tick < 750, "a power above 1 pulls the points toward the start");
        require(early[1].value == 0.2f && early[4].value == 0.5f, "skew changes no value");
        const auto late = tools::skew(evenly, 0, 1000, 0.5);
        require(late[2].tick == 707 && late[1].tick > 250, "a power below 1 pushes the points toward the end");
        require(tools::skew(evenly, 0, 1000, 1.0) == evenly && tools::skew(evenly, 0, 1000, 0.0) == evenly && tools::skew(evenly, 0, 1000, -1.0) == evenly, "a power of 1 or one that is not usable changes nothing");
        bool skewRising = true;
        for (const double power : {0.2, 0.67, 1.5, 4.0, 50.0}) { const auto s = tools::skew(evenly, 0, 1000, power); for (std::size_t i = 1; i < s.size(); ++i) skewRising = skewRising && s[i].tick > s[i - 1].tick; }
        require(skewRising, "skewed points stay in strictly rising tick order");
        require(tools::skew({point(0, 0.1f), point(1, 0.2f), point(2, 0.3f), point(1000, 0.4f)}, 0, 1000, 8.0).size() < 4, "points that land on one tick keep only the first");

        // Written through WriteAutomationLane, a transform is one Undo step.
        auto engine = std::make_unique<ToneEngine>();
        alien::ProjectController c(*engine);
        cmd::CommandEngine commands(c);
        c.pushDocumentToEngine();
        c.markAsNewBaseline();
        alien::automation_edit::LaneRef ref; ref.track = 0; ref.parameter = au::Parameter::volume;
        const auto held = [&]() { for (const auto& l : c.timeline().automationLanes) if (l.track == 0 && l.parameter == au::Parameter::volume) return l.points; return std::vector<au::Point>{}; };
        const auto lo = au::minimum(au::Parameter::volume), hi = au::maximum(au::Parameter::volume);
        const std::vector<au::Point> source{point(0, 0.2f), point(480, 1.4f, au::Curve::hold), point(960, 0.7f)};
        require(commands.execute(cmd::WriteAutomationLane{ref, 0, 960, std::make_shared<const std::vector<au::Point>>(source)}).ok && held() == source, "a lane to transform");
        for (const auto& shaped : {tools::flip(source, 0, 960, lo, hi), tools::reverse(source, 0, 960), tools::tilt(source, 0, 960, 0.25, lo, hi), tools::skew(source, 0, 960, 2.0)}) {
            require(commands.execute(cmd::WriteAutomationLane{ref, 0, 960, std::make_shared<const std::vector<au::Point>>(shaped)}).ok && held() == shaped, "a transformed range is written to the lane");
            require(alien::toProjectData(c.document()).valid(), "the project stays valid after a transform");
            require(c.undo() && held() == source, "one Undo takes the transform back");
        }
    }
}
