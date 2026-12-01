#pragma once
// Clip follow actions (T2-05): after playing N bars a Session clip launches another clip on its own track (or stops the
// track). SetClipFollowAction is one Undo step, belongs to the clip (moves with it), and is saved in format 50.
static void clipFollowChecks() {
    using alien::FollowAction;
    namespace follow = alien::follow;
    const std::vector<int> filled{0, 2, 5};
    require(follow::targetAmong(FollowAction::next, 2, filled, 0) == 5 && follow::targetAmong(FollowAction::next, 5, filled, 0) == 0,
            "next skips empty cells and wraps");
    require(follow::targetAmong(FollowAction::previous, 0, filled, 0) == 5 && follow::targetAmong(FollowAction::first, 5, filled, 0) == 0
            && follow::targetAmong(FollowAction::last, 0, filled, 0) == 5, "previous, first and last among the track's clips");
    require(follow::targetAmong(FollowAction::stop, 0, filled, 0) == follow::stopAll && follow::targetAmong(FollowAction::none, 0, filled, 0) == follow::nothing,
            "stop stops the track; none does nothing");
    for (std::uint32_t r = 0; r < 50; ++r) require(follow::targetAmong(FollowAction::other, 2, filled, r * 2654435761u) != 2, "another clip is never itself");
    require(follow::targetAmong(FollowAction::next, 3, {3}, 0) == 3 && follow::targetAmong(FollowAction::other, 3, {3}, 7) == 3, "a lone clip follows itself");

    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& d = c.document();
    require(d.sceneCount() >= 3 && d.trackCount() >= 2, "three scenes, two tracks");
    for (int s = 0; s < 3; ++s) require(commands.execute(cmd::CreateClip{0, s}).changed, "clips on track 1");
    require(commands.execute(cmd::CreateClip{1, 0}).changed, "a lone clip on track 2");
    c.markAsNewBaseline();
    const auto before = d;

    const cmd::SetClipFollowAction edit{0, 0, FollowAction::next, 2};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, d), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && alien::sameContent(preview.after, d) && c.undoLabel() == "Set clip follow action"
            && d.clipFollow(0, 0) == alien::SceneFollow{FollowAction::next, 2}, "the clip takes a follow action as one Undo step");
    require(c.undo() && d.clipFollow(0, 0).isDefault() && alien::sameContent(before, d) && c.redo(), "Undo and Redo");
    require(cmd::describe(d, cmd::Command{edit}).contains("next clip"), "it describes itself");
    {
        const auto empty = commands.execute(cmd::SetClipFollowAction{1, 2, FollowAction::next, 2});
        require(!empty.ok && empty.error.contains("empty"), "an empty cell has no follow action");
        require(!commands.execute(cmd::SetClipFollowAction{0, 1, FollowAction::next, 0}).ok, "zero bars is refused");
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
        const auto* back = parsed ? std::get_if<cmd::SetClipFollowAction>(&*parsed) : nullptr;
        require(back && back->track == 0 && back->scene == 0 && back->action == FollowAction::next && back->bars == 2, "script round trip");
    }
    // Saved (format 50); a format 49 file cannot hold it.
    {
        const auto json = alien::serializeSessionProject(alien::toProjectData(d));
        alien::SessionProjectData loaded; juce::String error;
        require(alien::parseSessionProject(json, loaded, error) && loaded.clips[0][0].follow == alien::SceneFollow{FollowAction::next, 2}
                && alien::fromProjectData(loaded).clipFollow(0, 0) == alien::SceneFollow{FollowAction::next, 2}, "the follow action is saved with the clip");
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 49);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && error.contains("format 50"), "a format 49 file cannot hold it");
    }

    // Live: track 1 plays scene 1's clip from beat 0; with bar launches the next clip is asked for once the bar at beat
    // 4 has passed, so it starts on beat 8. Then scene 2's clip (no follow action) plays on.
    engine->patternMode.store(1);
    const auto at = [&](int track0, int track1, double beat) {
        engine->activePianoRollClip[0].store(track0); engine->activePianoRollClip[1].store(track1);
        engine->sessionBeat.store(beat);
        return c.runClipFollowActions();
    };
    require(at(0, -1, 0.1) == 0 && at(0, -1, 3.9) == 0 && at(0, -1, 4.0) == 0, "nothing before the last bar has begun");
    require(at(0, -1, 4.2) == 1 && engine->requestedPianoRollClip[0].load() == 1, "then the next clip is asked for");
    require(at(0, -1, 6.0) == 0, "once");
    require(at(1, -1, 8.1) == 0 && at(1, -1, 40.0) == 0, "the clip it launched has no follow action, so it plays on");
    // Stop: scene 2's clip stops its track after one bar.
    require(commands.execute(cmd::SetClipFollowAction{0, 2, FollowAction::stop, 1}).changed, "a stopping clip");
    // One bar with bar launches: the whole bar is the last window, so the stop is asked for at once and lands on beat 44.
    require(at(2, -1, 41.0) == 1 && engine->requestedPianoRollClip[0].load() == -1 && at(2, -1, 43.0) == 0, "it stops the track after a bar");
    // A lone clip following itself plays on and asks for nothing.
    require(commands.execute(cmd::SetClipFollowAction{1, 0, FollowAction::next, 1}).changed, "the lone clip follows on");
    require(at(-1, 0, 48.0) == 0 && at(-1, 0, 48.5) == 0 && at(-1, 0, 60.5) == 0, "a lone clip just plays on");
    engine->sessionBeat.store(-1.0);
    require(c.runClipFollowActions() == 0, "nothing while the transport is stopped");
    std::cout << "PASS: clip follow actions" << std::endl;
}
