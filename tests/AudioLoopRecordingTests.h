#pragma once
// T2-05 live looping part 2: a track's audio input recorded into an empty Session cell for N bars, from the next launch
// boundary and after the device latency; the clip plays on as a loop at once, and is saved and put in the cell, looping,
// as one Undo step. Through the real engine, with a known input signal.
static void audioLoopRecordingChecks() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000.0);
    alien::ProjectController c(*engine);
    cmd::routeAudioLoopRecording(c);
    c.pushDocumentToEngine();
    engine->patternMode.store(1);
    engine->deviceInputLatencySamples.store(60); engine->deviceLatencySamples.store(40);   // 100 samples in all
    std::vector<alien::ProjectController::AudioLoopOutcome> outcomes;
    c.onAudioLoopFinished = [&](const alien::ProjectController::AudioLoopOutcome& o) { outcomes.push_back(o); };
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienAudioLoopTest", "", false);

    // The input: a value that says which sample it is.
    std::int64_t at = 0;
    const auto signal = [](std::int64_t n) { return static_cast<float>(n % 997 + 1) / 2000.0f; };
    std::vector<float> in(480), left(480), right(480);
    double energy = 0;
    const auto render = [&](int blocks) {
        energy = 0;
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < 480; ++i) in[static_cast<std::size_t>(i)] = signal(at + i);
            const float* inputs[]{in.data()};
            float* outputs[]{left.data(), right.data()};
            engine->audioDeviceIOCallbackWithContext(inputs, 1, outputs, 2, 480, {});
            for (const float x : left) energy += static_cast<double>(x) * x;
            at += 480;
            c.pollAudioLoop();
        }
    };

    // Refusals.
    require(!c.startAudioLoop(0, 0, 3, folder, 48000.0, 1).started, "only the offered lengths");
    require(!c.startAudioLoop(0, 0, 1, folder, 48000.0, 0).reason.isEmpty(), "a track whose input is not enabled is refused");
    require(!c.startAudioLoop(0, 0, 1, folder, 0.0, 1).started, "no audio device, no loop");
    require(cmd::CommandEngine(c).execute(cmd::CreateClip{1, 1}).changed, "a clip in another cell");
    require(c.startAudioLoop(1, 1, 1, folder, 48000.0, 1).reason.contains("empty"), "a cell with a clip is refused");
    c.markAsNewBaseline();
    const auto label = c.undoLabel();

    // One bar at 120 BPM: 96 000 samples, from the bar the transport starts on, written 100 samples late.
    const auto start = c.startAudioLoop(0, 0, 1, folder, 48000.0, 1);
    require(start.started && c.audioLoopActive() && engine->playing.load(), "a one-bar loop starts, and so does the transport");
    require(!c.startAudioLoop(0, 2, 1, folder, 48000.0, 1).started, "one loop at a time");
    render(10);
    require(c.audioLoopRecording(), "it records from the first bar");
    for (int guard = 0; guard < 400 && outcomes.empty(); ++guard) render(1);
    require(outcomes.size() == 1 && outcomes[0].recorded && outcomes[0].error.isEmpty() && !c.audioLoopActive(), "the loop finishes by itself");
    const auto clip = c.document().clip(0, 0);
    require(clip.audio != nullptr && clip.audioLoop && clip.audio->frames == 96000 && outcomes[0].file.existsAsFile(),
            "the cell holds a one-bar looping audio clip, saved as a WAV");
    require(clip.audio->left[0] == signal(100) && clip.audio->left[5000] == signal(5100) && clip.audio->left[95999] == signal(96099),
            "the loop is the input from the bar's start, moved by the device latency");
    require(c.undoLabel() == "Record audio loop", "the loop is one Undo step");
    render(20);
    require(energy > 1.0 && engine->activePianoRollClip[0].load() == 0, "the loop plays on in its cell");
    render(200);
    require(energy > 1.0 && engine->activePianoRollClip[0].load() == 0, "and on, past its end");
    require(c.undo() && !c.document().clip(0, 0).isAudioClip() && c.undoLabel() == label, "one Undo empties the cell again");

    // Stopping before the loop is full keeps nothing; so does cancelling.
    outcomes.clear();
    require(c.startAudioLoop(1, 0, 2, folder, 48000.0, 1).started, "a two-bar loop on track 2");
    render(100);
    engine->playing.store(false);
    render(2);
    require(outcomes.size() == 1 && outcomes[0].cancelled && !c.document().cellClip(1, 0) && !c.audioLoopActive(), "stopping before it is full keeps nothing");
    outcomes.clear();
    require(c.startAudioLoop(1, 0, 1, folder, 48000.0, 1).started, "another loop");
    c.cancelAudioLoop();
    require(outcomes.size() == 1 && outcomes[0].cancelled && !c.audioLoopActive(), "cancelling before the engine took it keeps nothing");
    outcomes.clear();
    require(c.startAudioLoop(1, 0, 1, folder, 48000.0, 1).started, "and another");
    render(5);
    c.cancelAudioLoop();
    render(2);
    require(outcomes.size() == 1 && outcomes[0].cancelled && !c.document().cellClip(1, 0), "cancelling while it records keeps nothing");
    engine->playing.store(false); render(1);
    folder.deleteRecursively();
    std::cout << "PASS: recording Session audio loops" << std::endl;
}

// T2-05 live looping part 3: one pass of the input added to a looping audio clip while it plays, from the next launch
// boundary and after the device latency, without restarting it; the result replaces the cell's audio as one Undo step.
static void audioLoopOverdubChecks() {
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000.0);
    alien::ProjectController c(*engine);
    cmd::routeAudioLoopRecording(c);
    c.pushDocumentToEngine();
    engine->patternMode.store(1);
    engine->deviceInputLatencySamples.store(60); engine->deviceLatencySamples.store(40);   // 100 samples in all
    std::vector<alien::ProjectController::AudioLoopOutcome> outcomes;
    c.onAudioLoopFinished = [&](const alien::ProjectController::AudioLoopOutcome& o) { outcomes.push_back(o); };
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienAudioOverdubTest", "", false);

    std::int64_t at = 0;
    const auto first = [](std::int64_t n) { return static_cast<float>(n % 997 + 1) / 2000.0f; };
    const auto layer = [](std::int64_t n) { return static_cast<float>(n % 101 + 1) / 4000.0f; };
    bool overdubbing = false;
    std::vector<float> in(480), left(480), right(480);
    const auto render = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < 480; ++i) in[static_cast<std::size_t>(i)] = overdubbing ? layer(at + i) : first(at + i);
            const float* inputs[]{in.data()};
            float* outputs[]{left.data(), right.data()};
            engine->audioDeviceIOCallbackWithContext(inputs, 1, outputs, 2, 480, {});
            at += 480;
            c.pollAudioLoop();
        }
    };
    const auto renderUntilOutcome = [&] { for (int guard = 0; guard < 800 && outcomes.empty(); ++guard) render(1); };

    require(c.audioOverdubRefusal(0, 0).isNotEmpty(), "an empty cell cannot be overdubbed");
    // A one-bar loop (96 000 samples), launched again as an ordinary cell so the engine plays it like any other.
    require(c.startAudioLoop(0, 0, 1, folder, 48000.0, 1).started, "a one-bar loop");
    renderUntilOutcome();
    require(outcomes.size() == 1 && outcomes[0].recorded && !outcomes[0].overdub, "the loop is recorded");
    outcomes.clear();
    c.launchCell(0, 0);
    render(220);
    const auto original = c.document().clip(0, 0).audio;
    require(original != nullptr && engine->playingSessionAudio(0) == original.get(), "the loop plays in its cell");

    // Refusals.
    require(cmd::CommandEngine(c).execute(cmd::CreateClip{1, 1}).changed, "a MIDI clip in another cell");
    require(c.audioOverdubRefusal(1, 1).contains("looping audio"), "a MIDI clip cannot be overdubbed");
    require(c.audioOverdubRefusal(0, 1).isNotEmpty(), "nor an empty cell");
    require(c.startAudioOverdub(0, 0, folder, 44100.0, 1).reason.contains("match"), "the device must run at the loop's rate");
    require(!c.startAudioOverdub(0, 0, folder, 48000.0, 0).started, "a track whose input is not enabled is refused");

    // On a beat boundary, so the overdub starts part-way into the loop.
    require(cmd::CommandEngine(c).execute(cmd::SetLaunchQuantization{4}).ok, "launch on the beat");
    const auto labelBefore = c.undoLabel();
    const auto startAt = at;
    const auto startFrame = static_cast<std::int64_t>(engine->sessionAudioPosition(0));
    overdubbing = true;
    require(c.startAudioOverdub(0, 0, folder, 48000.0, 1).started && c.audioOverdubActive(), "the overdub starts");
    require(!c.startAudioLoop(0, 2, 1, folder, 48000.0, 1).started && !c.startAudioOverdub(0, 0, folder, 48000.0, 1).started,
            "one loop recording at a time");
    render(60);
    require(engine->playingSessionAudio(0) != original.get() && engine->playingSessionAudio(0) != nullptr && c.document().clip(0, 0).audio == original,
            "on the beat the engine plays the copy it writes into; the cell is unchanged until the pass is done");
    renderUntilOutcome();
    overdubbing = false;
    require(outcomes.size() == 1 && outcomes[0].recorded && outcomes[0].overdub && outcomes[0].error.isEmpty() && outcomes[0].file.existsAsFile(),
            "the pass finishes by itself and is saved as a WAV");
    const auto now = c.document().clip(0, 0);
    require(now.audio != nullptr && now.audio != original && now.audioLoop && now.audio->frames == 96000, "the cell holds the overdubbed loop, still looping");
    require(c.undoLabel() == "Overdub audio loop", "the overdub is one Undo step");
    // The beat the overdub began on, and the frame of the loop each later input sample was heard against.
    const std::int64_t beat = 24000, boundary = (startAt + beat - 1) / beat * beat;
    const auto expectedLayer = [&](std::int64_t frame) {
        auto heard = startAt + ((frame - startFrame) % 96000 + 96000) % 96000;
        while (heard < boundary) heard += 96000;
        return layer(heard + 100);
    };
    for (const std::int64_t frame : {std::int64_t{0}, std::int64_t{5000}, std::int64_t{47999}, std::int64_t{95999}}) {
        const auto f = static_cast<std::size_t>(frame);
        require(std::abs(now.audio->left[f] - (original->left[f] + expectedLayer(frame))) < 1.0e-6f,
                "each frame holds the loop plus the input heard against it, moved by the device latency");
    }
    // It plays on: the same clip, carrying on from where it was rather than starting again.
    require(engine->playingSessionAudio(0) == now.audio.get(), "the engine plays the overdubbed loop");
    const auto position = engine->sessionAudioPosition(0);
    render(1);
    require(std::abs(engine->sessionAudioPosition(0) - std::fmod(position + 480.0, 96000.0)) < 0.5, "without a jump");
    render(250);
    require(engine->playingSessionAudio(0) == now.audio.get()
                && std::abs(engine->sessionAudioPosition(0) - std::fmod(position + 251.0 * 480.0, 96000.0)) < 0.5,
            "and on, past the next boundaries, never starting again");

    // Undo brings back the loop as it was; the cell plays it again from the next boundary.
    require(c.undo() && c.document().clip(0, 0).audio == original && c.undoLabel() == labelBefore, "one Undo removes the layer");
    render(60);
    require(engine->playingSessionAudio(0) == original.get(), "and the original loop plays again");

    // Cancelling part-way, or stopping the transport, keeps nothing and plays the original on.
    outcomes.clear();
    overdubbing = true;
    require(c.startAudioOverdub(0, 0, folder, 48000.0, 1).started, "another overdub");
    render(60);
    require(engine->playingSessionAudio(0) != original.get(), "it has begun");
    c.cancelAudioLoop();
    render(1);
    require(outcomes.size() == 1 && outcomes[0].cancelled && outcomes[0].overdub && c.document().clip(0, 0).audio == original
                && engine->playingSessionAudio(0) == original.get() && !c.audioLoopActive(),
            "cancelling puts the original back where the copy was playing");

    // Part 4: Overdub until stopped layers pass after pass; Stop overdubbing keeps them all as one Undo step.
    outcomes.clear();
    require(c.startAudioOverdub(0, 0, folder, 48000.0, 1, true).started && c.audioOverdubContinuous(), "an overdub until stopped");
    c.finishAudioOverdub();
    render(1);
    require(outcomes.size() == 1 && outcomes[0].cancelled && !c.audioLoopActive() && c.document().clip(0, 0).audio == original,
            "stopped before its first boundary it keeps nothing");
    outcomes.clear();
    const auto labelBeforeLayers = c.undoLabel();
    const auto layersAt = at;
    const auto layersFrame = static_cast<std::int64_t>(engine->sessionAudioPosition(0));
    require(c.startAudioOverdub(0, 0, folder, 48000.0, 1, true).started && c.audioOverdubContinuous() && !c.startAudioOverdub(0, 0, folder, 48000.0, 1).started,
            "it starts, one at a time");
    render(660);   // more than three passes of the one-bar loop
    require(outcomes.empty() && c.audioOverdubActive() && c.document().clip(0, 0).audio == original
                && engine->playingSessionAudio(0) != original.get(),
            "it carries on past the end of a pass, the cell unchanged until it is stopped");
    const auto finishAt = at;   // the engine sees the request at the start of the next block
    c.finishAudioOverdub();
    renderUntilOutcome();
    overdubbing = false;
    const std::int64_t layersBoundary = (layersAt + beat - 1) / beat * beat, written = finishAt - layersBoundary;
    require(outcomes.size() == 1 && outcomes[0].recorded && outcomes[0].overdub && outcomes[0].file.existsAsFile()
                && outcomes[0].passes == static_cast<int>((written + 95999) / 96000) && outcomes[0].passes >= 3,
            "Stop overdubbing keeps every pass, the last in part, counted");
    const auto layered = c.document().clip(0, 0);
    require(layered.audio != nullptr && layered.audio != original && layered.audioLoop && c.undoLabel() == "Overdub audio loop",
            "the layers replace the cell's audio as one Undo step, still looping");
    require(engine->playingSessionAudio(0) == layered.audio.get(), "and the layered loop plays on");
    // Each input sample heard, up to the moment Stop was chosen (the device latency later), added at the frame it was
    // heard against, pass after pass.
    std::vector<float> expected(original->left);
    const auto layersStart = static_cast<std::size_t>(((layersFrame + layersBoundary - layersAt) % 96000 + 96000) % 96000);
    for (std::int64_t k = 0; k < written; ++k)
        expected[(layersStart + static_cast<std::size_t>(k)) % 96000] += layer(layersBoundary + 100 + k);
    bool matches = true;
    for (std::size_t f = 0; f < 96000; ++f) matches = matches && std::abs(layered.audio->left[f] - expected[f]) < 1.0e-5f;
    require(matches, "every frame holds the loop plus each pass of input heard against it, and nothing after Stop");
    require(c.undo() && c.document().clip(0, 0).audio == original && c.undoLabel() == labelBeforeLayers, "one Undo removes every layer");
    render(60);
    require(engine->playingSessionAudio(0) == original.get(), "and the original loop plays again");
    // Cancelling after several passes still keeps nothing.
    outcomes.clear();
    overdubbing = true;
    require(c.startAudioOverdub(0, 0, folder, 48000.0, 1, true).started, "another overdub until stopped");
    render(450);
    c.cancelAudioLoop();
    render(1);
    require(outcomes.size() == 1 && outcomes[0].cancelled && c.document().clip(0, 0).audio == original && engine->playingSessionAudio(0) == original.get(),
            "cancelling it after two passes puts the original back");

    outcomes.clear();
    require(c.startAudioOverdub(0, 0, folder, 48000.0, 1).started, "and another");
    render(60);
    engine->playing.store(false);
    render(2);
    require(outcomes.size() == 1 && outcomes[0].cancelled && c.document().clip(0, 0).audio == original, "stopping keeps nothing");
    overdubbing = false;
    folder.deleteRecursively();
    std::cout << "PASS: overdubbing Session audio loops" << std::endl;
}
