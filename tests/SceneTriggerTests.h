#pragma once
// Scene tempo and time-signature triggers (7.4 part 3, format 95): a scene can start at its own tempo and bar length. The
// command is one Undo step, a copy of a scene keeps it, it is saved with the project, and the controller applies it when the
// scene really starts and puts the project's tempo and 4/4 back when the Session stops.
static void sceneTriggerChecks() {
    using alien::SceneTrigger;
    require(SceneTrigger{}.isDefault() && SceneTrigger{}.valid() && SceneTrigger{}.stepsPerBar() == 16, "the default changes nothing");
    require(SceneTrigger{90, 3, 4}.valid() && SceneTrigger{90, 3, 4}.stepsPerBar() == 12 && SceneTrigger{0, 6, 8}.stepsPerBar() == 12
            && SceneTrigger{0, 5, 8}.stepsPerBar() == 10 && SceneTrigger{0, 7, 4}.beatsPerBar() == 7.0, "bar lengths from a time signature");
    require(!SceneTrigger{20, 0, 4}.valid() && !SceneTrigger{301, 0, 4}.valid() && !SceneTrigger{0, 4, 3}.valid() && !SceneTrigger{0, 33, 4}.valid()
            && !SceneTrigger{0, 0, 8}.valid(), "out-of-range triggers are invalid");

    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    auto& d = const_cast<alien::ProjectDocument&>(c.document());
    require(d.sceneCount() >= 3, "three scenes");
    require(commands.execute(cmd::CreateClip{0, 0}).changed && commands.execute(cmd::CreateClip{0, 1}).changed, "clips on track 1");
    c.markAsNewBaseline();
    const auto before = d;

    const cmd::SetSceneTrigger edit{1, 90, 3, 4};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, d), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && alien::sameContent(preview.after, d) && c.undoLabel() == "Set scene tempo and meter"
            && d.scenes[1].trigger == SceneTrigger{90, 3, 4}, "the scene takes a trigger as one Undo step");
    require(c.undo() && d.scenes[1].trigger.isDefault() && alien::sameContent(before, d) && c.redo(), "Undo and Redo");
    require(cmd::describe(d, cmd::Command{edit}).contains("90 BPM") && cmd::describe(d, cmd::Command{edit}).contains("3/4"), "it describes itself");
    require(!commands.execute(cmd::SetSceneTrigger{1, 10, 0, 4}).ok && !commands.execute(cmd::SetSceneTrigger{1, 0, 4, 5}).ok
            && !commands.execute(cmd::SetSceneTrigger{99, 90, 0, 4}).ok, "bad tempos, meters and scenes are refused");
    {
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
        const auto* back = parsed ? std::get_if<cmd::SetSceneTrigger>(&*parsed) : nullptr;
        require(back && back->scene == 1 && back->tempo == 90 && back->numerator == 3 && back->denominator == 4, "script round trip");
    }
    require(commands.execute(cmd::DuplicateScene{1}).ok && d.scenes[2].trigger == SceneTrigger{90, 3, 4}, "a copy of a scene starts the same way");
    require(commands.undo().ok || c.undo(), "undo the copy");
    // Saved (format 95); a format 94 file cannot hold it.
    {
        const auto json = alien::serializeSessionProject(alien::toProjectData(d));
        alien::SessionProjectData loaded; juce::String error;
        require(alien::parseSessionProject(json, loaded, error) && loaded.sceneTriggers[1] == SceneTrigger{90, 3, 4} && loaded.sceneTriggers[0].isDefault()
                && alien::fromProjectData(loaded).scenes[1].trigger == SceneTrigger{90, 3, 4}, "the trigger is saved with the scene");
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 94);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error), "a format 94 file cannot hold it");
    }
    // Live: the trigger lands when the scene's start is reported, and goes when the Session stops.
    engine->patternMode.store(1);
    engine->sessionBeat.store(0.5);
    engine->bpm.store(d.bpm);
    c.launchScene(1);
    engine->sceneStarts.fetch_add(1);
    c.runFollowActions();
    require(engine->bpm.load() == 90.0 && engine->sessionBarSteps.load() == 12, "the scene's tempo and bar length are live once it starts");
    c.launchScene(0);
    engine->sceneStarts.fetch_add(1);
    c.runFollowActions();
    require(engine->bpm.load() == 90.0 && engine->sessionBarSteps.load() == 12, "a scene without a trigger keeps what is live");
    engine->sessionBeat.store(-1.0);
    c.runFollowActions();
    require(engine->bpm.load() == static_cast<double>(d.bpm) && engine->sessionBarSteps.load() == 16, "stopping puts the project's tempo and 4/4 back");
    std::cout << "PASS: scene tempo and time-signature triggers" << std::endl;
}
