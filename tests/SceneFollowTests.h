#pragma once
// Scene follow actions (T2-05): the rules, SetSceneFollowAction as one Undo step saved in format 47, and the
// controller launching the follow scene through the real engine exactly on the bar.
static void sceneFollowChecks() {
    using alien::FollowAction;
    namespace follow = alien::follow;
    // The rules.
    require(follow::target(FollowAction::next, 2, 3, 0) == 0 && follow::target(FollowAction::previous, 0, 3, 0) == 2,
            "next and previous wrap around");
    require(follow::target(FollowAction::first, 2, 3, 0) == 0 && follow::target(FollowAction::last, 0, 3, 0) == 2, "first and last");
    require(follow::target(FollowAction::stop, 1, 3, 0) == follow::stopAll && follow::target(FollowAction::none, 1, 3, 0) == follow::nothing,
            "stop stops every clip; none does nothing");
    {
        std::array<int, 4> seen{};
        for (std::uint32_t r = 0; r < 300; ++r) ++seen[static_cast<std::size_t>(follow::target(FollowAction::other, 1, 4, r * 2654435761u))];
        require(seen[1] == 0 && seen[0] > 50 && seen[2] > 50 && seen[3] > 50, "any other scene is never the scene itself, and reaches each of the others");
        require(follow::target(FollowAction::other, 0, 1, 7) == follow::nothing, "with one scene there is no other");
    }
    require(!follow::due(8.0, 12.0, 2, 16) && follow::due(8.0, 12.01, 2, 16),
            "two bars from beat 8 with bar launches: asked for once the bar at beat 12 has passed, not on it");
    require(!follow::due(0.0, 3.0, 1, 4) && follow::due(0.0, 3.01, 1, 4), "one bar with beat launches: asked for after beat 3");
    require(follow::due(0.0, 40.0, 4, 16), "a missed window still asks, late");
    require(alien::followActionNamed("other") == FollowAction::other && !alien::followActionNamed("sideways"), "script names");

    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& d = c.document();
    while (d.sceneCount() < 3) require(commands.execute(cmd::CreateScene{}).changed, "three scenes");
    c.markAsNewBaseline();
    const auto before = d;

    const cmd::SetSceneFollowAction edit{0, FollowAction::next, 2};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, d), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && result.changed && alien::sameContent(preview.after, d) && c.undoLabel() == "Set scene follow action",
            "SetSceneFollowAction does what Preview said, as one Undo step");
    require(d.scenes[0].follow == alien::SceneFollow{FollowAction::next, 2}, "the scene holds it");
    require(!commands.execute(edit).changed, "the same again changes nothing");
    require(c.undo() && d.scenes[0].follow.isDefault() && c.redo() && d.scenes[0].follow.action == FollowAction::next, "Undo and Redo");
    const auto refused = commands.execute(cmd::SetSceneFollowAction{0, FollowAction::next, 0});
    require(!refused.ok && refused.error.contains("1 to 64 bars"), "zero bars is refused");
    require(!commands.execute(cmd::SetSceneFollowAction{9, FollowAction::next, 2}).ok, "a missing scene is refused");
    require(cmd::describe(d, cmd::Command{edit}).contains("After 2 bars") && cmd::describe(d, cmd::Command{edit}).contains("next scene"), "it describes itself");
    {
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
        const auto* back = parsed ? std::get_if<cmd::SetSceneFollowAction>(&*parsed) : nullptr;
        require(back && back->scene == 0 && back->action == FollowAction::next && back->bars == 2, "it round-trips through its script form");
        require(!cmd::parse("SetSceneFollowAction", juce::JSON::parse("{\"scene\":0,\"action\":\"sideways\",\"bars\":2}"), error) && error.contains("action"),
                "an unknown action is refused by the script parser");
    }
    // A follow action moves and duplicates with its scene.
    require(commands.execute(cmd::MoveScene{0, 1}).changed && d.scenes[1].follow.action == FollowAction::next && d.scenes[0].follow.isDefault(),
            "moving a scene moves its follow action");
    require(commands.execute(cmd::DuplicateScene{1}).changed && d.scenes[2].follow.action == FollowAction::next, "a duplicate follows on the same way");
    require(c.undo() && c.undo(), "back to one scene with a follow action");

    // Saved and read back (format 47); older files cannot hold one; a project without any writes nothing.
    {
        const auto data = alien::toProjectData(d);
        const auto json = alien::serializeSessionProject(data);
        alien::SessionProjectData loaded; juce::String error;
        require(json.contains("\"sceneFollows\"") && alien::parseSessionProject(json, loaded, error)
                && loaded.sceneFollows[0] == alien::SceneFollow{FollowAction::next, 2} && loaded.sceneFollows[1].isDefault(), "follow actions are saved");
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 46);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && error.contains("follow"), "a format 46 file cannot hold them");
        auto bad = juce::JSON::parse(json);
        bad.getProperty("sceneFollows", {}).getArray()->getReference(0).getDynamicObject()->setProperty("bars", 99);
        require(!alien::parseSessionProject(juce::JSON::toString(bad), loaded, error), "too many bars is refused on load");
        require(!alien::serializeSessionProject(alien::toProjectData(before)).contains("sceneFollows"), "a project without follow actions writes none");
    }

    // Through the real engine: scene 0 follows on to scene 1 after two bars, with bar launches. The follow scene is
    // asked for in the last bar, and starts exactly 8 beats after scene 0 did.
    {
        engine->prepare(48000.0);
        engine->patternMode.store(1);   // Session
        c.launchScene(0);
        require(c.startTransportForLaunch(), "launching starts the Session transport");
        std::array<float, 480> left{}, right{};
        std::vector<double> starts;
        std::uint64_t seen = engine->sceneStarts.load();
        int launched = follow::nothing;
        // 12 seconds (six bars at 120 BPM); 480-sample blocks end exactly on each beat, the hardest case for the window.
        for (int block = 0; block < 1200; ++block) {
            float* output[]{left.data(), right.data()};
            engine->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 480, {});
            if (engine->sceneStarts.load() != seen) { seen = engine->sceneStarts.load(); starts.push_back(engine->sceneStartBeat.load()); }
            if (const int r = c.runFollowActions(); r != follow::nothing) launched = r;
        }
        require(starts.size() == 2 && launched == 1, "scene 0 launched scene 1 by itself, once");
        require(std::abs(starts[1] - starts[0] - 8.0) < 1e-6, "exactly two bars after scene 0 started");
        require(c.followedScene() == 1, "and scene 1 is followed now");
        for (int block = 0; block < 600; ++block) {
            float* output[]{left.data(), right.data()};
            engine->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 480, {});
            require(c.runFollowActions() == follow::nothing, "scene 1 has no follow action, so it keeps playing");
        }
        engine->playing.store(false);
        float* output[]{left.data(), right.data()};
        engine->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 480, {});
        c.runFollowActions();
        require(c.followedScene() == -1, "stopping the transport stops following");
    }
    std::cout << "PASS: scene follow actions" << std::endl;
}
