#pragma once
// T2-05: a Session audio clip can loop (play over and over) instead of playing once: SetClipAudioLoop, one Undo step,
// saved with the clip in format 49. ToneEngineTests plays it.
static void clipAudioLoopChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    auto audio = std::make_shared<alien::SessionAudioClip>();
    audio->sampleRate = 48000; audio->channels = 1; audio->frames = 4800; audio->left.assign(4800, 0.25f); audio->buildWaveform();
    const auto path = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("clip-audio-loop-test.wav");
    require(cmd::installDecodedAudio(c, path, 0, 0, audio).ok, "an audio clip in the first cell");
    c.markAsNewBaseline();
    const auto& d = c.document();
    const auto before = d;
    require(!d.clip(0, 0).audioLoop, "an audio clip plays once by default");

    const cmd::SetClipAudioLoop loop{0, 0, true};
    const auto preview = commands.preview(cmd::Command{loop});
    require(preview.ok && preview.changed && alien::sameContent(before, d), "Preview changes nothing");
    const auto result = commands.execute(loop);
    require(result.ok && result.changed && alien::sameContent(preview.after, d) && c.undoLabel() == "Loop clip audio" && d.clip(0, 0).audioLoop
            && d.clip(0, 0).audio == audio, "SetClipAudioLoop loops the clip's audio as one Undo step, keeping the audio");
    require(!commands.execute(loop).changed, "looping it again changes nothing");
    require(cmd::describe(d, cmd::Command{loop}).contains("Loop the audio"), "it describes itself");
    {
        const auto refused = commands.execute(cmd::SetClipAudioLoop{1, 0, true});
        require(!refused.ok && refused.error.contains("Only an audio clip"), "a cell without audio cannot loop audio");
        require(!commands.execute(cmd::SetClipAudioLoop{99, 0, true}).ok, "a missing cell is refused");
    }

    // Saved with the clip (format 49), written only when it loops; a format 48 file cannot hold it.
    {
        const auto json = alien::serializeSessionProject(alien::toProjectData(d));
        alien::SessionProjectData loaded; juce::String error;
        require(json.contains("\"audioLoop\"") && alien::parseSessionProject(json, loaded, error) && loaded.clips[0][0].audioLoop, "the loop is saved with the clip");
        require(alien::fromProjectData(loaded).clip(0, 0).audioLoop, "and comes back into the document");
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 48);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && error.contains("format 49"), "a format 48 file cannot hold it");
        require(!alien::serializeSessionProject(alien::toProjectData(before)).contains("\"audioLoop\""), "a clip that plays once writes nothing");
    }

    require(c.undo() && !d.clip(0, 0).audioLoop && alien::sameContent(before, d), "Undo plays it once again");
    require(c.redo() && d.clip(0, 0).audioLoop, "Redo");
    juce::String error;
    const auto parsed = cmd::parse(cmd::name(cmd::Command{loop}), juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{loop}))), error);
    const auto* back = parsed ? std::get_if<cmd::SetClipAudioLoop>(&*parsed) : nullptr;
    require(back && back->track == 0 && back->scene == 0 && back->loop, "SetClipAudioLoop round-trips through its script form");
    std::cout << "PASS: looping Session audio clips" << std::endl;
}
