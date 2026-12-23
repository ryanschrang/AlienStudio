#pragma once
// PARITY-43: hit marker locks and scoring settings through the real controller: tempo edits, undo,
// the project file, the portable copy and command scripts.
static void scoringControllerTests() {
    namespace cmd = alien::command;
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStudioScoring", "", false);
    require(root.createDirectory().wasOk(), "temp directory");
    alien::ProjectController::recoveryDirectoryOverride() = root.getChildFile("Recovery");
    const auto video = root.getChildFile("cue.mp4");
    require(video.replaceWithText("not really a video: the project only carries the file"), "write a stand-in video");
    {
        ToneEngine engine; alien::ProjectController c(engine);
        cmd::CommandEngine commands(c);
        require(commands.execute(cmd::SetTempo{120}).ok, "start at 120");
        const cmd::AddSongMarker add{3840, "Cut", 0};
        require(commands.execute(add).ok, "add a marker at 2 s");
        const auto id = c.timeline().markers.front().id;
        require(commands.execute(cmd::SetSongMarkerLock{id, true}).changed, "lock it");
        require(!commands.execute(cmd::SetSongMarkerLock{id, true}).changed, "locking again changes nothing");
        require(!commands.execute(cmd::SetSongMarkerLock{id + 1000000, true}).ok, "a missing marker is refused");
        const auto tick = [&] { return c.timeline().findMarker(c.timeline().markers.front().id)->tick; };
        require(commands.execute(cmd::SetTempo{90}).changed && tick() == 2880, "the locked marker stays at 2 s");
        require(commands.execute(cmd::SetTempoChange{960, 180}).changed && tick() == 960 + 3840, "and through a tempo change");
        require(c.undo() && tick() == 2880, "undo puts the tick back");
        require(c.undo() && tick() == 3840, "undo to 120");

        alien::scoring::Settings settings;
        settings.rate = alien::timecode::Rate::fps2997Drop; settings.startFrame = 108000; settings.showTimecode = true;
        settings.videoPath = video.getFullPathName(); settings.videoStart = -1.5;
        const auto scored = commands.execute(cmd::SetScoringSettings{settings});
        require(scored.ok, ("set the scoring settings: " + scored.error).toRawUTF8());
        require(scored.changed, "new scoring settings are a change");
        require(c.document().scoring == settings, "the document holds the scoring settings");
        require(c.undo() && c.document().scoring.isDefault(), "one undo step");
        require(c.redo() && c.document().scoring == settings, "redo");
        auto bad = settings; bad.videoStart = std::numeric_limits<double>::infinity();
        require(!commands.execute(cmd::SetScoringSettings{bad}).ok, "a non-finite offset is refused");

        const auto data = alien::toProjectData(c.document());
        alien::SessionProjectData parsed; juce::String error;
        require(alien::parseSessionProject(alien::serializeSessionProject(data), parsed, error), "the project reads back");
        require(parsed.scoring == settings && parsed.timeline.markers.size() == 1
                && std::abs(parsed.timeline.markers[0].lockSeconds - 2.0) < 1e-9, "settings and lock survive the file");

        alien::SessionProjectData saved;
        const auto song = root.getChildFile("Portable").getChildFile("Song.alienstudio");
        require(song.getParentDirectory().createDirectory().wasOk(), "portable folder");
        require(alien::writeSessionProjectFile(song, data, true, saved, error), "write a portable project");
        require(!juce::File::isAbsolutePath(saved.scoring.videoPath)
                && alien::resolveProjectAudio(song, saved.scoring.videoPath).existsAsFile(), "the video travels with it");

        c.discardRecovery();
    }
    alien::ProjectController::recoveryDirectoryOverride() = juce::File{};
    root.deleteRecursively();
}
