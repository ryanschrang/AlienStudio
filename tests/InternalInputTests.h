#pragma once
// ROADMAP 7.2 slice 2: a track records internal audio (Resampling, a track before or after its FX, a bus) instead of a
// hardware input. Pure numbering, command validation, the project file, and a Session loop recorded from the master
// through the real engine, with the latency the tap adds taken off.
static void internalInputNumbering() {
    using namespace alien;
    require(!isInternalInput(0) && !isInternalInput(maxTrackInputs - 1) && isInternalInput(internalInputBase), "hardware numbers stay hardware");
    require(internalTapOf(3) == -1 && internalTapOf(internalInputBase + 1) == -1, "a hardware or odd number names no tap");
    require(internalTapOf(internalInput(InternalKind::master)) == resamplingTap, "the master is the Resampling tap");
    for (int t = 0; t < maxSessionTracks; ++t) {
        const auto pre = decodeInternalInput(internalInput(InternalKind::trackPreFx, t));
        const auto post = decodeInternalInput(internalInput(InternalKind::trackPostFx, t));
        require(pre && pre->kind == InternalKind::trackPreFx && pre->index == t, "a track's pre-FX tap decodes");
        require(post && post->kind == InternalKind::trackPostFx && post->index == t, "a track's post-FX tap decodes");
    }
    for (int b = 0; b < maxBuses; ++b) {
        const auto bus = decodeInternalInput(internalInput(InternalKind::bus, b));
        require(bus && bus->kind == InternalKind::bus && bus->index == b, "a bus tap decodes");
    }
    // Saved numbers, frozen whatever the compiled track limit is.
    require(internalInput(InternalKind::trackPreFx, 0) == internalInputForTap(1) && internalInput(InternalKind::trackPostFx, 0) == internalInputForTap(33)
                && internalInput(InternalKind::bus, 0) == internalInputForTap(65), "the taps keep the numbers saved projects use");
    static_assert(trackPreTap(32) == 73 && trackPostTap(32) == 74 && trackPreTap(33) == 75);
    require(!decodeInternalInput(internalInputForTap(internalTapCount)) && !decodeInternalInput(5), "past the last tap, or a hardware number, is nothing");
    require(validTrackInput(internalInput(InternalKind::master), true, maxTrackInputs), "internal audio is stereo");
    require(!validTrackInput(internalInput(InternalKind::master), false, maxTrackInputs), "never mono");
    require(!validTrackInput(internalInputBase + 1, true, maxTrackInputs), "an odd number is refused");
    require(validTrackInput(2, false, maxTrackInputs) && !validTrackInput(maxTrackInputs, false, maxTrackInputs), "hardware keeps its range");
    require(inputUsable(internalInput(InternalKind::master), true, 0), "internal audio needs no device input");
    require(!inputUsable(0, false, 0) && inputUsable(0, false, 1), "hardware needs an enabled channel");
}

static void internalInputCommandAndProject() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000.0);
    alien::ProjectController c(*engine);
    c.pushDocumentToEngine();
    const auto master = alien::internalInput(alien::InternalKind::master);
    require(cmd::CommandEngine(c).execute(cmd::SetTrackInput{0, master, true}).ok, "a track can record the master");
    require(c.document().tracks[0].settings.input == master && c.document().tracks[0].settings.stereoInput, "it is stored");
    const auto mono = cmd::CommandEngine(c).execute(cmd::SetTrackInput{0, master, false});
    require(!mono.ok && mono.error.contains("stereo"), "internal audio is never mono");
    require(!cmd::CommandEngine(c).execute(cmd::SetTrackInput{0, alien::internalInputBase + 1, true}).ok, "an odd number is refused");
    require(!cmd::CommandEngine(c).execute(cmd::SetTrackInput{0, alien::internalInputForTap(alien::internalTapCount), true}).ok, "so is a tap that does not exist");
    require(cmd::CommandEngine(c).execute(cmd::SetTrackInput{0, alien::internalInput(alien::InternalKind::bus, 2), true}).ok, "a bus tap is accepted");
    require(cmd::CommandEngine(c).execute(cmd::SetTrackInput{0, 0, false}).ok, "back to hardware");

    alien::SessionProjectData project = alien::toProjectData(c.document());
    project.trackSettings[1].input = alien::internalInput(alien::InternalKind::trackPostFx, 3);
    project.trackSettings[1].stereoInput = true;
    require(project.valid(), "a project that records internal audio is valid");
    const auto json = alien::serializeSessionProject(project);
    require(static_cast<int>(juce::JSON::parse(json).getProperty("version", 0)) >= 87, "written in format 87 or later");
    alien::SessionProjectData back; juce::String error;
    require(alien::parseSessionProject(json, back, error), error.toRawUTF8());
    require(back.trackSettings[1].input == project.trackSettings[1].input && back.trackSettings[1].stereoInput, "the internal input round-trips");
    {   // An older format never had one.
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 86);
        alien::SessionProjectData older;
        require(!alien::parseSessionProject(juce::JSON::toString(old), older, error) && error.isNotEmpty(), "format 86 cannot name an internal input");
    }
    project.trackSettings[1].stereoInput = false;
    require(!project.valid(), "a mono internal input is never valid");
}

// The master recorded back into a Session cell: a monitored hardware input on track 2 reaches the master, track 1 records
// the master, and the loop is the same signal moved by the device and tap latency.
static void internalInputResampling() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000.0);
    alien::ProjectController c(*engine);
    cmd::routeAudioLoopRecording(c);
    c.pushDocumentToEngine();
    engine->patternMode.store(1);
    engine->deviceInputLatencySamples.store(0); engine->deviceLatencySamples.store(0);
    const auto master = alien::internalInput(alien::InternalKind::master);
    require(cmd::CommandEngine(c).execute(cmd::SetTrackInput{1, 0, false}).ok, "track 2 listens to input 1");
    require(cmd::CommandEngine(c).execute(cmd::SetTrackMonitor{1, 1}).ok, "and monitors it always");
    require(cmd::CommandEngine(c).execute(cmd::SetTrackInput{0, master, true}).ok, "track 1 records the master");
    const auto expected = engine->sourceLatencySamples(master);
    require(expected >= alien::PluginRuntime::blockSize, "the tap adds its delay to the latency");
    require(engine->sourceLatencySamples(0) == 0, "a hardware input keeps the device latency");
    std::vector<alien::ProjectController::AudioLoopOutcome> outcomes;
    c.onAudioLoopFinished = [&](const alien::ProjectController::AudioLoopOutcome& o) { outcomes.push_back(o); };
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienResampleTest", "", false);
    std::int64_t at = 0;
    const auto signal = [](std::int64_t n) { return static_cast<float>(n % 997 + 1) / 2000.0f; };
    std::vector<float> in(480), left(480), right(480);
    const auto render = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < 480; ++i) in[static_cast<std::size_t>(i)] = signal(at + i);
            const float* inputs[]{in.data()};
            float* outputs[]{left.data(), right.data()};
            engine->audioDeviceIOCallbackWithContext(inputs, 1, outputs, 2, 480, {});
            at += 480;
            c.pollAudioLoop();
        }
    };
    const auto folderFile = folder;
    require(c.startAudioLoop(0, 0, 1, folderFile, 48000.0, 1).started, "an internal input needs no device input, and records");
    for (int guard = 0; guard < 400 && outcomes.empty(); ++guard) render(1);
    require(outcomes.size() == 1 && outcomes[0].recorded && outcomes[0].error.isEmpty(), "the loop finishes");
    const auto clip = c.document().clip(0, 0);
    require(clip.audio != nullptr && clip.audio->channels == 2 && clip.audio->frames == 96000, "a stereo one-bar loop");
    // (The loop starts playing as its last frame is taken, so that one frame may hear the loop's own first sample.)
    // The master is the monitored input times a constant (the fader and the pan law), so the loop is the signal times it.
    const float g = clip.audio->left[5000] / signal(5000);
    require(g > 0.05f && g < 4.0f, "the loop is the signal that went to the master");
    for (const std::size_t n : {std::size_t{0}, std::size_t{1}, std::size_t{777}, std::size_t{48000}, std::size_t{95998}})
        require(std::abs(clip.audio->left[n] - g * signal(static_cast<std::int64_t>(n))) < 1.0e-4f,
                "the loop lines up with the bar's start: the tap and its latency are taken off");
    folder.deleteRecursively();
}

static void internalInputChecks() {
    internalInputNumbering();
    internalInputCommandAndProject();
    internalInputResampling();
    std::cout << "PASS: recording internal audio (numbering, commands, format 87, resampling the master)" << std::endl;
}
