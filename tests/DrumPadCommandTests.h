#pragma once
// ClearDrumPad, SetDrumPadSlice, LoadDrumSample, SliceDrumPad and SliceClipToDrumPads: a track's 16 drum pads. The Drums page reaches
// clear directly; asynchronous/range methods use routeDrumPadEdits for command submission.
static void drumPadCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();
    const auto before = c.document();
    const auto kit = [&]() -> const alien::SessionTrack& { return d.tracks[0]; };
    auto audio = std::make_shared<alien::SessionAudioClip>();
    audio->sampleRate = 8000; audio->channels = 2; audio->frames = 83;
    for (int i = 0; i < 83; ++i) { audio->left.push_back((i + 1) / 100.f); audio->right.push_back(-(i + 1) / 100.f); }
    audio->buildWaveform();
    const juce::String path = "C:/kit/source.wav";

    // A decoded sample on a pad: the track plays its drum kit, and the audio is charged once.
    const auto bytes = c.availableAudioBytes();
    const cmd::LoadDrumSample loadSample{0, 0, path, audio};
    const auto preview = commands.preview(cmd::Command{loadSample});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()) && c.availableAudioBytes() == bytes, "LoadDrumSample Preview changes no live state");
    const auto loaded = commands.execute(loadSample);
    require(loaded.ok && loaded.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Load drum sample", "LoadDrumSample does what Preview said");
    require(kit().drumAssets[0] == audio && kit().drumPaths[0] == path && kit().drumSlices[0].whole() && kit().settings.instrument == 1
            && engine->drumKits[0].samples[0].load() == audio.get() && c.availableAudioBytes() == bytes - audio->decodedBytes(), "the pad, the engine and the storage count have the sample");
    require(!commands.execute(cmd::LoadDrumSample{0, 1, path, nullptr}).ok && !commands.execute(cmd::LoadDrumSample{0, 128, path, audio}).ok && !commands.execute(cmd::LoadDrumSample{99, 0, path, audio}).ok,
            "no audio, no such pad and no such track are refused");
    const auto withSample = c.document();

    // A range of the sample: a view of the same audio, which costs no storage.
    const cmd::SetDrumPadSlice part{0, 0, 10, 40};
    const auto partPreview = commands.preview(cmd::Command{part});
    require(partPreview.ok && partPreview.changed && kit().drumSlices[0].whole(), "SetDrumPadSlice Preview changes no live state");
    const auto sliced = commands.execute(part);
    require(sliced.ok && sliced.changed && c.undoLabel() == "Edit drum slice" && kit().drumSlices[0] == alien::DrumSlice{10, 40} && partPreview.after.tracks[0].drumSlices[0] == kit().drumSlices[0],
            "SetDrumPadSlice does what Preview said");
    require(kit().drumAssets[0]->sliceSource == audio && kit().drumAssets[0]->frames == 30 && kit().drumAssets[0]->decodedBytes() == 0
            && engine->drumKits[0].samples[0].load() == kit().drumAssets[0].get() && c.availableAudioBytes() == bytes - audio->decodedBytes(), "the pad plays a view of the sample, which the engine has");
    const auto same = commands.execute(part);
    require(same.ok && !same.changed, "the same range again is a no-op");
    require(commands.execute(cmd::SetDrumPadSlice{0, 0, 0, 83}).changed && kit().drumSlices[0].whole() && kit().drumAssets[0] == audio, "the whole sample is one state, however it is written");
    require(c.undo() && kit().drumSlices[0] == alien::DrumSlice{10, 40} && c.undo() && alien::sameContent(withSample, c.document()), "each range is one Undo step");
    for (const cmd::Command bad : {cmd::Command{cmd::SetDrumPadSlice{0, 0, 40, 10}}, cmd::Command{cmd::SetDrumPadSlice{0, 0, 0, 84}}, cmd::Command{cmd::SetDrumPadSlice{0, 0, -1, 5}},
                                   cmd::Command{cmd::SetDrumPadSlice{0, 1, 0, 10}}, cmd::Command{cmd::SetDrumPadSlice{0, 128, 0, 10}}, cmd::Command{cmd::SetDrumPadSlice{99, 0, 0, 10}}}) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && !refused.changed && refused.error.isNotEmpty() && !commands.preview(bad).ok && alien::sameContent(withSample, c.document()), "a range outside the sample, an empty pad and a pad that is not there are refused");
    }

    // The sample cut to three pads: the other pads are cleared.
    const cmd::SliceDrumPad cut{0, 0, {0, 20, 50, 83}};
    const auto cutResult = commands.execute(cut);
    require(cutResult.ok && cutResult.changed && c.undoLabel() == "Slice sample to pads", "SliceDrumPad runs");
    require(kit().drumSlices[0] == alien::DrumSlice{0, 20} && kit().drumSlices[1] == alien::DrumSlice{20, 50} && kit().drumSlices[2] == alien::DrumSlice{50, 83}
            && kit().drumPaths[2] == path && kit().drumPaths[3].isEmpty() && !kit().drumAssets[3] && kit().drumAssets[1]->sliceSource == audio
            && engine->drumKits[0].samples[2].load() == kit().drumAssets[2].get() && engine->drumKits[0].samples[3].load() == nullptr, "three pads play the slices, and the rest are empty");
    require(c.undo() && alien::sameContent(withSample, c.document()) && engine->drumKits[0].samples[1].load() == nullptr && c.redo() && kit().drumSlices[1] == alien::DrumSlice{20, 50}, "it is one Undo step");
    const auto threePads = c.document();
    for (const cmd::Command bad : {cmd::Command{cmd::SliceDrumPad{0, 0, {0, 20}}}, cmd::Command{cmd::SliceDrumPad{0, 0, {0, 50, 20}}}, cmd::Command{cmd::SliceDrumPad{0, 0, {0, 20, 84}}},
                                   cmd::Command{cmd::SliceDrumPad{0, 0, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9}}}, cmd::Command{cmd::SliceDrumPad{0, 5, {0, 20, 40}}}}) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && !refused.changed && refused.error.isNotEmpty() && alien::sameContent(threePads, c.document()), "bounds that make no slices, and an empty pad, are refused");
    }

    // Clearing a pad.
    const std::vector<cmd::Command> clearAndMix{cmd::ClearDrumPad{0,1},cmd::SetTrackPan{0,.27}};
    const auto clearPreview=commands.preview(clearAndMix);
    require(clearPreview.ok && clearPreview.changed && alien::sameContent(threePads,c.document())
        && engine->drumKits[0].samples[1].load()==threePads.tracks[0].drumAssets[1].get(),"clear/mixer Preview leaves live kit intact");
    const auto cleared = commands.batch(clearAndMix,"Clear pad and mix");
    require(cleared.ok && cleared.changed && c.undoLabel() == "Clear pad and mix" && !kit().drumAssets[1] && kit().drumPaths[1].isEmpty() && kit().drumSlices[1].whole()
            && kit().drumAssets[0] && engine->drumKits[0].samples[1].load() == nullptr && engine->tracks[0].pan.load()==.27f
            && alien::sameContent(clearPreview.after,c.document()), "ClearDrumPad/mixer batch matches Preview and publishes kit and mix");
    const auto again = commands.execute(cmd::ClearDrumPad{0, 1});
    require(again.ok && !again.changed && !commands.execute(cmd::ClearDrumPad{0, -1}).ok, "an empty pad is a no-op, and a pad that is not there is refused");
    require(c.undo() && alien::sameContent(threePads, c.document())
        && engine->drumKits[0].samples[1].load()==threePads.tracks[0].drumAssets[1].get()
        && engine->tracks[0].pan.load()==static_cast<float>(threePads.tracks[0].settings.pan), "one Undo brings the pad and live mix back");
    const auto redo=historyOf(c);
    require(commands.execute(cmd::ClearDrumPad{0,7}).ok && historyOf(c)==redo,"empty-pad clear preserves redo");
    const auto late=commands.batch({clearAndMix[0],clearAndMix[1],cmd::ClearDrumPad{0,200}},"Invalid clear");
    c.setExternalBusy(true); const auto busyBatch=commands.batch(clearAndMix,"Busy clear"); c.setExternalBusy(false);
    require(!late.ok && late.failedCommand==2 && !busyBatch.ok && historyOf(c)==redo && alien::sameContent(threePads,c.document())
        && engine->drumKits[0].samples[1].load()==threePads.tracks[0].drumAssets[1].get()
        && engine->tracks[0].pan.load()==static_cast<float>(threePads.tracks[0].settings.pan),"refused batches preserve redo, pad publication and live mix");
    require(c.redo() && alien::sameContent(clearPreview.after,c.document()) && engine->drumKits[0].samples[1].load()==nullptr
        && engine->tracks[0].pan.load()==.27f && c.undo(),"one Redo restores the pad/mixer transaction");
    for(const auto phase : {alien::RecordControls::countIn,alien::RecordControls::recording}) {
        engine->recording.phase.store(phase);
        const auto allowed=commands.batch(clearAndMix,"Live clear");
        engine->recording.phase.store(alien::RecordControls::idle);
        require(allowed.changed && engine->drumKits[0].samples[1].load()==nullptr && engine->tracks[0].pan.load()==.27f
            && c.undo() && alien::sameContent(threePads,c.document()),"clear/mixer commands preserve count-in/recording compatibility and one-step Undo");
    }

    // A take and a busy project refuse.
    engine->recording.phase.store(alien::RecordControls::countIn);
    const auto recording = commands.execute(part);
    const auto recordingCut = commands.execute(cut);
    engine->recording.phase.store(alien::RecordControls::idle);
    require(!recording.ok && recording.error.contains("recording") && !recordingCut.ok, "slicing is refused during a count-in");
    c.setExternalBusy(true);
    const auto busy = commands.execute(cmd::ClearDrumPad{0, 0});
    c.setExternalBusy(false);
    require(!busy.ok && busy.error.contains("busy") && alien::sameContent(threePads, c.document()), "a busy project refuses, and refusals change nothing");

    // Without the command route, prepared work must not apply or commit directly.
    const auto unrouted=c.document(); const auto unroutedHistory=historyOf(c); const auto unroutedBytes=c.availableAudioBytes();
    alien::drum_pad::Edit missing; missing.kind=alien::drum_pad::Kind::clear; missing.track=0; missing.pad=1;
    require(c.commitDrumPad(missing,"Unrouted clear").isNotEmpty(),"missing drum command route refuses a prepared clear");
    auto freshAudio=std::make_shared<alien::SessionAudioClip>();
    freshAudio->sampleRate=8000; freshAudio->channels=1; freshAudio->frames=80; freshAudio->left.assign(80,.2f); freshAudio->buildWaveform();
    missing.kind=alien::drum_pad::Kind::load; missing.pad=7; missing.path="C:/kit/unrouted.wav"; missing.clip=freshAudio;
    require(c.commitDrumPad(missing,"Unrouted load").isNotEmpty() && alien::sameContent(unrouted,c.document())
        && historyOf(c)==unroutedHistory && c.availableAudioBytes()==unroutedBytes
        && engine->drumKits[0].samples[1].load()==unrouted.tracks[0].drumAssets[1].get()
        && engine->drumKits[0].samples[7].load()==nullptr,"missing route preserves document, redo, audio budget and engine kit");
    // The Drums page's controller adapters submit commands once routed.
    cmd::routeDrumPadEdits(c);
    require(c.sliceDrum(0, 1) && c.undoLabel() == "Slice sample to 8 pads" && kit().drumSlices[0] == alien::DrumSlice{20, 20 + 30 / 8} && kit().drumSlices[7].end == 50 && kit().drumPaths[7] == path,
            "the routed equal slice cuts the pad's own range to eight pads");
    require(c.editDrumSlice(c.drumSliceTarget(0, 0), {0, 5}) && c.undoLabel() == "Edit drum slice" && kit().drumSlices[0] == alien::DrumSlice{0, 5}, "the routed range edit keeps its Undo name");
    require(commands.execute(cmd::ClearDrumPad{0,7}).changed,"clear the routed slice through its named command");
    require(c.undoLabel() == "Clear drum pad" && !kit().drumAssets[7] && c.undo() && c.undo() && c.undo() && alien::sameContent(threePads, c.document()), "and the routed edits are one Undo step each");

    // A Session clip's audio cut to its track's eight pads: the kit is replaced and the clip stays.
    auto loop = std::make_shared<alien::SessionAudioClip>();
    loop->sampleRate = 8000; loop->channels = 1; loop->frames = 80;
    loop->left.assign(80, 0.2f); loop->buildWaveform();
    require(alien::command::installDecodedAudio(c,juce::File("C:/kit/loop.wav"), 1, 0, loop).ok, "fixture: a Session clip with audio");
    const auto withLoop = c.document();
    const auto loopBytes = c.availableAudioBytes();
    const cmd::SliceClipToDrumPads toPads{1, 0};
    const auto toPadsPreview = commands.preview(cmd::Command{toPads});
    require(toPadsPreview.ok && toPadsPreview.changed && alien::sameContent(withLoop, c.document()), "SliceClipToDrumPads Preview changes no live state");
    const auto kitMade = commands.execute(toPads);
    require(kitMade.ok && kitMade.changed && c.undoLabel() == "Slice sample to 8 pads" && toPadsPreview.after.tracks[1].drumSlices == d.tracks[1].drumSlices, "SliceClipToDrumPads does what Preview said");
    for (int p = 0; p < 8; ++p)
        require(d.tracks[1].drumSlices[p] == alien::DrumSlice{10 * p, 10 * (p + 1)} && d.tracks[1].drumAssets[p]->sliceSource == loop && d.tracks[1].drumPaths[p] == d.clip(1, 0).audioFilePath
                && engine->drumKits[1].samples[p].load() == d.tracks[1].drumAssets[p].get(), "each pad plays an eighth of the clip, which the engine has");
    require(d.tracks[1].settings.instrument == 1 && d.clip(1, 0).audio == loop && c.availableAudioBytes() == loopBytes, "the track plays its kit, the clip is kept and no storage is charged");
    require(c.undo() && alien::sameContent(withLoop, c.document()) && c.redo() && d.tracks[1].drumAssets[7] && c.undo(), "it is one Undo step");
    for (const cmd::Command bad : {cmd::Command{cmd::SliceClipToDrumPads{0, 3}}, cmd::Command{cmd::SliceClipToDrumPads{99, 0}}, cmd::Command{cmd::SliceClipToDrumPads{1, 99}}}) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && !refused.changed && refused.error.isNotEmpty() && !commands.preview(bad).ok && alien::sameContent(withLoop, c.document()), "a cell with no audio, and a cell that is not there, are refused");
    }
    engine->recording.phase.store(alien::RecordControls::countIn);
    const auto recordingKit = commands.execute(toPads);
    engine->recording.phase.store(alien::RecordControls::idle);
    require(!recordingKit.ok && recordingKit.error.contains("recording") && alien::sameContent(withLoop, c.document()), "slicing a clip is refused during a count-in");
    require(c.sliceSessionAudio(1, 0) && c.undoLabel() == "Slice sample to 8 pads" && d.tracks[1].drumAssets[7] && c.undo(), "the routed controller method runs the command");

    juce::String error;
    for (const cmd::Command command : {cmd::Command{cmd::ClearDrumPad{2, 3}}, cmd::Command{part}, cmd::Command{cut}, cmd::Command{toPads}}) {
        const auto parsed = cmd::parse(cmd::name(command), juce::JSON::parse(juce::JSON::toString(cmd::arguments(command))), error);
        require(parsed && juce::JSON::toString(cmd::arguments(*parsed)) == juce::JSON::toString(cmd::arguments(command)) && parsed->index() == command.index(), "the drum pad commands round-trip through JSON");
    }
    require(!cmd::parse("LoadDrumSample", juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{loadSample}))), error) && error.contains("decoded audio"), "LoadDrumSample has no script form");
    require(cmd::describe(c.document(), cmd::ClearDrumPad{0, 1}).contains("pad 2") && cmd::describe(c.document(), loadSample).contains("source.wav")
            && cmd::describe(c.document(), cut).contains("3 pads") && cmd::describe(c.document(), toPads).contains("scene 1") && cmd::describe(c.document(), part).contains("10 to 40"), "the descriptions name the pad, the file and the slices");
}

// SetDrumPadSound: one pad's level, balance, pitch, envelope, filter and choke group (ROADMAP 6.2), in a bank of 16 pads.
static void drumPadLayerChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto layer = [](int pad, int of, int lo, int hi) { cmd::SetDrumPadSound s{0, pad}; s.layerOf = of; s.velMin = lo; s.velMax = hi; return s; };
    const auto result = commands.execute(layer(4, 1, 64, 127));
    require(result.ok && result.changed && c.document().tracks[0].drumPads[4].layerOf == 1 && c.document().tracks[0].drumPads[4].velMin == 64, "a pad becomes a velocity layer of pad 1");
    require(engine->drumKits[0].pads[4].load().layerOf == 1 && engine->drumKits[0].pads[4].load().velMax == 127, "the engine has it");
    require(cmd::describe(c.document(), layer(4, 1, 64, 127)).isNotEmpty(), "it has a description");
    for (const auto& bad : {layer(5, 6, 1, 127), layer(5, 5, 1, 127), layer(0, 2, 1, 127), layer(5, 1, 90, 40), layer(5, 129, 1, 127), layer(5, 0, 0, 127), layer(5, 0, 1, 128)}) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && !refused.changed && refused.error.isNotEmpty(), "a layer of itself, of a layer, a pad that has layers made a layer, a backwards or out-of-range velocity is refused");
    }
    require(c.document().tracks[0].drumPads[5] == alien::DrumPadSettings::initial(5), "a refused edit leaves the pad alone");
    const auto saved = alien::toProjectData(c.document());
    alien::SessionProjectData parsed; juce::String error;
    require(alien::serializeSessionProject(saved).contains("layerOf") && alien::parseSessionProject(alien::serializeSessionProject(saved), parsed, error) && parsed.drumPads[0][4].layerOf == 1 && parsed.drumPads[0][4].velMin == 64,
            "a layer is saved and loads back");
    juce::String scriptError;
    const auto round = cmd::parse("SetDrumPadSound", juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{layer(4, 1, 64, 127)}))), scriptError);
    const auto* back = round ? std::get_if<cmd::SetDrumPadSound>(&*round) : nullptr;
    require(back != nullptr && back->layerOf == 1 && back->velMin == 64 && back->velMax == 127, "the layer arguments round-trip through a script");
    require(c.undo() && c.document().tracks[0].drumPads[4] == alien::DrumPadSettings::initial(4), "Undo takes the layer away");
}
static void drumPadRoutingChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    cmd::SetDrumPadSound routed{0, 5}; routed.output = 2; routed.send[0] = 0.5; routed.send[7] = 1.0;
    const auto result = commands.execute(routed);
    require(result.ok && result.changed && c.document().tracks[0].drumPads[5].output == 2 && c.document().tracks[0].drumPads[5].send[7] == 1.0f, "a pad takes an output and sends");
    require(engine->drumKits[0].pads[5].load().output == 2 && engine->drumKits[0].pads[5].load().send[0] == 0.5f, "the engine has them");
    cmd::SetDrumPadSound own{0, 6}; own.output = 1;
    cmd::SetDrumPadSound missing{0, 6}; missing.output = 9;
    cmd::SetDrumPadSound tooMany{0, 6}; tooMany.output = 33;
    cmd::SetDrumPadSound loud{0, 6}; loud.send[2] = 2.0;
    for (const auto& bad : {own, missing, tooMany, loud}) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && !refused.changed && refused.error.isNotEmpty(), "an output on the pad's own track, or past the tracks, or a send out of range, is refused");
    }
    require(c.document().tracks[0].drumPads[6] == alien::DrumPadSettings::initial(6), "a refused edit leaves the pad alone");
    const auto saved = alien::toProjectData(c.document());
    const auto json = alien::serializeSessionProject(saved);
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(json, parsed, error) && parsed.drumPads[0][5].output == 2 && parsed.drumPads[0][5].send[0] == 0.5f && parsed.drumPads == saved.drumPads, "routing is saved and loads back");
    juce::String scriptError;
    const auto round = cmd::parse("SetDrumPadSound", juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{routed}))), scriptError);
    const auto* back = round ? std::get_if<cmd::SetDrumPadSound>(&*round) : nullptr;
    require(back != nullptr && back->output == 2 && back->send[7] == 1.0 && back->send[0] == 0.5, "routing round-trips through a script");
    auto oldScript = juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{routed})));
    oldScript.getDynamicObject()->removeProperty("output"); oldScript.getDynamicObject()->removeProperty("send");
    const auto old = cmd::parse("SetDrumPadSound", oldScript, scriptError);
    const auto* oldBack = old ? std::get_if<cmd::SetDrumPadSound>(&*old) : nullptr;
    require(oldBack != nullptr && oldBack->output == 0 && oldBack->send[7] == 0.0, "a script from before routing still runs");
    auto shortSend = juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{routed})));
    shortSend.getDynamicObject()->setProperty("send", juce::var(juce::Array<juce::var>{0.5, 0.5}));
    require(!cmd::parse("SetDrumPadSound", shortSend, scriptError).has_value(), "a send list that is not 8 numbers is refused");
    require(c.undo() && c.document().tracks[0].drumPads[5] == alien::DrumPadSettings::initial(5), "Undo takes the routing away");
    {   // nothing routed: the pad comes back as it was
        alien::SessionProjectData again; juce::String againError;
        require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(c.document())), again, againError)
            && !again.drumPads[0][5].routed(), "a project with no routed pad loads without routing");
    }
}
static void drumPadBankChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    require(c.document().tracks[0].drumPads.stored() == 16, "a new kit stores one bank");
    cmd::SetDrumPadSound sound{0, 100}; sound.volume = 0.5;
    const auto result = commands.execute(sound);
    require(result.ok && result.changed && c.document().tracks[0].drumPads[100].volume == 0.5f && engine->drumKits[0].pads[100].load().volume == 0.5f, "a pad in the last banks takes a sound");
    require(c.document().tracks[0].drumPads.stored() == 101 && c.document().tracks[1].drumPads.stored() == 16, "only that track's table grew");
    const auto last = commands.execute(cmd::SetDrumPadSound{0, 127});
    require(last.ok && !commands.execute(cmd::SetDrumPadSound{0, 128}).ok && !commands.execute(cmd::SetDrumPadSound{0, -1}).ok, "pad 128 is the last");
    auto audio = std::make_shared<alien::SessionAudioClip>();
    audio->sampleRate = 8000; audio->channels = 1; audio->frames = 80; audio->left.assign(80, 0.5f); audio->buildWaveform();
    const auto loaded = commands.execute(cmd::LoadDrumSample{0, 99, "C:/kit/later.wav", audio});
    require(loaded.ok && c.document().tracks[0].drumPaths[99] == "C:/kit/later.wav" && c.document().tracks[0].drumAssets[99] == audio && engine->drumKits[0].samples[99].load() == audio.get(), "a sample loads into pad 100");
    const auto saved = alien::toProjectData(c.document());
    const auto json = alien::serializeSessionProject(saved);
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(json, parsed, error), "a kit with pads in later banks loads");
    require(parsed.drumPads[0][100].volume == 0.5f && parsed.drumPaths[0][99] == "C:/kit/later.wav" && parsed.drumPads == saved.drumPads && parsed.drumPaths == saved.drumPaths, "its pads are saved and load back");
    require(c.undo() && c.undo() && c.document().tracks[0].drumPads.stored() == 16 && c.document().tracks[0].drumPads == alien::initialDrumPads(), "Undo takes them away");
    require(!alien::serializeSessionProject(alien::toProjectData(c.document())).contains("later.wav"), "and a kit back in the first bank writes 16 pads again");
    cmd::SetDrumPadSound first{0, 3}; first.volume = 0.25;
    require(commands.execute(first).ok, "a pad in the first bank still takes a sound");
    const auto small = alien::serializeSessionProject(alien::toProjectData(c.document()));
    const auto root = juce::JSON::parse(small);
    require(root["drumPads"][0].getArray()->size() == 16 && root["drumPaths"][0].getArray()->size() == 16, "and a project that uses only the first bank saves 16 entries a kit");
}
static void drumPadGateChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    cmd::SetDrumPadSound gate{0, 2}; gate.gate = true;
    const auto result = commands.execute(gate);
    require(result.ok && result.changed && c.document().tracks[0].drumPads[2].gate && engine->drumKits[0].pads[2].load().gate, "a pad becomes a gate pad");
    const auto saved = alien::toProjectData(c.document());
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(saved), parsed, error) && parsed.drumPads[0][2].gate && !parsed.drumPads[0][3].gate, "gate mode is saved and loads back");
    juce::String scriptError;
    const auto round = cmd::parse("SetDrumPadSound", juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{gate}))), scriptError);
    const auto* back = round ? std::get_if<cmd::SetDrumPadSound>(&*round) : nullptr;
    require(back != nullptr && back->gate, "gate round-trips through a script");
    auto oldScript = juce::JSON::parse(juce::JSON::toString(cmd::arguments(cmd::Command{gate})));
    oldScript.getDynamicObject()->removeProperty("gate");
    const auto old = cmd::parse("SetDrumPadSound", oldScript, scriptError);
    const auto* oldBack = old ? std::get_if<cmd::SetDrumPadSound>(&*old) : nullptr;
    require(oldBack != nullptr && !oldBack->gate, "a script from before gate mode still runs, with the gate off");
    require(c.undo() && !c.document().tracks[0].drumPads[2].gate, "Undo turns it off");
    require(!alien::serializeSessionProject(alien::toProjectData(c.document())).contains("\"gate\""), "a project with no gate pad does not write the key");
}
static void drumPadSoundChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    c.markAsNewBaseline();
    const auto& d = c.document();
    const auto before = c.document();
    require(alien::drumPadCount == 128 && d.tracks[0].drumPads == alien::initialDrumPads() && d.tracks[0].drumPads[2].choke == 1 && d.tracks[0].drumPads[3].choke == 1,
            "a track has 128 pads, the hat pair in choke group 1");
    cmd::SetDrumPadSound sound{0, 9, 0.5, -0.25, 7.0, true, 5.0, 100.0, 0.5, 20.0, 1, 2500.0, 4};
    sound.inserts = alien::DrumPadInsertChain{};
    (*sound.inserts)[0] = {alien::DrumPadEffect::saturation, 75};
    (*sound.inserts)[2] = {alien::DrumPadEffect::bitCrusher, 50};
    const auto preview = commands.preview(cmd::Command{sound});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "SetDrumPadSound Preview changes nothing");
    const auto result = commands.execute(sound);
    require(result.ok && result.changed && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Change pad sound", "SetDrumPadSound does what Preview said, as one Undo step");
    const auto pad = d.tracks[0].drumPads[9];
    require(pad.volume == 0.5f && pad.pan == -0.25f && pad.tune == 7.0f && pad.reverse && pad.attackMs == 5.0f && pad.decayMs == 100.0f && pad.sustain == 0.5f
            && pad.releaseMs == 20.0f && pad.filter == 1 && pad.cutoff == 2500.0f && pad.choke == 4, "the pad holds its sound");
    const auto live = engine->drumKits[0].pads[9].load();
    require(live == pad && live.inserts == *sound.inserts
        && engine->drumKits[0].pads[8].load() == alien::DrumPadSettings::initial(8), "only the edited pad receives the insert chain");
    auto older = sound;
    older.inserts.reset();
    older.volume = 1.0;
    require(commands.execute(older).ok && d.tracks[0].drumPads[9].inserts == *sound.inserts,
        "an older sound command leaves existing inserts in place");
    require(c.undo(), "undo older sound edit");
    auto clear = sound;
    clear.inserts = alien::DrumPadInsertChain{};
    require(commands.execute(clear).ok && !d.tracks[0].drumPads[9].hasInserts(), "an explicit empty chain clears the inserts");
    require(c.undo(), "undo clearing the inserts");
    require(!commands.execute(sound).changed, "the same sound again changes nothing");
    require(cmd::describe(c.document(), sound).contains("pad 10"), "the description names the pad");
    for (const cmd::Command bad : {cmd::Command{cmd::SetDrumPadSound{0, 128}}, cmd::Command{cmd::SetDrumPadSound{0, -1}}, cmd::Command{cmd::SetDrumPadSound{99, 0}},
                                   cmd::Command{cmd::SetDrumPadSound{0, 0, 3.0}}, cmd::Command{cmd::SetDrumPadSound{0, 0, 1, 2.0}}, cmd::Command{cmd::SetDrumPadSound{0, 0, 1, 0, 30.0}},
                                   cmd::Command{cmd::SetDrumPadSound{0, 0, 1, 0, 0, false, 0, 200, 1, 0, 3}}, cmd::Command{cmd::SetDrumPadSound{0, 0, 1, 0, 0, false, 0, 200, 1, 0, 0, 20000, 9}}}) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && !refused.changed && refused.error.isNotEmpty() && !commands.preview(bad).ok && d.tracks[0].drumPads[0] == alien::DrumPadSettings::initial(0),
                "a pad that is not there, or a level, balance, pitch, filter or choke group out of range, is refused");
    }
    require(c.undo() && alien::sameContent(before, c.document()) && engine->drumKits[0].pads[9].load() == alien::DrumPadSettings::initial(9), "Undo puts the pad and the engine back");
    // Saved with the project, and absent while every pad is as it started.
    require(commands.execute(sound).ok, "the pad sound is set again");
    const auto saved = alien::toProjectData(c.document());
    require(alien::serializeSessionProject(saved).contains("drumPads"), "a changed pad is saved");
    alien::SessionProjectData parsed; juce::String error;
    require(alien::parseSessionProject(alien::serializeSessionProject(saved), parsed, error) && parsed.drumPads[0][9] == pad && parsed.drumPads[0][2].choke == 1, "it loads back");
    require(c.undo() && !alien::serializeSessionProject(alien::toProjectData(c.document())).contains("drumPads"), "a project with every pad as it started writes none");
    // Scripts and the command list.
    juce::String scriptError;
    const auto args = cmd::arguments(cmd::Command{sound});
    const auto round = cmd::parse("SetDrumPadSound", juce::JSON::parse(juce::JSON::toString(args)), scriptError);
    const auto* back = round ? std::get_if<cmd::SetDrumPadSound>(&*round) : nullptr;
    require(back != nullptr && back->pad == 9 && back->tune == 7.0 && back->choke == 4 && back->reverse
        && back->inserts == sound.inserts, "ordered insert arguments round-trip through a script");
    auto bad = cmd::arguments(cmd::Command{sound});
    bad.getDynamicObject()->setProperty("inserts", juce::var(juce::Array<juce::var>()));
    require(!cmd::parse("SetDrumPadSound", bad, scriptError), "an invalid script chain length is refused");
}
