#pragma once
// QA-04: the reference projects with the features their files do not use, added through CommandEngine as the app
// adds them. Included by ReferenceProjectRegressionTests.cpp after its helpers. Each project is checked the same
// ways: the live engine against the export, a render at another block size, and a save and reopen.
namespace {
namespace cmd = alien::command;
constexpr std::int64_t barTicks = 4 * alien::timeline::ticksPerBeat;
constexpr std::int64_t shortSong = 2 * barTicks;   // every render here is two bars, to keep the Debug run short

void run(Session& session, const cmd::Command& command, const char* what) {
    const auto result = cmd::CommandEngine(*session.controller).execute(command);
    require(result.ok && result.changed, juce::String(what) + ": " + result.error);
    session.waitIdle(what);
}

PluginState stockDevice(int index) {
    return {stock::describe(stock::catalog[static_cast<std::size_t>(index)]).createXml()->toString(), {}};
}

// An engine at `rate` with the project's devices loaded, as playing and Export load them.
std::unique_ptr<PluginHost> loadDevices(ToneEngine& engine, const ProjectController& controller, double rate, bool master, int onlyTrack = -1) {
    const auto& doc = controller.document();
    std::vector<PluginRackState> racks(static_cast<std::size_t>(doc.trackCount()));
    for (int t = 0; t < doc.trackCount(); ++t)
        if ((onlyTrack < 0 || t == onlyTrack) && !doc.tracks[static_cast<std::size_t>(t)].settings.frozen())
            racks[static_cast<std::size_t>(t)] = doc.tracks[static_cast<std::size_t>(t)].plugins;
    auto host = std::make_unique<PluginHost>(*engine.plugins);
    const auto errors = onlyTrack >= 0 ? host->restore(racks, {}, rate)
        : host->restore(racks, master ? doc.masterPlugins : PluginRackState{}, controller.returnRacks(), controller.busRacks(), rate);
    require(errors.isEmpty(), "the project's devices load: " + errors);
    return host;
}

// Export, freeze and stems, as the app runs them: a fresh engine with the devices prepared on this thread.
void render(const Session& session, const juce::File& target, WavExportOptions options) {
    const auto& doc = session.controller->document();
    const auto rate = static_cast<double>(options.file.sampleRate);
    auto song = session.song();
    auto project = std::make_unique<SessionProjectData>(toProjectData(doc));
    std::vector<std::shared_ptr<const SessionAudioClip>> keepAlive;
    options.rackClips = session.controller->rackClipsForExport(keepAlive);
    DrumSamplePointers drums{};
    for (int t = 0; t < doc.trackCount(); ++t)
        for (int p = 0; p < drumPadCount; ++p) drums[t][p] = doc.tracks[t].drumAssets[p].get();
    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(rate);
    options.masterEffects = !options.stems && !options.consolidate;
    const auto host = loadDevices(*engine, *session.controller, rate, options.masterEffects, options.freezeTrack);
    std::atomic<bool> never{false};
    juce::String error;
    require(exportArrangementWav(target, *project, *song, drums, never, error, engine.get(), options), "export: " + error);
}

Audio readWav(const juce::File& file, double rate) {
    std::unique_ptr<juce::AudioFormatReader> reader(juce::WavAudioFormat().createReaderFor(file.createInputStream().release(), true));
    require(reader != nullptr && reader->sampleRate == rate && reader->numChannels == 2, file.getFileName() + " reads back");
    juce::AudioBuffer<float> samples(2, static_cast<int>(reader->lengthInSamples));
    require(reader->read(&samples, 0, samples.getNumSamples(), 0, true, true), file.getFileName() + " is read whole");
    const auto* left = samples.getReadPointer(0);
    const auto* right = samples.getReadPointer(1);
    return {{left, left + samples.getNumSamples()}, {right, right + samples.getNumSamples()}};
}

Audio renderSong(const Session& session, int rate = 48000, int blockFrames = 512) {
    const juce::TemporaryFile target(".wav");
    WavExportOptions options;
    options.toTick = shortSong;
    options.blockFrames = blockFrames;
    options.file.sampleRate = rate;
    render(session, target.getFile(), options);
    return readWav(target.getFile(), rate);
}

// The first two bars, played by the session's own engine from the song the controller publishes, against the export.
// Disk-streamed audio (a warped clip plays from a cache file) is read on this thread, as the export reads it. A
// device's engine reads it on another thread, and such a clip that starts where Play was pressed begins only once
// its audio has arrived, faded in: the first block or more is missing. This check does not cover that.
// An engine that has already played, and is prepared again, must play the same as a fresh one.
void liveMatches(Session& session, const juce::String& name, const Audio& exported, int rate = 48000) {
    auto& engine = *session.engine;
    engine.playing.store(false);
    engine.renderStreamsDeterministically();
    engine.prepare(rate);
    const auto host = loadDevices(engine, *session.controller, rate, true);
    session.controller->publishArrangement();
    session.waitIdle("preparing " + name);
    engine.recording.metronome.store(false);
    engine.patternMode.store(2);
    engine.timelineSeek.store(0);
    engine.playing.store(true);
    const auto latency = static_cast<std::size_t>(engine.plugins->latencySamples());
    const auto frames = static_cast<std::size_t>(exportFrameCount(session.controller->document().timeline.tempoMap(), 0, shortSong, rate));
    require(exported.frames() >= frames, name + ": the export holds both bars");
    const auto live = play(engine, frames + latency, {441, 480, 128, 511});
    const auto worst = std::max(worstDifference(live.left, latency, exported.left, 0, frames),
                                worstDifference(live.right, latency, exported.right, 0, frames));
    require(worst < 3.0e-6, name + ": the live engine plays what was exported; largest difference " + juce::String(worst, 9));
    engine.playing.store(false);
    play(engine, 4096, {512});
}

std::unique_ptr<Session> reopenSaved(Session& session, const juce::File& work, const juce::String& name) {
    const auto file = work.getChildFile(name + ".alienstudio");
    session.save(file);
    const auto text = file.loadFileAsString();
    auto reopened = std::make_unique<Session>();
    reopened->open(file);
    reopened->save(file);
    require(file.loadFileAsString() == text, name + ": saving the reopened project writes the same file");
    return reopened;
}

double difference(const Audio& a, const Audio& b) {   // over the frames both hold
    const auto count = std::min(a.frames(), b.frames());
    return std::max(worstDifference(a.left, 0, b.left, 0, count), worstDifference(a.right, 0, b.right, 0, count));
}

// Production's first two bars with a drum kit track, a Channel Rack pattern, track, return, bus and master
// effects, automation and a tempo change.
void mixedProject(const juce::File& examples, const juce::File& work) {
    Session session;
    session.open(examples.getChildFile("production/Production.alienstudio"));
    std::vector<std::uint32_t> ids;
    for (const auto& region : session.controller->document().timeline.regions) ids.push_back(region.id);
    run(session, cmd::DeleteSongClips{ids}, "clear the Song");
    for (int t = 0; t < 4; ++t) run(session, cmd::PlaceSongClip{t, 0, 0, shortSong}, "place a two-bar clip");

    auto previous = renderSong(session);
    // Each addition has to be heard, or the checks below would pass without covering it.
    const auto heard = [&](const char* what) {
        if (!fullRun) return;
        const auto now = renderSong(session);
        require(difference(now, previous) > 1.0e-3, juce::String(what) + " changes the export");
        previous = now;
    };

    run(session, cmd::SetTrackSound{3, 0, true}, "drum kit track");
    heard("a drum kit");
    const auto wav = examples.getChildFile("recording/Media").findChildFiles(juce::File::findFiles, false, "*.wav");
    require(!wav.isEmpty(), "the recording fixture has audio for a drum sample");
    const auto sample = importSessionAudioClip(wav.getFirst());
    require(sample.clip != nullptr, "the drum sample decodes");
    for (int pad = 0; pad < drumPadCount; ++pad)
        run(session, cmd::LoadDrumSample{3, pad, wav.getFirst().getFullPathName(), sample.clip}, "drum sample");
    heard("drum samples");

    run(session, cmd::AddRackChannel{"kick"}, "rack channel");
    const auto pattern = session.controller->document().channelRack.selectedPattern;
    const int channel = session.controller->document().channelRack.channelCount - 1;
    for (int step = 0; step < 16; step += 4) run(session, cmd::SetRackStep{pattern, channel, step, true}, "rack step");
    run(session, cmd::PlaceSongClip{alien::timeline::rackRowBase, pattern, 0, shortSong}, "rack pattern on the Song");
    heard("a Channel Rack pattern");

    run(session, cmd::InsertDevice{RackStage::track, 0, 0, stockDevice(5)}, "track filter");
    run(session, cmd::InsertDevice{RackStage::track, 0, 1, stockDevice(6)}, "track saturator");
    heard("track effects");
    run(session, cmd::CreateReturn{}, "return");
    run(session, cmd::InsertDevice{RackStage::returnTrack, 0, 0, stockDevice(2)}, "return reverb");
    run(session, cmd::SetTrackSend{0, 0, 0.7}, "send");
    heard("a send into a return");
    run(session, cmd::CreateBus{}, "bus");
    run(session, cmd::InsertDevice{RackStage::bus, 0, 0, stockDevice(3)}, "bus delay");
    run(session, cmd::SetTrackOutput{1, 0}, "track into the bus");
    heard("a bus");

    automation_edit::LaneRef volume;
    volume.track = 0;
    run(session, cmd::AddAutomationPoint{volume, 0, 1.0f, {}}, "automation start");
    run(session, cmd::AddAutomationPoint{volume, barTicks, 0.2f, {}}, "automation end");
    heard("volume automation");
    run(session, cmd::SetTempoChange{barTicks, 90.0}, "tempo change");
    heard("a tempo change");
    std::cout << "PASS: the mixed project is built\n";

    // Stems, before there is a master effect: every file but the track inside the bus sums to the mix before the master.
    {
        const auto folder = work.getChildFile("stems");
        WavExportOptions stems;
        stems.stems = true;
        stems.toTick = shortSong;
        render(session, folder, stems);
        const juce::TemporaryFile target(".wav");
        WavExportOptions mixOnly;
        mixOnly.consolidate = true;
        mixOnly.toTick = shortSong;
        render(session, target.getFile(), mixOnly);
        const auto mix = readWav(target.getFile(), 48000.0);
        Audio sum{std::vector<float>(mix.frames()), std::vector<float>(mix.frames())};
        int summed = 0;
        for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.wav")) {
            const auto stem = readWav(file, 48000.0);
            require(stem.frames() >= mix.frames(), file.getFileName() + " is as long as the mix");
            if (file.getFileName().contains("(into ")) continue;
            ++summed;
            for (std::size_t i = 0; i < mix.frames(); ++i) { sum.left[i] += stem.left[i]; sum.right[i] += stem.right[i]; }
        }
        const auto& doc = session.controller->document();   // the other tracks, the bus, every return and the rack
        const int expected = doc.trackCount() - 1 + 2
            + static_cast<int>(std::count_if(doc.returns.begin(), doc.returns.end(), [](const auto& r) { return r.used; }));
        require(summed == expected, juce::String(expected) + " stems are summed, not " + juce::String(summed));
        const auto worst = worstDifference(sum, mix);
        require(worst < 1.0e-5, "the stems sum to the mix before the master; largest difference " + juce::String(worst, 9));
        std::cout << "PASS: stems sum to the mix\n";
    }

    run(session, cmd::InsertDevice{RackStage::master, 0, 0, stockDevice(1)}, "master compressor");
    const auto mixed = renderSong(session);
    require(worstDifference(renderSong(session, 48000, 113), mixed) == 0.0, "mixed project: the export does not depend on the render block size");
    liveMatches(session, "mixed project", mixed);
    liveMatches(session, "mixed project, on an engine that has played", mixed);
    std::cout << "PASS: the mixed project plays live as it exports\n";
    auto reopened = reopenSaved(session, work, "mixed");
    const auto after = renderSong(*reopened);
    require(worstDifference(after, mixed) == 0.0, "mixed project sounds the same saved and reopened; largest difference "
            + juce::String(worstDifference(after, mixed), 9));
    std::cout << "PASS: the mixed project survives save and load\n";

    for (const int rate : fullRun ? std::vector<int>{44100, 96000} : std::vector<int>{44100}) {
        const auto other = renderSong(*reopened, rate);
        const auto expected = static_cast<double>(mixed.frames()) * rate / 48000.0;
        require(std::abs(static_cast<double>(other.frames()) - expected) < rate * 0.05,
                juce::String(rate) + " Hz exports the same length of time, not " + juce::String(static_cast<juce::int64>(other.frames())) + " frames");
        const auto at48 = fingerprint(mixed, 4), atRate = fingerprint(other, 4);
        for (std::size_t w = 0; w < at48.size(); ++w)
            require(std::abs(at48[w].left - atRate[w].left) < 1.5, juce::String(rate) + " Hz, quarter " + juce::String(static_cast<int>(w))
                    + ": " + juce::String(atRate[w].left, 2) + " dB against " + juce::String(at48[w].left, 2) + " at 48 kHz");
        Session fresh;
        fresh.open(work.getChildFile("mixed.alienstudio"));
        liveMatches(fresh, "mixed project at " + juce::String(rate) + " Hz", other, rate);
        std::cout << "PASS: the mixed project at " << rate << " Hz\n";
    }

    // Freeze the track with effects, a send and automation: the frozen Song sounds as before, and Unfreeze restores it.
    {
        auto& s = *reopened;
        s.engine->prepare(sampleRate);
        const auto before = renderSong(s);
        const auto file = work.getChildFile("Freeze.wav");
        WavExportOptions freeze;
        freeze.freezeTrack = 0;
        freeze.toTick = s.controller->freezeEndTick(0);
        const auto target = alien::freeze_edit::capture(s.controller->document(), 0);
        render(s, file, freeze);
        const auto audio = importSessionAudioClip(file);
        require(audio.clip != nullptr, "the freeze render decodes: " + audio.error);
        run(s, cmd::FreezeTrack{target, file, audio.clip}, "freeze");
        const auto frozen = renderSong(s);
        // Known defect (reported with QA-04): with Alien Saturator on the track, the frozen track differs from the
        // unfrozen one by up to about 0.002 in the first two seconds; without the saturator the two are identical.
        // The bound keeps it from growing. Make the first check as strict as the second when it is fixed.
        constexpr std::size_t settled = 120000;   // 2.5 s
        const auto frames = std::min(frozen.frames(), before.frames());
        require(frames > settled, "the render is long enough to check after the start");
        const auto early = difference(frozen, before);
        const auto late = std::max(worstDifference(frozen.left, settled, before.left, settled, frames - settled),
                                   worstDifference(frozen.right, settled, before.right, settled, frames - settled));
        require(early < 3.0e-3, "a frozen track starts as it did, but for the known saturator difference: " + juce::String(early, 9));
        require(late < 1.0e-5, "a frozen track sounds as it did; largest difference " + juce::String(late, 9));
        auto again = reopenSaved(s, work, "frozen");
        require(worstDifference(renderSong(*again), frozen) == 0.0, "the frozen project sounds the same saved and reopened");
        run(*again, cmd::UnfreezeTrack{0}, "unfreeze");
        require(difference(renderSong(*again), before) == 0.0, "unfreezing restores the track's sound");
        std::cout << "PASS: freeze and unfreeze\n";
    }
}

// The recording project's audio clips warped, and the tempo changed under them.
void warpedProject(const juce::File& examples, const juce::File& work) {
    const auto folder = work.getChildFile("warp-source");
    require(examples.getChildFile("recording").copyDirectoryTo(folder), "copy the recording fixture");
    Session session;
    session.open(folder.getChildFile("MultitrackReference.alienstudio"));
    const auto plain = renderSong(session);
    std::uint32_t clip = 0;
    for (const auto& region : session.controller->document().timeline.regions)
        if (region.row == 0) { clip = region.id; break; }
    require(clip != 0, "the recording project has an audio clip on its first track");
    const auto markers = session.controller->fittedWarp(clip);
    require(markers.has_value(), "the clip can be warped");
    run(session, cmd::SetSongClipWarp{clip, *markers}, "warp the clip");
    run(session, cmd::AddSongWarpMarker{clip, alien::timeline::ticksPerBeat}, "warp marker");
    run(session, cmd::MoveSongWarpMarker{clip, 1, alien::timeline::ticksPerBeat * 3 / 2}, "move the warp marker");
    run(session, cmd::SetTempo{104.0}, "change the tempo under warped audio");
    const auto warped = renderSong(session);
    require(difference(warped, plain) > 1.0e-3, "warping changes the export");
    require(worstDifference(renderSong(session, 48000, 113), warped) == 0.0, "warped: the export does not depend on the render block size");
    liveMatches(session, "warped project", warped);
    auto reopened = reopenSaved(session, folder, "warped");
    require(worstDifference(renderSong(*reopened), warped) == 0.0, "warped project sounds the same saved and reopened");
    std::cout << "PASS: warped audio exports, plays live and reopens the same\n";
}

// Session scene launching on the live engine: each scene plays what the same scene laid out on the Song exports.
void sceneLaunching(const juce::File& examples) {
    Session session;
    session.open(examples.getChildFile("live/LivePerformance.alienstudio"));
    require(session.controller->setLaunchQuantization(16), "launch on the bar");
    session.waitIdle("launch quantization");
    const auto song = exportSong(session);
    constexpr std::size_t bar = 90000;   // one bar at 128 BPM
    auto& engine = *session.engine;
    engine.prepare(sampleRate);
    engine.recording.metronome.store(false);
    engine.patternMode.store(1);   // the Session
    session.controller->launchScene(0);
    engine.playing.store(true);
    const auto first = play(engine, 4 * bar - bar / 2, {512});
    const auto opening = std::max(worstDifference(first.left, 0, song.left, 0, first.frames()),
                                  worstDifference(first.right, 0, song.right, 0, first.frames()));
    require(opening < 1.0e-4, "a launched scene plays as it does on the Song; largest difference " + juce::String(opening, 9));
    session.controller->launchScene(1);   // half a bar before the boundary the launch waits for
    const auto rest = play(engine, bar / 2 + 4 * bar, {512});
    // From a bar after the launch, when the first scene's releases have ended.
    const auto from = bar / 2 + bar, count = 3 * bar;
    const auto switched = std::max(worstDifference(rest.left, from, song.left, 5 * bar, count),
                                   worstDifference(rest.right, from, song.right, 5 * bar, count));
    require(switched < 1.0e-4, "the next scene takes over at the bar; largest difference " + juce::String(switched, 9));
    session.controller->stopAllTracks();
    play(engine, 4 * bar, {512});
    const auto after = play(engine, bar, {512});
    require(fingerprint(after, 1).front().peak < -90.0, "stopping every track ends in silence");
    std::cout << "PASS: Session scenes launch, follow on and stop\n";
}

void featureChecks(const juce::File& examples, const juce::File& work) {
    sceneLaunching(examples);
    warpedProject(examples, work);
    mixedProject(examples, work);
}
}   // namespace
