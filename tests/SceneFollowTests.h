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

    // 7.4 (format 102): dual A/B probabilistic scene follow actions.
    {
        const auto beforeDual = d;
        const cmd::SetSceneFollowAction dual{0, FollowAction::again, 2, FollowAction::next, 70};
        const auto preview = commands.preview(cmd::Command{dual});
        require(preview.ok && preview.changed && alien::sameContent(beforeDual, d), "dual SetSceneFollowAction preview changes nothing");
        const auto result = commands.execute(dual);
        require(result.ok && result.changed && alien::sameContent(preview.after, d) && c.undoLabel() == "Set scene follow action"
                && d.scenes[0].follow == alien::SceneFollow{FollowAction::again, 2, FollowAction::next, 70},
                "dual SetSceneFollowAction applies as one Undo step");
        require(c.undo() && alien::sameContent(beforeDual, d) && c.redo()
                && d.scenes[0].follow == alien::SceneFollow{FollowAction::again, 2, FollowAction::next, 70},
                "dual SetSceneFollowAction undoes and redoes cleanly");
        const auto text = cmd::describe(d, cmd::Command{dual});
        require(text.contains("70%") && text.contains("play this scene again") && text.contains("otherwise") && text.contains("next scene"),
                "dual SetSceneFollowAction describes its split");
        {
            const auto low = commands.execute(cmd::SetSceneFollowAction{0, FollowAction::next, 2, FollowAction::none, -1});
            const auto high = commands.execute(cmd::SetSceneFollowAction{0, FollowAction::next, 2, FollowAction::none, 101});
            require(!low.ok && low.error.contains("0 to 100 percent") && !high.ok && high.error.contains("0 to 100 percent"),
                    "chance outside 0..100 is refused");
        }
        {
            juce::String error;
            const auto parsed = cmd::parse(cmd::name(cmd::Command{dual}),
                juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{dual}))), error);
            const auto* back = parsed ? std::get_if<cmd::SetSceneFollowAction>(&*parsed) : nullptr;
            require(back && back->scene == 0 && back->action == FollowAction::again && back->bars == 2
                    && back->actionB == FollowAction::next && back->chanceA == 70,
                    "dual scene follow round-trips through its script form");
            const auto legacy = cmd::parse("SetSceneFollowAction",
                juce::JSON::parse("{\"scene\":0,\"action\":\"next\",\"bars\":2}"), error);
            const auto* single = legacy ? std::get_if<cmd::SetSceneFollowAction>(&*legacy) : nullptr;
            require(single && single->action == FollowAction::next && single->bars == 2
                    && single->actionB == FollowAction::none && single->chanceA == 100,
                    "a script without actionB or chance keeps a single action");
            require(!cmd::parse("SetSceneFollowAction",
                    juce::JSON::parse("{\"scene\":0,\"action\":\"next\",\"bars\":2,\"actionB\":\"sideways\",\"chance\":50}"), error)
                    && error.contains("actionB"),
                    "an unknown actionB is refused by the script parser");
        }
        // Dual follow actions move and duplicate with their scene.
        require(commands.execute(cmd::MoveScene{0, 1}).changed
                && d.scenes[1].follow == alien::SceneFollow{FollowAction::again, 2, FollowAction::next, 70}
                && d.scenes[0].follow.isDefault(),
                "moving a scene moves its dual follow action");
        require(commands.execute(cmd::DuplicateScene{1}).changed
                && d.scenes[2].follow == alien::SceneFollow{FollowAction::again, 2, FollowAction::next, 70},
                "duplicating a scene copies its dual follow action");
        require(c.undo() && c.undo(), "restore scene order after move and duplicate");

        // Saved in format 102; format 101 accepts single-action scene follows but rejects A/B scene follows.
        {
            const auto json = alien::serializeSessionProject(alien::toProjectData(d));
            alien::SessionProjectData loaded; juce::String error;
            require(json.contains("\"sceneFollows\"") && alien::parseSessionProject(json, loaded, error)
                    && loaded.sceneFollows[0] == alien::SceneFollow{FollowAction::again, 2, FollowAction::next, 70}
                    && loaded.sceneFollows[1].isDefault(),
                    "dual scene follow actions round-trip in format 102");
            auto oldDual = juce::JSON::parse(json);
            oldDual.getDynamicObject()->setProperty("version", 101);
            require(!alien::parseSessionProject(juce::JSON::toString(oldDual), loaded, error) && error.contains("format 102"),
                    "format 101 rejects dual A/B scene follow actions");

            for (const auto& mutate : std::initializer_list<std::function<void(juce::DynamicObject*)>>{
                     [](juce::DynamicObject* o) { o->setProperty("chance", 101); },
                     [](juce::DynamicObject* o) { o->removeProperty("chance"); },
                     [](juce::DynamicObject* o) { o->removeProperty("actionB"); },
                     [](juce::DynamicObject* o) { o->setProperty("actionB", "sideways"); }}) {
                auto bad = juce::JSON::parse(json);
                mutate(bad.getProperty("sceneFollows", {}).getArray()->getReference(0).getDynamicObject());
                require(!alien::parseSessionProject(juce::JSON::toString(bad), loaded, error),
                        "malformed dual scene follow entry is refused on load");
            }
        }
        {
            require(commands.execute(cmd::SetSceneFollowAction{0, FollowAction::next, 2}).ok, "single action scene follow");
            const auto singleJson = alien::serializeSessionProject(alien::toProjectData(d));
            auto v101Single = juce::JSON::parse(singleJson);
            v101Single.getDynamicObject()->setProperty("version", 101);
            alien::SessionProjectData loaded; juce::String error;
            require(alien::parseSessionProject(juce::JSON::toString(v101Single), loaded, error)
                    && loaded.sceneFollows[0] == alien::SceneFollow{FollowAction::next, 2},
                    "format 101 still opens single-action scene follow actions");
        }
    }

    // Live engine: Play this scene again, 0% taking actionB (stop), and chosen Play on advancing without relaunch.
    {
        std::array<float, 480> left{}, right{};
        const auto runBlocks = [&](int blocks, std::vector<double>& starts, int& lastAction) {
            std::uint64_t seen = engine->sceneStarts.load();
            for (int block = 0; block < blocks; ++block) {
                float* output[]{left.data(), right.data()};
                engine->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 480, {});
                if (engine->sceneStarts.load() != seen) { seen = engine->sceneStarts.load(); starts.push_back(engine->sceneStartBeat.load()); }
                if (const int r = c.runFollowActions(); r != follow::nothing) lastAction = r;
            }
        };
        const auto stopRun = [&] {
            engine->playing.store(false);
            float* output[]{left.data(), right.data()};
            engine->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 480, {});
            c.runFollowActions();
        };

        // 1. FollowAction::again relaunches scene 0 on consecutive bar boundaries.
        require(commands.execute(cmd::SetSceneFollowAction{0, FollowAction::again, 1}).ok, "set again on scene 0");
        c.launchScene(0);
        require(c.startTransportForLaunch(), "start transport for again check");
        std::vector<double> starts;
        int lastAction = follow::nothing;
        runBlocks(500, starts, lastAction);
        require(starts.size() == 3 && lastAction == 0
                && std::abs(starts[1] - starts[0] - 4.0) < 1e-6 && std::abs(starts[2] - starts[1] - 4.0) < 1e-6,
                "Play this scene again relaunches scene 0 on consecutive bar boundaries");
        stopRun();

        // 2. chanceA == 0 takes actionB (stop).
        require(commands.execute(cmd::SetSceneFollowAction{0, FollowAction::next, 1, FollowAction::stop, 0}).ok, "set 0% next / 100% stop");
        c.launchScene(0);
        require(c.startTransportForLaunch(), "start transport for 0% actionB check");
        starts.clear(); lastAction = follow::nothing;
        runBlocks(300, starts, lastAction);
        require(starts.size() == 2 && lastAction == follow::stopAll
                && std::abs(starts[1] - starts[0] - 4.0) < 1e-6 && c.followedScene() == -1,
                "0% chance takes actionB (stop) at the bar boundary");
        stopRun();

        // 3. Chosen FollowAction::none ("play on") keeps playing without relaunch and advances followStart.
        require(commands.execute(cmd::SetSceneFollowAction{0, FollowAction::next, 2, FollowAction::none, 0}).ok, "set 2-bar play on via 0%");
        c.launchScene(0);
        require(c.startTransportForLaunch(), "start transport for play on check");
        starts.clear(); lastAction = follow::nothing;
        runBlocks(450, starts, lastAction);   // 9.0 beats: crosses the 2-bar boundary at beat 8.0 (followStart advanced 0 -> 8 at beat 4.02)
        require(starts.size() == 1 && lastAction == follow::nothing && c.followedScene() == 0,
                "chosen Play on does not relaunch clips at bar 2 and keeps following scene 0");
        require(commands.execute(cmd::SetSceneFollowAction{0, FollowAction::stop, 2}).ok, "switch to 2-bar stop before beat 12 window");
        runBlocks(400, starts, lastAction);   // 8.0 more beats (to beat 17.0): window opens after beat 12.0 and stops on beat 16.0
        require(starts.size() == 2 && lastAction == follow::stopAll
                && std::abs(starts[1] - starts[0] - 16.0) < 1e-6 && c.followedScene() == -1,
                "after Play on advances followStart, a new follow action fires on the next follow boundary");
        stopRun();
    }
    std::cout << "PASS: scene follow actions" << std::endl;
}
