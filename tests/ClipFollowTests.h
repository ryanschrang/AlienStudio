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
    // 7.4: A/B actions. The rules first: 100 percent keeps A, 0 takes B, and the draw splits the rest.
    {
        using alien::SceneFollow;
        SceneFollow f{FollowAction::again, 2, FollowAction::next, 70};
        require(f.valid() && f.hasDual() && f.follows() && !SceneFollow{}.hasDual() && !SceneFollow{FollowAction::next, 2}.hasDual(), "dual follow rules");
        require(!SceneFollow{FollowAction::next, 2, FollowAction::none, 101}.valid() && !SceneFollow{FollowAction::next, 2, FollowAction::none, -1}.valid(), "the chance is 0 to 100");
        int a = 0;
        for (std::uint32_t r = 0; r < 1000; ++r) a += alien::follow::pick(f, r) == FollowAction::again ? 1 : 0;
        require(a == 700, "70 percent of a spread of draws takes the first action");
        f.chanceA = 100; require(alien::follow::pick(f, 99) == FollowAction::again, "100 percent always takes the first");
        f.chanceA = 0; require(alien::follow::pick(f, 0) == FollowAction::next, "0 percent always takes the second");
        require(alien::follow::targetAmong(FollowAction::again, 1, {0, 1, 2}, 5) == 1 && alien::follow::target(FollowAction::again, 1, 3, 5) == 1, "again targets the same scene");
    }
    // The command, its description, its refusals and its script round trip.
    {
        const cmd::SetClipFollowAction dual{0, 1, FollowAction::again, 2, FollowAction::next, 70};
        const auto preview = commands.preview(cmd::Command{dual});
        require(preview.ok && preview.changed, "a dual follow action previews");
        require(cmd::describe(d, cmd::Command{dual}).contains("70%") && cmd::describe(d, cmd::Command{dual}).contains("next clip"), "it describes the split");
        require(!commands.execute(cmd::SetClipFollowAction{0, 1, FollowAction::next, 2, FollowAction::none, 120}).ok, "a chance over 100 is refused");
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(cmd::Command{dual}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{dual}))), error);
        const auto* back = parsed ? std::get_if<cmd::SetClipFollowAction>(&*parsed) : nullptr;
        require(back && back->action == FollowAction::again && back->actionB == FollowAction::next && back->chanceA == 70, "the split survives a script round trip");
        const auto base = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
        const auto* single = base ? std::get_if<cmd::SetClipFollowAction>(&*base) : nullptr;
        require(single && single->actionB == FollowAction::none && single->chanceA == 100, "a script without the split still means one action");
        // Saved (format 94); a format 93 file cannot hold it.
        require(commands.execute(dual).ok && d.clipFollow(0, 1) == alien::SceneFollow{FollowAction::again, 2, FollowAction::next, 70}, "the split is applied");
        const auto json = alien::serializeSessionProject(alien::toProjectData(d));
        alien::SessionProjectData loaded;
        require(alien::parseSessionProject(json, loaded, error) && loaded.clips[1][0].follow == alien::SceneFollow{FollowAction::again, 2, FollowAction::next, 70}, ("the split is saved with the clip: " + error).toRawUTF8());
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 93);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && error.contains("format 94"), "a format 93 file cannot hold it");
        require(commands.execute(cmd::SetClipFollowAction{0, 1, FollowAction::none, 4}).ok && d.clipFollow(0, 1).isDefault(), "it can be cleared");
    }
    // Live: "again" with no split asks for the same clip once every two bars; a 0 percent first action takes the second (stop).
    {
        require(commands.execute(cmd::SetClipFollowAction{0, 1, FollowAction::again, 2}).ok, "a clip that asks for itself again");
        int asks = 0;
        for (double beat = 100.0; beat < 140.0; beat += 0.25) {
            engine->requestedPianoRollClip[0].store(-2);
            const int asked = at(1, -1, beat);
            asks += asked;
            if (asked == 1) require(engine->requestedPianoRollClip[0].load() == 1, "it is the same clip that is asked for");
        }
        require(asks >= 3, "the loop is asked for again at each follow point");
        require(commands.execute(cmd::SetClipFollowAction{0, 2, FollowAction::next, 1, FollowAction::stop, 0}).ok, "second action only");
        engine->requestedPianoRollClip[0].store(-2);
        require(at(2, -1, 201.0) == 1 && engine->requestedPianoRollClip[0].load() == -1, "0 percent takes the second action, which stops the track");
        require(commands.execute(cmd::SetClipFollowAction{0, 2, FollowAction::none, 1, FollowAction::stop, 100}).ok, "play on is the first action");
        engine->requestedPianoRollClip[0].store(-2);
        require(at(-1, -1, 300.0) == 0 && at(2, -1, 301.0) == 0 && engine->requestedPianoRollClip[0].load() == -2, "a chosen none plays on and asks for nothing");
    }
    engine->sessionBeat.store(-1.0);
    require(c.runClipFollowActions() == 0, "nothing while the transport is stopped");
    std::cout << "PASS: clip follow actions" << std::endl;
}
