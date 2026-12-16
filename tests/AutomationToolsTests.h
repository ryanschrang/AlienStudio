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
}
