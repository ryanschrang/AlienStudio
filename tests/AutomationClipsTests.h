#pragma once
// PARITY-18 part 1: an automation clip keeps a shape, not values: captured relative to its start and normalized, it
// can be stamped onto any lane at any length, range and repeat; the user's folder refuses what is not a clip.
#include "AutomationClips.h"

static void automationClipsChecks() {
    namespace ac = alien::automation_clips;
    using alien::automation::Point;
    const auto point = [](std::int64_t tick, float value) { Point p; p.tick = tick; p.value = value; return p; };
    // A lane that runs 20 to 120 (a tempo-like range) with a rise and a fall inside ticks 1000..5000.
    const std::vector<Point> lane{point(0, 20.0f), point(1000, 20.0f), point(3000, 120.0f), point(5000, 70.0f), point(6000, 70.0f)};
    const auto clip = ac::capture(lane, 1000, 5000, 20.0f, 120.0f, "Rise and fall");
    require(clip.has_value() && clip->length == 4000 && clip->points.size() == 3, "capture keeps the points of the range, from its start");
    require(clip && clip->points.front().tick == 0 && clip->points[1].tick == 2000 && clip->points.back().tick == 4000, "capture counts ticks from the range start");
    require(clip && clip->points[0].value == 0.0f && clip->points[1].value == 1.0f && std::abs(clip->points[2].value - 0.5f) < 1e-6f, "capture normalizes values across the lane's range");
    require(!ac::capture(lane, 5000, 1000, 20.0f, 120.0f, "x") && !ac::capture(lane, 1000, 5000, 5.0f, 5.0f, "x") && !ac::capture(lane, 1000, 5000, 20.0f, 120.0f, ""), "a reversed range, a flat lane range and an empty name are refused");
    require(!ac::capture(lane, 7000, 9000, 20.0f, 120.0f, "x"), "a range with no points is refused");

    // Stamp at another start, length and range.
    const auto once = ac::place(*clip, 8000, 2000, 1, 0.0f, 1.0f);
    require(once.size() == 3 && once[0].tick == 8000 && once[1].tick == 9000 && once[2].tick == 10000, "place stretches the shape across the span");
    require(once[0].value == 0.0f && once[1].value == 1.0f && std::abs(once[2].value - 0.5f) < 1e-6f, "place maps values into the destination range");
    const auto narrow = ac::place(*clip, 0, 4000, 1, 0.25f, 0.75f);
    require(std::abs(narrow[1].value - 0.75f) < 1e-6f && std::abs(narrow[0].value - 0.25f) < 1e-6f, "a narrower destination range squeezes the shape");
    const auto twice = ac::place(*clip, 0, 8000, 2, 0.0f, 1.0f);
    require(twice.size() == 5 && twice[2].tick == 4000 && twice[2].value == 0.0f && twice[4].tick == 8000, "repeats run back to back across the span, the next one starting where the last ends");
    bool ascending = true;
    for (std::size_t i = 1; i < twice.size(); ++i) ascending = ascending && twice[i].tick > twice[i - 1].tick;
    require(ascending, "placed points are in strict tick order");
    require(ac::place(*clip, 0, 0, 1, 0.0f, 1.0f).empty() && ac::place(*clip, -1, 100, 1, 0.0f, 1.0f).empty() && ac::place(*clip, 0, 100, 0, 0.0f, 1.0f).empty(), "a bad span, start or repeat places nothing");
    require(ac::place(*clip, 0, 2, 1, 0.0f, 1.0f).size() <= clip->points.size(), "a span shorter than the shape drops points rather than crossing them");

    // The point cap holds.
    ac::Clip big; big.name = "big"; big.length = 100000;
    for (std::int64_t i = 0; i < 3000; ++i) big.points.push_back(point(i * 10, 0.5f));
    require(ac::valid(big) && ac::place(big, 0, 100000, 2, 0.0f, 1.0f).empty(), "a stamp that would exceed the lane's point cap is refused");

    // JSON and the user's folder.
    const auto round = ac::fromVar(juce::JSON::parse(juce::JSON::toString(ac::toVar(*clip))));
    require(round.has_value() && *round == *clip, "a clip survives a JSON round trip");
    auto bezier = *clip; bezier.points[0].curve = alien::automation::Curve::bezier; bezier.points[0].handle1 = 0.1f; bezier.points[0].handle2 = 0.9f;
    const auto bezierRound = ac::fromVar(juce::JSON::parse(juce::JSON::toString(ac::toVar(bezier))));
    require(bezierRound && *bezierRound == bezier, "curves and bezier handles are kept");
    auto bad = *clip; bad.points[1].tick = bad.points[0].tick;
    require(!ac::valid(bad) && !ac::fromVar(ac::toVar(bad)), "points that are not ascending are refused");
    bad = *clip; bad.points[1].value = std::nanf("");
    require(!ac::valid(bad), "a NaN value is refused");
    bad = *clip; bad.points[1].value = 1.5f;
    require(!ac::valid(bad), "a value outside 0 to 1 is refused");
    require(!ac::fromVar(juce::JSON::parse("{\"name\":\"x\"}")) && !ac::fromVar(juce::var()) && !ac::fromVar(juce::JSON::parse("[1,2]")), "something that is not a clip is refused");

    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienAutoClips", "", false);
    require(ac::list(folder).empty(), "a missing folder lists nothing");
    require(ac::save(folder, *clip), "a clip saves");
    auto second = *clip; second.name = "Another/odd:name";
    require(ac::save(folder, second), "a name with odd characters saves under a safe file name");
    folder.getChildFile("junk.autoclip.json").replaceWithText("{\"name\": 5}");
    const auto listed = ac::list(folder);
    require(listed.size() == 2 && listed[0].name == "Another/odd:name" && listed[1].name == "Rise and fall", "the folder lists valid clips by name and skips junk");
    require(ac::rename(folder, "Rise and fall", "Renamed") && !ac::rename(folder, "Renamed", "Another/odd:name") && !ac::rename(folder, "Missing", "Z"), "rename works, and refuses a taken or missing name");
    require(ac::remove(folder, "Renamed") && ac::list(folder).size() == 1, "delete removes the clip");
    folder.deleteRecursively();
}
