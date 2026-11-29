#pragma once
static void recordedTakeCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    auto audio = std::make_shared<alien::SessionAudioClip>();
    audio->sampleRate = 8000; audio->channels = 1; audio->frames = 32000;
    audio->left.assign(audio->frames, .2f); audio->buildWaveform();
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("record-command.wav");
    alien::recorded_take::Take first{0, file, audio, {true, 0, alien::timeline::ticksPerBar, 0}};
    auto second = first; second.track = 1;
    auto prepared = std::make_shared<alien::recorded_take::Prepared>(alien::recorded_take::Prepared{
        alien::recorded_take::capture(c.document()), {first, second}});
    const cmd::RecordAudioTakes record{prepared};
    const auto before = c.document();
    const auto history = historyOf(c);
    const auto bytes = c.availableAudioBytes();
    const std::vector<cmd::Command> edits{record, cmd::SetTrackVolume{2, .6}};
    const auto preview = commands.preview(edits);
    require(preview.ok && preview.changed && alien::sameContent(before, c.document())
        && historyOf(c) == history && c.availableAudioBytes() == bytes, "record Preview is pure");
    require(commands.batch(edits, "Record take").ok && alien::sameContent(preview.after, c.document())
        && c.timeline().takes.size() == 2 && engine->tracks[2].gain.load() == .6f,
        "multitrack record/mixer batch matches Preview");
    require(c.availableAudioBytes() == bytes - audio->decodedBytes(), "shared recording audio retained once");
    require(c.undo() && alien::sameContent(before, c.document()), "record batch undoes in one step");
    const auto redo = historyOf(c);
    require(!commands.batch({record, cmd::SetTrackVolume{2, 3.0}}, "Refused").ok
        && historyOf(c) == redo && alien::sameContent(before, c.document()), "late refusal preserves redo and takes");
    c.setExternalBusy(true);
    require(!commands.execute(record).ok && historyOf(c) == redo, "busy recording installation preserves redo");
    c.setExternalBusy(false);
    engine->recording.phase.store(alien::RecordControls::countIn);
    require(!commands.execute(record).ok && historyOf(c) == redo, "count-in refuses recording installation");
    engine->recording.phase.store(alien::RecordControls::idle);
    auto invalid = std::make_shared<alien::recorded_take::Prepared>(*prepared);
    invalid->takes[1].placement.length = -1;
    require(!commands.preview(cmd::RecordAudioTakes{invalid}).ok
        && !commands.execute(cmd::RecordAudioTakes{invalid}).ok && alien::sameContent(before, c.document())
        && historyOf(c) == redo, "invalid final take refuses every track atomically");
    auto stale = std::make_shared<alien::recorded_take::Prepared>(*prepared);
    ++stale->target.scope;
    require(!commands.execute(cmd::RecordAudioTakes{stale}).ok && historyOf(c) == redo, "another project refuses completed takes");
    require(!commands.execute(cmd::RecordAudioTakes{}).ok && historyOf(c) == redo, "missing prepared audio is refused");
    require(c.redo() && alien::sameContent(preview.after, c.document()), "record batch Redo survives refusals");
    require(commands.undo(), "undo recording before identity test");
    require(commands.execute(cmd::MoveTrack{0, 2}).ok, "reorder captured recording track");
    auto reordered = c.document();
    require(alien::recorded_take::apply(reordered, *prepared).isEmpty()
        && reordered.clip(2, 0).audio == audio && reordered.clip(0, 0).audio == audio,
        "completed recordings follow captured track identities after reorder");
    require(commands.execute(cmd::DeleteTrack{2}).ok && !commands.preview(record).ok,
        "deleted captured track refuses instead of targeting its replacement");
    // Loop-pass trimming retains the latest pass when earlier passes exceed capacity.
    auto loopDoc = before;
    auto loop = *prepared;
    loop.takes.resize(1);
    loop.takes[0].passes.assign(alien::timeline::maxTakes + 1, first.placement);
    loop.takes[0].passes.back().audioOffset = .5;
    loop.takes[0].activePass = 0;
    require(alien::recorded_take::apply(loopDoc, loop).isEmpty()
        && loopDoc.timeline.takes.size() == alien::timeline::maxTakes
        && loopDoc.timeline.regions.back().audioOffset == .5, "overflowing loop passes keep the latest active pass");
    const auto full = loopDoc;
    require(alien::recorded_take::apply(loopDoc, *prepared).isNotEmpty()
        && alien::sameContent(full, loopDoc), "full take list refuses atomically");
    juce::String error;
    require(!cmd::parse("RecordAudioTakes", cmd::arguments(record), error) && error.contains("prepared audio"),
        "decoded recording payload cannot be replayed from JSON");
}
