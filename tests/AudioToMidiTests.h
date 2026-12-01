#pragma once
// Audio to MIDI, melody (CONV-01 part 1): a monophonic recording's pitch becomes MIDI notes; the command writes them
// as a MIDI clip in the next empty cell of the track, as one Undo step.
static std::shared_ptr<alien::SessionAudioClip> melodyClip(double rate, const std::vector<std::tuple<double, double, double>>& parts, double vibratoCents = 0.0) {
    // parts: (frequency, start seconds, length seconds); 0 Hz is silence.
    double total = 0.0;
    for (const auto& [f, start, length] : parts) total = std::max(total, start + length);
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = 1; clip->frames = static_cast<std::size_t>(total * rate); clip->left.assign(clip->frames, 0.0f);
    double phase = 0.0;
    for (std::size_t i = 0; i < clip->frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        for (const auto& [f, start, length] : parts)
            if (f > 0.0 && t >= start && t < start + length) {
                const double wobble = std::exp2(vibratoCents / 1200.0 * std::sin(2.0 * 3.141592653589793 * 5.5 * t));
                phase += 2.0 * 3.141592653589793 * f * wobble / rate;
                clip->left[i] = static_cast<float>(0.4 * std::sin(phase) + 0.15 * std::sin(2.0 * phase));
            }
    }
    clip->buildWaveform();
    return clip;
}

static void audioToMidiChecks() {
    namespace a2m = alien::audio_to_midi;
    // A4 for half a second, C5 for half a second, a quarter second of silence, then E4 with a gentle vibrato.
    const auto clip = melodyClip(48000.0, {{440.0, 0.0, 0.5}, {523.25, 0.5, 0.5}, {0.0, 1.0, 0.25}, {329.63, 1.25, 0.5}}, 25.0);
    const auto notes = a2m::detect(*clip);
    if (notes.size() != 3) std::cout << "notes found: " << notes.size() << std::endl;
    require(notes.size() == 3, "three notes are found");
    if (notes.size() == 3) {
        require(notes[0].pitch == 69 && notes[1].pitch == 72 && notes[2].pitch == 64, "A4, C5 and E4");
        require(std::abs(notes[0].start - 0.0) < 0.06 && std::abs(notes[1].start - 0.5) < 0.06 && std::abs(notes[2].start - 1.25) < 0.06,
                "each starts where it was played (within 60 ms)");
        require(std::abs(notes[0].length - 0.5) < 0.1 && std::abs(notes[2].length - 0.5) < 0.1, "and lasts about as long");
    }
    require(a2m::detect(*melodyClip(44100.0, {{110.0, 0.0, 1.0}})).size() == 1 && a2m::detect(*melodyClip(44100.0, {{110.0, 0.0, 1.0}}))[0].pitch == 45,
            "a low A2 at 44.1 kHz");
    require(a2m::detect(*melodyClip(48000.0, {{0.0, 0.0, 1.0}})).empty(), "silence has no melody");
    {   // At 120 BPM a second is 8 steps; the clip is the whole bars it needs.
        bool truncated = true;
        const auto pattern = a2m::toPattern({{0.0, 0.5, 69, 0.8f}, {1.25, 0.5, 64, 0.6f}}, 120.0, truncated);
        require(!truncated && pattern.loopSteps == 16 && pattern.count == 2 && pattern.notes[0].startStep == 0.0 && pattern.notes[0].lengthSteps == 4.0
                && pattern.notes[1].startStep == 10.0, "notes land on steps at the project tempo, in a one-bar clip");
        const auto longOne = a2m::toPattern({{0.0, 0.5, 69, 0.8f}, {40.0, 0.5, 64, 0.8f}}, 120.0, truncated);
        require(truncated && longOne.loopSteps == 256 && longOne.count == 1, "past 16 bars notes are left out, and it says so");
    }

    // The command: the melody of the audio clip in track 1, scene 1 goes to the next empty cell.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto path = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("audio-to-midi-test.wav");
    require(cmd::installDecodedAudio(c, path, 0, 0, clip).ok, "an audio clip");
    require(commands.execute(cmd::CreateClip{0, 1}).changed, "the cell below is taken");
    c.markAsNewBaseline();
    const auto made = cmd::audioToMidi(c, 0, 0);
    const auto& d = c.document();
    require(made.result.ok && made.result.changed && made.scene == 2 && made.notes == 3 && c.undoLabel() == "Audio to MIDI", "the melody goes to the next empty cell, as one Undo step");
    require(d.clip(0, 2).notes().count == 3 && d.clip(0, 2).notes().loopSteps == 16 && d.clip(0, 0).audio == clip, "a one-bar MIDI clip; the audio stays");
    require(c.undo() && !d.cellClip(0, 2), "one Undo removes it");
    require(!cmd::audioToMidi(c, 0, 1).result.ok, "a MIDI clip has no audio to read");
    std::cout << "PASS: audio to MIDI (melody)" << std::endl;
}
