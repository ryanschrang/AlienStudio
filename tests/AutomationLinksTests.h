#pragma once
// T1-07 / PARITY-18: linked automation stamps. A clip is pooled in the project and stamped onto lanes; editing the
// pooled clip rewrites every stamp made from it as one Undo step, and the lane keeps ordinary points.
#include "AutomationLinks.h"

static void automationLinksChecks() {
    namespace au = alien::automation;
    namespace ac = alien::automation_clips;
    namespace al = alien::automation_links;
    const auto point = [](std::int64_t tick, float value) { au::Point p; p.tick = tick; p.value = value; return p; };

    const auto clipOf = [&](std::vector<au::Point> points, std::int64_t to, const char* name) {
        const auto made = ac::capture(points, 0, to, 0.0f, 1.0f, name);
        require(made.has_value(), "a clip can be made from those points");
        return *made;
    };
    // The data: what a valid pool and stamp look like.
    {
        al::Links links;
        require(links.empty() && links.valid(), "no links is valid");
        const auto clip = ac::capture({point(0, 0.0f), point(400, 1.0f), point(800, 0.5f)}, 0, 800, 0.0f, 1.0f, "Swell");
        require(clip.has_value(), "a clip to pool");
        links.pool.push_back(*clip);
        al::Stamp s; s.clip = "Swell"; s.track = 7; s.start = 0; s.span = 800; s.low = 0.2f; s.high = 1.2f;
        links.stamps.push_back(s);
        require(links.valid(), "a stamp of a pooled clip on a track is valid");
        auto bad = links; bad.stamps[0].clip = "Missing";
        require(!bad.valid(), "a stamp of a clip that is not pooled is refused");
        bad = links; bad.stamps[0].track = 0;
        require(!bad.valid(), "a stamp must name a track or a plugin parameter");
        bad = links; bad.stamps[0].instance = 4; bad.stamps[0].parameterId = "cutoff";
        require(!bad.valid(), "a stamp names a track or a plugin, not both");
        bad = links; bad.stamps[0].repeats = 0;
        require(!bad.valid(), "a stamp repeats at least once");
        bad = links; bad.stamps[0].low = 2.0f; bad.stamps[0].high = 1.0f;
        require(!bad.valid(), "a stamp's range cannot run backwards");
        bad = links; bad.pool.push_back(*clip);
        require(!bad.valid(), "two pooled clips cannot share a name");
    }

    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();
    alien::automation_edit::LaneRef lane0; lane0.track = 0; lane0.parameter = au::Parameter::volume;
    alien::automation_edit::LaneRef lane1; lane1.track = 1; lane1.parameter = au::Parameter::volume;
    const auto held = [&](int track) {
        for (const auto& l : c.timeline().automationLanes) if (l.track == track && l.parameter == au::Parameter::volume) return l.points;
        return std::vector<au::Point>{};
    };
    const auto swell = clipOf({point(0, 0.0f), point(400, 1.0f), point(800, 0.5f)}, 800, "Swell");
    cmd::StampLinkedAutomation stamp; stamp.lane = lane0; stamp.clip = swell; stamp.start = 0; stamp.span = 800; stamp.low = 0.2f; stamp.high = 1.2f;

    // Stamping writes the lane, pools the clip and remembers where; the preview says the same.
    {
        const auto predicted = commands.preview(cmd::Command{stamp});
        require(predicted.ok && predicted.after.automationLinks.stamps.size() == 1, "preview predicts the stamp");
        require(d.automationLinks.empty() && held(0).empty(), "preview changes nothing");
    }
    require(commands.execute(stamp).changed && c.undoLabel() == "Stamp linked automation clip", "a linked stamp is one Undo step");
    const auto placed = ac::place(swell, 0, 800, 1, 0.2f, 1.2f);
    require(held(0) == placed && d.automationLinks.pool.size() == 1 && d.automationLinks.stamps.size() == 1, "the lane holds the clip and the project remembers the stamp");
    require(c.undo() && held(0).empty() && d.automationLinks.empty() && c.redo() && held(0) == placed && d.automationLinks.stamps.size() == 1, "Undo and Redo move the lane and the link together");
    require(cmd::describe(d, cmd::Command{stamp}).contains("Swell"), "it describes itself");

    // A second stamp of the same clip on another lane and range; a hand-made point between them is not part of either.
    cmd::StampLinkedAutomation second = stamp; second.lane = lane1; second.start = 1600; second.low = 0.0f; second.high = 1.0f;
    require(commands.execute(second).ok && d.automationLinks.pool.size() == 1 && d.automationLinks.stamps.size() == 2, "the same clip is pooled once however often it is stamped");
    require(commands.execute(cmd::WriteAutomationLane{lane0, 1200, 1200, std::make_shared<const std::vector<au::Point>>(std::vector<au::Point>{point(1200, 0.9f)})}).ok, "a hand-made point");

    // Editing the pooled clip rewrites every stamp, once, as one Undo step.
    const auto flat = clipOf({point(0, 1.0f), point(800, 1.0f)}, 800, "Swell");
    cmd::EditLinkedAutomationClip edit; edit.clip = flat;
    {
        const auto predicted = commands.preview(cmd::Command{edit});
        require(predicted.ok && predicted.changed, "preview predicts the edit");
    }
    const auto before0 = held(0), before1 = held(1);
    require(commands.execute(edit).changed && c.undoLabel() == "Edit linked automation clip", "editing a linked clip is one Undo step");
    require(held(0) != before0 && held(1) != before1, "both lanes were rewritten");
    bool flatOne = true, flatTwo = true;
    for (const auto& p : held(0)) if (p.tick <= 800) flatOne = flatOne && std::abs(p.value - 1.2f) < 1e-5f;
    for (const auto& p : held(1)) flatTwo = flatTwo && std::abs(p.value - 1.0f) < 1e-5f;
    require(flatOne && flatTwo, "each lane follows the new shape through its own value range");
    const auto firstLane = held(0);
    require(std::any_of(firstLane.begin(), firstLane.end(), [](const au::Point& p) { return p.tick == 1200 && p.value == 0.9f; }), "a point outside the stamped ranges is left alone");
    require(c.undo() && held(0) == before0 && held(1) == before1 && d.automationLinks.pool[0] == swell, "one Undo restores both lanes and the clip");
    require(c.redo() && d.automationLinks.pool[0] == flat, "Redo edits them again");

    // Refusals.
    cmd::EditLinkedAutomationClip unknown; unknown.clip = clipOf({point(0, 0.0f), point(10, 1.0f)}, 10, "Nothing");
    require(!commands.execute(unknown).ok, "a clip that is not pooled cannot be edited");
    cmd::StampLinkedAutomation clash = stamp; clash.clip = swell;   // "Swell" is pooled as the flat shape now
    require(!commands.execute(clash).ok, "a different clip under a pooled name is refused");
    cmd::StampLinkedAutomation macro = second; macro.clip = clipOf({point(0, 0.0f), point(10, 1.0f)}, 10, "Other");
    macro.lane = alien::automation_edit::macroLaneRef(alien::RackStage::track, 0, 0);
    require(!commands.execute(macro).ok, "a macro lane cannot take a linked stamp");
    cmd::StampLinkedAutomation wild = second; wild.repeats = 99;
    require(!commands.execute(wild).ok, "too many repeats are refused");

    // Stamping over an older stamp replaces its record.
    cmd::StampLinkedAutomation over = second; over.clip = flat; over.start = 1700; over.span = 400; over.low = 0.5f; over.high = 0.6f;
    require(commands.execute(over).ok && d.automationLinks.stamps.size() == 2 && d.automationLinks.stamps.back().start == 1700, "a stamp over another's range replaces it");

    // A stamp follows its track when other tracks come and go.
    require(commands.execute(cmd::DeleteTrack{0}).ok, "delete the first track");
    require(c.timeline().automationLanes.size() >= 1 && d.automationLinks.stamps.size() == 2, "the stamps are kept");
    const auto resolved = alien::automation_link::laneOf(d, d.automationLinks.stamps.back());
    require(resolved && resolved->track == 0, "the stamp on old track 1 now finds it at slot 0");
    cmd::EditLinkedAutomationClip again; again.clip = clipOf({point(0, 0.0f), point(800, 0.0f)}, 800, "Swell");
    require(commands.execute(again).ok && d.automationLinks.stamps.size() == 1, "a clip edit still finds the lanes of the tracks that remain and forgets the stamp of the deleted one");

    // Unlink forgets the stamps on a lane and leaves its points.
    const auto remaining = held(0);
    cmd::UnlinkAutomationStamps unlink; unlink.lane = lane0;
    require(commands.execute(unlink).changed && d.automationLinks.stamps.empty() && held(0) == remaining, "unlinking forgets the stamps and keeps the points");
    require(c.undo() && !d.automationLinks.stamps.empty(), "Undo links them again");

    // Saved with the project (format 133).
    const auto data = alien::toProjectData(d);
    require(data.automationLinks == d.automationLinks && data.valid(), "the links go into the saved project");

    // No script form: it takes a prepared clip.
    juce::String error;
    require(!cmd::parse("StampLinkedAutomation", juce::JSON::parse("{}"), error) && error.contains("prepared"), "a stamp has no script form");
    require(cmd::name(cmd::Command{stamp}) == "StampLinkedAutomation" && cmd::name(cmd::Command{edit}) == "EditLinkedAutomationClip"
            && cmd::name(cmd::Command{unlink}) == "UnlinkAutomationStamps", "the command names are stable");
    std::cout << "PASS: linked automation stamps" << std::endl;
}
