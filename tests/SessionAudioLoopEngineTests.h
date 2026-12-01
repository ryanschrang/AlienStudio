#pragma once
// T2-05: a Session audio clip launched to loop plays over and over; one launched to play once stops at its end.
static void sessionAudioLoopEngineTests() {
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = 48000; clip->channels = 1; clip->frames = 1000; clip->left.assign(1000, 0.25f); clip->buildWaveform();
    for (const bool loop : {false, true}) {
        OfflineEngine offline;
        auto& e = offline.engine;
        e.patternMode.store(1);
        e.requestedPianoRollClip[0].store(0);
        alien::SessionClipLaunch launch;
        launch.audio = clip.get(); launch.clipIndex = 0; launch.loop = loop;
        require(e.pianoRollLaunches[0].publish(launch), "publish the Session audio clip");
        e.playing.store(true);
        const double first = offline.render(1024);
        const auto before = allocationCount;
        const double later = offline.render(8192);
        require(first > 1.0, "the clip sounds from its launch");
        if (loop) require(later > 10.0 && allocationCount == before, "a looping clip plays on past its end, allocating nothing");
        else require(later == 0.0, "a clip that plays once is silent after its end");
    }
    std::cout << "PASS: Session audio clips loop when asked" << std::endl;
}
