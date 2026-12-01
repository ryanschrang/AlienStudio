#pragma once
// T2-03: compare the mix before and after Master FX at matched loudness. The level change is the difference between
// the two meters; while comparing, the mix before Master FX is heard at that level, gliding to it; nothing allocates.
static void masterCompareTests() {
    using alien::MasterCompare;
    require(MasterCompare::matchFor(-10.0f, -16.0f) == 6.0f && MasterCompare::matchFor(-16.0f, -10.0f) == -6.0f, "the match is the loudness difference");
    require(MasterCompare::matchFor(0.0f, -40.0f) == 24.0f && MasterCompare::matchFor(-60.0f, 0.0f) == -24.0f, "within +-24 dB");
    require(MasterCompare::matchFor(alien::LiveLoudness::none, -16.0f) == 0.0f, "no change until both meters read");

    // A chain that doubles the level (+6 dB): before it, a -20 dBFS 1 kHz sine.
    auto compare = std::make_unique<MasterCompare>();
    compare->prepare(48000.0);
    auto after = std::make_unique<alien::LiveLoudness>(); after->prepare(48000.0);
    std::array<float, 512> left{}, right{};
    std::size_t at = 0;
    double worst = 0.0;
    bool allocated = false;
    const auto block = [&](bool measure) {
        for (std::size_t i = 0; i < left.size(); ++i, ++at)
            left[i] = right[i] = 0.1f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 1000.0 * static_cast<double>(at) / 48000.0));
        compare->capture(left.data(), right.data(), 512);
        const auto before = allocationCount;
        for (int i = 0; i < 512; ++i) {
            const float post = 2.0f * left[static_cast<std::size_t>(i)];
            after->push(post, post);
            const auto heard = compare->heard(i, post, post, 1.0f);
            if (measure) worst = std::max(worst, static_cast<double>(std::abs(heard[0] - post)));
        }
        allocated = allocated || allocationCount != before;
    };
    for (int b = 0; b < 400; ++b) block(false);   // about 4 s, for the short-term meters
    require(std::abs(compare->before().shortTerm() + 20.0f) < 0.3f, "the mix before Master FX is measured (-20 LUFS)");
    const float match = MasterCompare::matchFor(after->shortTerm(), compare->before().shortTerm());
    require(std::abs(match - 6.02f) < 0.1f, "the chain adds about 6 dB");
    worst = 0.0; block(true);
    require(worst == 0.0, "not comparing, the mix after Master FX is heard untouched");
    compare->setMatchDb(match);
    compare->comparing.store(true);
    for (int b = 0; b < 30; ++b) block(false);   // the 50 ms glide, and then some
    worst = 0.0; block(true);
    require(worst < 0.003, "comparing, the mix before Master FX is heard at the loudness after them");
    require(!allocated, "comparing allocates nothing on the audio thread");
    compare->setMatchDb(99.0f);
    require(compare->matchDbNow() == MasterCompare::maxMatchDb, "a match past 24 dB is held at 24");

    // Through the engine: comparing a silent mix stays silent and allocates nothing; the Master meter keeps measuring.
    {
        OfflineEngine offline;
        auto& e = offline.engine;
        e.masterCompare.comparing.store(true);
        e.masterCompare.setMatchDb(6.0f);
        const auto before = allocationCount;
        require(offline.render(4096) == 0.0 && allocationCount == before, "comparing a silent mix is silent and allocates nothing");
        e.masterCompare.comparing.store(false);
    }
    std::cout << "PASS: compare without Master FX at matched loudness" << std::endl;
}
