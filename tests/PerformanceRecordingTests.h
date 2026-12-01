#pragma once
// Record to Song (T2-05): what each Session track plays is noted on the launch boundaries, and placed in the Song as
// clips of the Session cells, after what the Song holds, as one Undo step.
static void performanceRecordingChecks() {
    namespace perf = alien::performance;
    using Take = perf::Take;
    {
        perf::Recorder r;
        r.observe({0}, 1.0, 16);
        require(!r.active() && r.finish(2.0).empty(), "nothing is noted before recording begins");
        r.begin();
        r.observe({0, -1}, 0.1, 16);       // track 1 plays scene 1 when the transport starts
        r.observe({1, 2}, 4.05, 16);       // on bar 2 track 1 moves to scene 2 and track 2 starts scene 3
        r.observe({1, 2}, 6.0, 16);
        r.observe({1, -1}, 8.02, 16);      // on bar 3 track 2 stops
        const auto takes = r.finish(10.5);
        require(!r.active(), "finishing stops recording");
        require(takes == std::vector<Take>{{0, 0, 0.0, 4.0}, {0, 1, 4.0, 10.5}, {1, 2, 4.0, 8.0}},
                "each stretch a track played one scene is a take, on the bar it was launched on");
    }
    {
        perf::Recorder r; r.begin();
        r.observe({0}, 5.3, 4);            // recording begins mid-bar: the performance starts on that bar
        r.observe({1}, 6.3, 4);            // beat launches: the change lands on beat 6
        const auto takes = r.finish(7.0);
        require(takes == std::vector<Take>{{0, 0, 0.0, 2.0}, {0, 1, 2.0, 3.0}}, "times count from the bar recording began on, beats with beat launches");
    }
    {
        perf::Recorder r; r.begin();
        r.observe({-1, -1}, 0.0, 16);
        require(r.finish(8.0).empty(), "silence records nothing");
    }

    // Through the controller: it reads what the engine says each track plays, and the takes land in the Song.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& d = c.document();
    require(d.trackCount() >= 2 && d.sceneCount() >= 3, "two tracks and three scenes");
    require(commands.execute(cmd::PlaceSongClip{0, 0, 0, 2 * alien::timeline::ticksPerBar}).changed, "the Song already holds two bars");
    const auto start = cmd::performanceStart(d);
    require(start == 2 * alien::timeline::ticksPerBar, "a performance goes after what the Song holds, on the next bar");
    c.markAsNewBaseline();
    const auto regionsBefore = d.timeline.regions.size();
    const auto tell = [&](int track0, int track1, double beat) {
        engine->activePianoRollClip[0].store(track0); engine->activePianoRollClip[1].store(track1);
        engine->sessionBeat.store(beat);
        c.observePerformance();
    };
    engine->patternMode.store(1);   // Session
    c.startPerformance();
    require(c.performanceRecording() && !c.performanceHeard(), "recording waits for the transport");
    engine->sessionBeat.store(-1.0); c.observePerformance();
    tell(1, -1, 0.05);
    tell(1, -1, 2.0);
    tell(2, 0, 4.1);
    require(c.performanceHeard(), "the transport has played");
    tell(2, 0, 7.9);
    const auto takes = c.finishPerformance();
    require(!c.performanceRecording() && takes.size() == 3, "three takes");
    const auto result = cmd::recordPerformanceToSong(c, takes);
    require(result.ok && result.changed && c.undoLabel() == "Record performance to Song", "they are placed as one named Undo step");
    require(d.timeline.regions.size() == regionsBefore + 3, "three Song clips");
    const auto has = [&](int row, int source, std::int64_t at, std::int64_t length) {
        return std::any_of(d.timeline.regions.begin(), d.timeline.regions.end(), [&](const alien::timeline::Region& r) {
            return r.row == row && r.source == source && r.start == at && r.length == length; });
    };
    const auto bar = alien::timeline::ticksPerBar, beat = alien::timeline::ticksPerBeat;
    require(has(0, 1, start, bar) && has(0, 2, start + bar, static_cast<std::int64_t>(std::llround(3.9 * static_cast<double>(beat))))
            && has(1, 0, start + bar, static_cast<std::int64_t>(std::llround(3.9 * static_cast<double>(beat)))),
            "each take plays its Session cell from where it was launched, for as long as it played");
    require(c.undo() && d.timeline.regions.size() == regionsBefore, "one Undo removes them");
    require(cmd::recordPerformanceToSong(c, {}).ok, "an empty performance is not an error");
    std::cout << "PASS: Record to Song" << std::endl;
}
