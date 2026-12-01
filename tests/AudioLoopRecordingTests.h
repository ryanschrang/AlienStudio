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
