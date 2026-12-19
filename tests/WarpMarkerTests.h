#pragma once
#include "LiveRepitch.h"
// Included after the TimelineViewTests Rig: real menus/drag handlers plus worker
// preparation, cache decoding and controller history, without an audio device.
static void waitForWarp(ProjectController& controller) {
    const auto end=juce::Time::getMillisecondCounter()+30000;
    while(controller.isBusy() && juce::Time::getMillisecondCounter()<end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    require(!controller.isBusy(),"warp background preparation completes");
}
static std::shared_ptr<SessionAudioClip> warpTestSine() {
    auto clip=std::make_shared<SessionAudioClip>();clip->sampleRate=8000;clip->channels=2;clip->frames=16000;
    clip->left.resize(clip->frames);clip->right.resize(clip->frames);
    for(std::size_t i=0;i<clip->frames;++i) {clip->left[i]=static_cast<float>(.4*std::sin(2*3.141592653589793*220*i/8000));clip->right[i]=-clip->left[i];}
    clip->buildWaveform();return clip;
}
static void clipPitchCommandChecks() {
    auto rig = std::make_unique<Rig>();
    rig->song();
    auto& controller = rig->controller;
    std::uint32_t second{};
    require(alien::test::placeSongClip(controller, 2, 0, 3 * bar, &second), "place another instance of the same source");
    const auto* source = controller.document().clip(2, 0).audio.get();
    const auto before = controller.timeline();
    alien::command::CommandEngine command(controller);
    const auto result = command.execute(alien::command::SetSongClipPitch{{rig->id.au, second}, -7, 20});
    require(result.changed && controller.isBusy(), "apply pitch to multiple Song regions and start background preparation");
    waitForWarp(controller);
    require(controller.timeline().find(rig->id.au)->transpose == -7 && controller.timeline().find(second)->detune == 20
        && controller.document().clip(2, 0).audio.get() == source, "each placement stores pitch without replacing the source");
    require(controller.undo() && controller.timeline() == before, "one Undo restores the entire pitch edit");
    waitForWarp(controller);
    require(!command.execute(alien::command::SetSongClipPitch{{rig->id.au, rig->id.a}, 5, 0}).ok
        && controller.timeline() == before, "a mixed MIDI/audio selection refuses the entire edit");
}

static void sessionClipPitchChecks() {
    auto rig = std::make_unique<Rig>();
    rig->song();
    auto& controller = rig->controller;
    const auto original = controller.document().clip(2, 0);
    rig->engine.requestedPianoRollClip[2].store(0);
    rig->engine.activePianoRollClip[2].store(0);
    auto& launches = rig->engine.pianoRollLaunches[2];
    controller.prepareSessionAudioPitch(2, 0, {12, 50});
    require(controller.isBusy(), "Session pitch schedules preparation off the UI thread");
    waitForWarp(controller);
    const auto shifted = controller.document().clip(2, 0);
    require(shifted.audio == original.audio && shifted.audioPitch == SessionClipPitch{12, 50}
        && shifted.playbackAudio() != original.audio && shifted.playbackAudio()->frames == original.audio->frames,
        "Session pitch retains the source and plays a cache of the same length");
    require(controller.captureArrangement()->clips[0][2].audio == shifted.playbackAudio().get(),
        "Song and export use the prepared audio for a Session source");
    const auto* renewed = launches.consume();
    require(renewed && renewed->audio == shifted.playbackAudio().get(), "the active Session slot gets the shifted source");
    require(controller.undo() && controller.document().clip(2, 0).playbackAudio() == original.audio,
        "one Undo restores the original Session audio");
    const auto* reverted = launches.consume();
    require(reverted && reverted->audio == original.audio.get(), "Undo refreshes the active clip's audio");
    require(controller.redo() && controller.document().clip(2, 0).playbackAudio() == shifted.playbackAudio(),
        "Redo brings the same cache back");
    controller.prepareSessionAudioPitch(2, 0, {0, 0});
    require(controller.document().clip(2, 0).playbackAudio() == original.audio, "zero pitch bypasses the cache");

    const auto source = warpTestSine();
    const std::atomic<bool> cancelled{false};
    juce::String error;
    auto prepared = renderSessionClipPitch(*source, -12, 0, cancelled, error);
    require(prepared && prepared->frames == source->frames, "Session render retains the source's exact frame count");
    std::array<float, 8000> left{}, right{};
    const auto reader = prepared->streamSource->open();
    require(reader && reader->read(2000, left.data(), right.data(), static_cast<int>(left.size())), "read the Session pitch cache");
    int crossings = 0;
    for (std::size_t i = 1; i < left.size(); ++i)
        if (left[i - 1] <= 0 && left[i] > 0) ++crossings;
    require(crossings >= 106 && crossings <= 114, "Session pitch lowers a 220 Hz tone by one octave");
}

static void clipPitchRenderChecks() {
    const auto source = warpTestSine();
    timeline::Timeline song;
    timeline::Region region;
    region.length = timeline::ticksPerBeat * 2;
    region.transpose = 12;
    region.detune = 50;
    std::atomic<bool> cancel{false};
    juce::String error;
    const auto original = source->left;
    auto shifted = renderRegionWarp(*source, region, song, 0, cancel, error);
    require(shifted && shifted->frames == 8000 && source->left == original, "pitch render retains duration and source samples");
    std::array<float, 4000> left{}, right{};
    auto reader = shifted->streamSource->open();
    require(reader && reader->read(1000, left.data(), right.data(), left.size()), "read the stereo pitch cache");
    int crossings{};
    for (std::size_t i = 1; i < left.size(); ++i) {
        if (left[i - 1] <= 0 && left[i] > 0) ++crossings;
        require(std::abs(left[i] + right[i]) < 1e-6f, "pitch render keeps stereo channels aligned");
    }
    const double hz = crossings * 2.0;
    require(hz > 445 && hz < 460, "an octave plus 50 cents raises the tested tone to about 453 Hz");
    ArrangementPlayback snapshot;
    snapshot.clips[0][0].audio = source.get();
    require(snapshot.timeline.place(region) && !ArrangementMailbox::validSnapshot(snapshot),
        "raw pitch settings need preparation before playback");
    require(prepareArrangementWarps(snapshot, cancel, error) && snapshot.warped.size() == 1
        && ArrangementMailbox::validSnapshot(snapshot) && snapshot.timeline.regions[0].length == region.length,
        "playback and export share the prepared pitch cache");
}

static void warpRenderChecks() {
    auto source=warpTestSine();timeline::Region region;region.length=1920;region.warp={{0,0},{960,.5},{1920,2}};
    timeline::Timeline song;song.tempo=120;require(song.setTempoChange(960,60),"warp tempo fixture");
    std::atomic<bool> cancel{false};juce::String error;
    auto rendered=renderRegionWarp(*source,region,song,0,cancel,error);
    require(rendered && rendered->streamed() && rendered->frames==12000,"mapped cache duration integrates the tempo change inside the region");
    if(!rendered)return;
    auto reader=rendered->streamSource->open();std::vector<float> l(rendered->frames),r(rendered->frames);
    require(reader && reader->read(0,l.data(),r.data(),static_cast<int>(l.size())),"read rendered warp cache");
    for(std::size_t i=0;i<l.size();++i)require(std::isfinite(l[i]) && std::abs(l[i]+r[i])<3e-7f,"warp keeps antiphase stereo linked and finite");
    for(const auto span: {std::pair{800,3000},std::pair{5000,10000}}) {
        int crossings=0;for(int i=span.first+1;i<span.second;++i)if(l[static_cast<std::size_t>(i-1)]<=0 && l[static_cast<std::size_t>(i)]>0)++crossings;
        const double hz=crossings*8000.0/(span.second-span.first);
        require(hz>210 && hz<230,"stretch retains the input pitch before and after the tempo change");
    }
    // Reading a slice is sample-identical to a full read: seeks and callback sizes
    // cannot change the pre-rendered stretch or its stereo phase.
    std::array<float,311> slice{},right{};require(reader->read(4097,slice.data(),right.data(),311),"seek cache");
    require(std::equal(slice.begin(),slice.end(),l.begin()+4097),"cache seeking is deterministic");
    const auto cache=std::dynamic_pointer_cast<const WarpCacheFile>(rendered->streamSource);
    require(cache!=nullptr,"render cache owns its temporary file");
    cancel.store(true);require(!renderRegionWarp(*source,region,song,0,cancel,error),"cancelled render never publishes a cache");cancel.store(false);
    auto impulse=warpTestSine();std::fill(impulse->left.begin(),impulse->left.end(),0);std::fill(impulse->right.begin(),impulse->right.end(),0);
    for(int at:{2000,5600,12000})for(int n=0;n<60;++n){impulse->left[static_cast<std::size_t>(at+n)]=.8f;impulse->right[static_cast<std::size_t>(at+n)]=-.8f;}
    const std::vector<timeline::WarpMarker> map{{0,0},{3840,2}};
    const auto transients=detectWarpTransients(*impulse,map,cancel,error);
    require(transients.size()==5 && std::abs(transients[1].seconds-.25)<.033 && std::abs(transients[2].seconds-.7)<.033,
        "background onset analysis detects separated stereo attacks with bounded source blocks");
    auto anchored=region;anchored.warp={{0,0},{960,.25},{1440,.7},{1680,1.5},{1920,2}};
    auto attacks=renderRegionWarp(*impulse,anchored,song,0,cancel,error);require(attacks!=nullptr,"render non-linear transient anchors");
    auto attackReader=attacks->streamSource->open();std::vector<float> attackL(attacks->frames),attackR(attacks->frames);
    require(attackReader && attackReader->read(0,attackL.data(),attackR.data(),static_cast<int>(attackL.size())),"read warped attacks");
    // Original WSOLA uses 40 ms grains and a 6 ms alignment search. Verify the
    // map moves attacks to their musical neighbourhood, without claiming
    // sample-exact transient pinning from this algorithm.
    for(double seconds:{.5,1.0,1.25}) {
        double sum=0;const int centre=static_cast<int>(seconds*8000);
        for(int n=centre-480;n<centre+480;++n)sum+=attackL[static_cast<std::size_t>(n)]*attackL[static_cast<std::size_t>(n)];
        require(sum>.01,"non-linear source anchors move audible attacks with the tempo map");
    }
    ArrangementPlayback splitSong;splitSong.timeline=song;splitSong.clips[0][0].audio=source.get();
    std::uint32_t splitId{};require(splitSong.timeline.place(region,&splitId) && splitSong.timeline.split({splitId},960),"split a warped source at the tempo change");
    require(prepareArrangementWarps(splitSong,cancel,error),"prepare split warp caches");
    const auto* rightPiece=splitSong.timeline.regionAt(0,960);require(rightPiece && rightPiece->audioOffset==.5,"split cache retains its original stretch origin");
    const auto* rightAudio=splitSong.clipFor(*rightPiece,0).audio;auto splitReader=rightAudio->streamSource->open();
    std::array<float,1024> splitL{},splitR{};require(splitReader && splitReader->read(4000,splitL.data(),splitR.data(),1024),"read retained split prefix");
    require(std::equal(splitL.begin(),splitL.end(),l.begin()+4000),"splitting warped audio preserves the original stretch sample-for-sample");
    auto loud=warpTestSine();for(auto& v:loud->left)v*=4;for(auto& v:loud->right)v*=4;
    auto loudCache=renderRegionWarp(*loud,region,song,0,cancel,error);
    require(loudCache!=nullptr,"render floating-point headroom fixture");
    auto loudReader=loudCache->streamSource->open();std::array<float,1024> loudL{},loudR{};
    require(loudReader && loudReader->read(800,loudL.data(),loudR.data(),1024) && *std::max_element(loudL.begin(),loudL.end())>1.4f,"float warp cache preserves source headroom above full scale");
    std::cout << "PASS: tempo-aware pitch-preserving warp render, stereo, seeks, cancellation and transient analysis\n";
}
static void liveRepitchEditorChecks() {
    const auto source = warpTestSine();
    timeline::Region loop;
    loop.warpMode = timeline::WarpMode::repitch;
    loop.warp = {{0, 0}, {3840, 4}};
    loop.loopSource = true;
    auto trimmed = loop;
    trimmed.start = trimmed.offset = 503;
    trimmed.audioOffset = timeline::warpSeconds(loop.warp, 503);
    require(liveRepitchSample(*source, trimmed, 3000) == liveRepitchSample(*source, loop, 3000),
        "trimming a looped Re-Pitch clip preserves the source loop origin");
    auto rig = std::make_unique<Rig>();
    rig->song();
    auto& controller = rig->controller;
    const auto id = rig->id.au;
    rig->engine.playing.store(true);
    rig->rightClick(rig->at(bar, 2));
    require(rig->menu.shown, "Song audio region opens the warp mode menu");
    rig->menu.done(TimelineCanvas::cmdLiveRepitch);
    const auto stillPlaying = [&] {
        return rig->engine.playing.load() && !rig->engine.arrangementPreparing.load() && !controller.isBusy();
    };
    require(controller.timeline().find(id)->liveWarp() && stillPlaying(),
        "the menu selects Re-Pitch without starting a cache job");
    controller.auditionTempo(135);
    require(rig->engine.bpm.load() == 135 && stillPlaying(), "a tempo gesture leaves the transport running");
    require(alien::command::setProjectTempo(controller, 135).changed && stillPlaying(), "a tempo commit leaves transport running");
    require(alien::command::CommandEngine(controller).execute(alien::command::SetTempoChange{bar, 90}).changed
        && stillPlaying(), "a tempo map edit leaves transport running");
    require(alien::command::CommandEngine(controller).execute(alien::command::AddSongWarpMarker{id, bar}).changed
        && controller.timeline().find(id)->liveWarp() && stillPlaying(), "a marker edit retains live mode and the running transport");
    require(controller.undo() && controller.timeline().find(id)->liveWarp() && stillPlaying(),
        "undo republishes the live mode without cache preparation");
    rig->rightClick(rig->at(bar, 2));
    rig->menu.done(TimelineCanvas::cmdLivePitchPreserving);
    require(controller.timeline().find(id)->warpMode == timeline::WarpMode::livePitchPreserving && stillPlaying(),
        "the menu switches to live pitch-preserving without stopping playback");
    const auto refused = alien::command::CommandEngine(controller).execute(alien::command::SetSongClipPitch{{id}, 1, 0});
    require(!refused.ok && controller.timeline().find(id)->warpMode == timeline::WarpMode::livePitchPreserving,
        "live pitch-preserving warp refuses separate transposition without changing its mode");
    require(controller.undo() && controller.timeline().find(id)->warpMode == timeline::WarpMode::repitch && stillPlaying(),
        "undo switches back to Re-Pitch without a worker cache");
}

static void warpEditorChecks() {
    auto rig=std::make_unique<Rig>();rig->song();auto& c=rig->controller;const auto id=rig->id.au;
    rig->rightClick(rig->at(bar,2));
    require(rig->menu.shown,"audio region offers warp actions");
    rig->menu.done(TimelineCanvas::cmdWarp);waitForWarp(c);
    require(c.timeline().find(id)->warp.size()==2 && c.undoLabel()=="Enable audio warp" && !rig->engine.arrangementPreparing.load(),"enable warp is one undoable background-prepared edit");
    rig->rightClick(rig->at(bar,2));rig->menu.done(TimelineCanvas::cmdAddWarp);waitForWarp(c);
    require(c.timeline().find(id)->warp.size()==3,"context menu adds a source anchor at musical cursor");
    const auto before=c.timeline();const auto sourceSeconds=before.find(id)->warp[1].seconds;
    const auto box=rig->c.regionBounds(*before.find(id));
    const juce::Point<int> handle{juce::roundToInt(rig->c.xForTick(static_cast<double>(bar))),juce::roundToInt(box.getBottom()-5)};
    require(rig->c.hitTest(handle).warp==1,"bottom marker handle has its own hit target");
    rig->drag(handle,{{handle.x+20,handle.y}});waitForWarp(c);
    require(c.timeline().find(id)->warp[1].seconds==sourceSeconds && c.timeline().find(id)->warp[1].tick!=bar && c.undoLabel()=="Move warp marker","drag moves musical position while retaining source time");
    require(c.undo(),"undo marker drag");waitForWarp(c);rig->view.refresh();require(c.timeline()==before,"one undo restores the complete marker drag");
    require(c.redo(),"redo marker drag");waitForWarp(c);
    const auto marked=c.timeline().find(id)->warp;
    require(alien::command::CommandEngine(c).execute(alien::command::SetTempoChange{bar,90}).changed,"change Song tempo after warp");require(c.isBusy() && rig->engine.arrangementPreparing.load(),"tempo edits prepare a replacement cache before playback");waitForWarp(c);
    require(c.timeline().find(id)->warp==marked,"tempo edit preserves musical marker anchors");
    c.setExternalBusy(true);require(!alien::tlui::enableWarp(c,id).ok,"busy warp edits refuse");c.setExternalBusy(false);
    require(alien::command::CommandEngine(c).execute(alien::command::SetSongClipWarp{id,{}}).changed && !c.isBusy(),"disabling warp restores ordinary playback without a render");
    juce::String lastStatus;c.onProjectStatus=[&](const auto& text,const auto&){lastStatus=text;};
    require(alien::tlui::enableWarp(c,id).changed && c.cancelWarpPreparation(),"cancel a pending warp job");waitForWarp(c);
    require(!rig->engine.arrangementPreparing.load() && lastStatus.containsIgnoreCase("cancelled") && !c.timeline().find(id)->warp.empty(),"cancellation keeps editable markers, reports its result and releases transport gate");
    require(c.retryWarpPreparation(),"retry cache preparation");waitForWarp(c);
    require(lastStatus=="Warped audio ready","rebuild recovers a cancelled cache");
    c.auditionTempo(130);require(rig->engine.arrangementPreparing.load(),"base tempo drag gates playback before its commit");
    c.auditionTempo(120);alien::command::setProjectTempo(c,120);waitForWarp(c);
    require(!rig->engine.arrangementPreparing.load(),"returning a tempo drag to its starting value cannot strand transport preparation");
    require(alien::command::CommandEngine(c).execute(alien::command::SetTempo{100}).changed && c.isBusy(),"base tempo commit invalidates prepared warp audio");waitForWarp(c);
    rig->engine.arrangementMailbox.consume();
    const auto* changed=rig->engine.arrangementMailbox.current();const auto* savedRegion=c.timeline().find(id);
    const timeline::TempoMap changedTempo{c.timeline().tempoChanges,100};
    const auto expectedFrames=static_cast<std::size_t>(std::ceil(changedTempo.secondsBetween(savedRegion->start,savedRegion->end())*8000));
    require(changed->clipFor(*changed->timeline.find(id),2).audio->frames==expectedFrames,"prepared cache duration uses changed project tempo before the first Song tempo event");
    // The transport's control over warped audio: a drag gates playback and is no edit until its release.
    {
        const auto dragLabel=c.undoLabel();
        c.auditionTempo(130);
        require(rig->engine.arrangementPreparing.load() && !rig->engine.playing.load() && c.document().bpm==100 && !c.isBusy() && c.undoLabel()==dragLabel,"a tempo drag gates playback before its release");
        require(alien::command::setProjectTempo(c,100).ok && c.undoLabel()==dragLabel && rig->engine.bpm.load()==100,"a drag returning to its start is no edit");waitForWarp(c);
        require(!rig->engine.arrangementPreparing.load(),"and cannot strand transport preparation");
        c.auditionTempo(110);
        require(alien::command::setProjectTempo(c,110).changed && c.isBusy() && rig->engine.arrangementPreparing.load(),"its release prepares warped audio for the new tempo");waitForWarp(c);
        require(!rig->engine.arrangementPreparing.load() && c.undoLabel()=="Change tempo" && c.undo(),"and is one Undo step");waitForWarp(c);
        rig->engine.recording.phase.store(alien::RecordControls::recording);
        alien::command::CommandEngine commands(c);
        require(!commands.execute(alien::command::SetTempo{111}).ok && !commands.execute(alien::command::SetMeterChange{0,3,4}).ok && c.document().bpm==100,"warped audio refuses tempo and time signature edits while recording");
        const auto loop=c.timeline();
        const auto loopEdit=commands.execute(alien::command::SetSongLoop{loop.loopStart,loop.loopEnd,!loop.loopEnabled});
        require(!loopEdit.ok && loopEdit.error.contains("loop") && c.timeline().loopEnabled==loop.loopEnabled,"and the loop, which changes playback too");
        require(commands.execute(alien::command::SetSongLoop{loop.loopStart,loop.loopEnd,loop.loopEnabled}).ok,"an unchanged loop is no edit rather than a refusal");
        const auto lengthEdit=commands.execute(alien::command::SetSongLength{loop.lengthBars+1});
        require(!lengthEdit.ok && lengthEdit.error.contains("song length") && c.timeline().lengthBars==loop.lengthBars,"and the song length");
        require(commands.execute(alien::command::SetSongLength{loop.lengthBars}).ok,"an unchanged length is no edit rather than a refusal");
        const auto clipEdit=commands.execute(alien::command::SetSongClipsMuted{{id},!c.timeline().find(id)->muted});
        require(!clipEdit.ok && clipEdit.error.contains("Stop recording") && !c.timeline().find(id)->muted,"and Song clip edits that change playback");
        require(commands.execute(alien::command::SetSongClipsMuted{{id},false}).ok,"an unchanged clip edit is no edit rather than a refusal");
        c.auditionTempo(111);
        require(rig->engine.bpm.load()==100,"and a drag while recording");
        rig->engine.recording.phase.store(alien::RecordControls::idle);
    }
    require(alien::command::CommandEngine(c).execute(alien::command::SetTempo{120}).changed,"restore base tempo");waitForWarp(c);
    const auto publications=rig->engine.arrangementMailbox.publishedCount();
    require(c.retryWarpPreparation(),"prepare concurrent-edit fixture");
    // A note edit while warp is being prepared waits like every other command, so the prepared song cannot go stale.
    const auto kept=c.document().clip(0,0).notes();auto notes=kept;notes.add(77,12,1);
    const auto during=alien::command::CommandEngine(c).execute(alien::test::notes(0,0,notes));
    require(!during.ok && during.error.contains("busy") && alien::samePianoRollPattern(c.document().clip(0,0).notes(),kept),"a note edit during warp preparation is refused");
    waitForWarp(c);rig->engine.arrangementMailbox.consume();
    require(rig->engine.arrangementMailbox.publishedCount()==publications+1 && rig->engine.arrangementMailbox.current()->clips[0][0].pattern->notes.size()==kept.notes.size(),
        "the prepared song is published once, with the notes it was prepared from");
    rig->engine.recording.phase.store(RecordControls::recording);
    require(!alien::command::CommandEngine(c).batch({alien::command::AddSongWarpMarker{id,bar/2}}, "Recording warp edit").changed,"warp edits refuse during count-in or recording");
    rig->engine.recording.phase.store(RecordControls::idle);
    require(alien::command::CommandEngine(c).batch({alien::command::AddSongWarpMarker{id,bar}}, "Snapshot warp anchor").changed,"preview includes an interior warp handle");waitForWarp(c);rig->view.refresh();
    const auto* directory=std::getenv("ALIEN_SNAPSHOT_DIR");
    writePng(rig->view.createComponentSnapshot(rig->view.getLocalBounds()),directory,"timeline-warp.png");
    c.onProjectStatus={};
    std::cout << "PASS: warp menus, actual marker drag, undo/redo, tempo re-render and busy state\n";
}

