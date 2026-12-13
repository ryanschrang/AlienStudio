#pragma once
// Session clip launch settings (ROADMAP 7.4): a clip's own launch quantization, launch mode (trigger, gate, toggle, repeat)
// and legato flag. SetClipLaunch is one Undo step, belongs to the clip, and is saved in format 93. The engine side
// (quantization and legato) is checked in PianoRollSequenceTests; this checks the rules, the command, the file and the pads.
static void clipLaunchChecks() {
    using alien::ClipLaunch;
    using alien::LaunchMode;
    require(ClipLaunch{}.isDefault() && ClipLaunch{}.valid() && ClipLaunch{}.steps(16) == 16 && ClipLaunch{0, LaunchMode::trigger, false}.steps(16) == 0,
            "a clip follows the project's quantization unless it names its own");
    for (const int steps : alien::launchQuantizationChoices) require(ClipLaunch::validQuantization(steps), "every menu choice is valid");
    for (const int steps : {-2, 3, 5, 12, 17, 20, 144, 256}) require(!ClipLaunch::validQuantization(steps), "anything between the choices is refused");
    for (const auto mode : alien::launchModes) require(alien::launchModeNamed(alien::launchModeName(mode)) == mode, "mode names round trip");
    require(!alien::launchModeNamed("hold").has_value(), "an unknown mode has no name");

    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& d = c.document();
    for (int s = 0; s < 3; ++s) require(commands.execute(cmd::CreateClip{0, s}).changed, "clips on track 1");
    c.markAsNewBaseline();
    const auto before = d;

    const cmd::SetClipLaunch edit{0, 0, 32, LaunchMode::gate, true};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, d), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && alien::sameContent(preview.after, d) && c.undoLabel() == "Set clip launch"
            && d.clipLaunch(0, 0) == ClipLaunch{32, LaunchMode::gate, true}, "the clip takes launch settings as one Undo step");
    require(c.undo() && d.clipLaunch(0, 0).isDefault() && alien::sameContent(before, d) && c.redo(), "Undo and Redo");
    require(cmd::describe(d, cmd::Command{edit}).contains("2 bars") && cmd::describe(d, cmd::Command{edit}).contains("gate"), "it describes itself");
    {
        require(!commands.execute(cmd::SetClipLaunch{1, 2, 16, LaunchMode::trigger, false}).ok, "an empty cell has no launch settings");
        const auto bad = commands.execute(cmd::SetClipLaunch{0, 1, 3, LaunchMode::trigger, false});
        require(!bad.ok && bad.error.contains("1 to 8 bars"), "a quantization between the choices is refused");
        juce::String error;
        const auto parsed = cmd::parse(cmd::name(cmd::Command{edit}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{edit}))), error);
        const auto* back = parsed ? std::get_if<cmd::SetClipLaunch>(&*parsed) : nullptr;
        require(back && back->track == 0 && back->scene == 0 && back->quantization == 32 && back->mode == LaunchMode::gate && back->legato, "script round trip");
    }
    // The setting belongs to the clip: a copy keeps it, and two clips can differ.
    require(commands.execute(cmd::SetClipLaunch{0, 1, 0, LaunchMode::toggle, false}).changed && d.clipLaunch(0, 0) != d.clipLaunch(0, 1), "clips differ");
    // Saved (format 93); a format 92 file cannot hold it.
    {
        const auto json = alien::serializeSessionProject(alien::toProjectData(d));
        alien::SessionProjectData loaded; juce::String error;
        require(alien::parseSessionProject(json, loaded, error) && loaded.clips[0][0].launch == ClipLaunch{32, LaunchMode::gate, true}
                && alien::fromProjectData(loaded).clipLaunch(0, 1) == ClipLaunch{0, LaunchMode::toggle, false}
                && alien::fromProjectData(loaded).clipLaunch(0, 2).isDefault(), "the launch settings are saved with the clip");
        require(json.contains("\"launch\"") && !alien::serializeSessionProject(alien::toProjectData(before)).contains("\"launch\""),
                "a project with no launch settings writes none");
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 92);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && error.contains("format 93"), "a format 92 file cannot hold them");
    }

    // The pads. Each mode's press and release, with the engine's request as the sign of what was asked for.
    engine->patternMode.store(1);
    const auto requested = [&] { return engine->requestedPianoRollClip[0].load(); };
    require(commands.execute(cmd::SetClipLaunch{0, 0, ClipLaunch::projectDefault, LaunchMode::gate, false}).ok, "scene 1 is a gate clip");
    c.pressClip(0, 0);
    require(requested() == 0, "a gate pad launches on the press");
    c.releaseClip(0, 0);
    require(requested() == -1, "and stops the track on the release");
    c.pressClip(0, 0);
    c.pressClip(0, 2);   // a trigger pad: another clip takes the track over
    c.releaseClip(0, 0);
    require(requested() == 2, "letting go of a gate pad does not stop a clip launched since");
    c.releaseClip(0, 0);

    require(commands.execute(cmd::SetClipLaunch{0, 1, ClipLaunch::projectDefault, LaunchMode::toggle, false}).ok, "scene 2 is a toggle clip");
    c.pressClip(0, 1);
    require(requested() == 1, "a toggle pad launches the clip");
    c.releaseClip(0, 1);
    require(requested() == 1, "a release does nothing to it");
    c.pressClip(0, 1);
    require(requested() == -1, "a second press stops the track");
    c.pressClip(0, 1);
    require(requested() == 1, "and a third launches it again");

    // Repeat: held at a 1/4 note, the clip is asked for again once per beat, and a release stops that.
    require(commands.execute(cmd::SetClipLaunch{0, 2, 4, LaunchMode::repeat, false}).ok, "scene 3 is a repeating clip");
    engine->sessionBeat.store(2.2);
    c.pressClip(0, 2);
    require(requested() == 2, "a repeat pad launches on the press");
    engine->requestedPianoRollClip[0].store(-1);
    engine->sessionBeat.store(2.8);
    require(c.runRepeatingClips() == 0 && requested() == -1, "nothing again inside the same beat");
    engine->sessionBeat.store(3.1);
    require(c.runRepeatingClips() == 1 && requested() == 2, "the next beat asks for the clip again");
    engine->requestedPianoRollClip[0].store(-1);
    c.releaseClip(0, 2);
    engine->sessionBeat.store(4.2);
    require(c.runRepeatingClips() == 0 && requested() == -1, "a released pad stops repeating");
    // A trigger pad is a plain launch, and the project's own quantization is still what a default clip uses.
    require(commands.execute(cmd::SetClipLaunch{0, 2, ClipLaunch::projectDefault, LaunchMode::trigger, false}).ok, "back to a trigger clip");
    c.pressClip(0, 2); c.releaseClip(0, 2);
    require(requested() == 2 && c.runRepeatingClips() == 0, "a trigger pad launches once and has no hold");
    std::cout << "PASS: Session clip launch settings" << std::endl;
}
