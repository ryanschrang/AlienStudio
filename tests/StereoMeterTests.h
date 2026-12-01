#pragma once
// T2-03: the Master stereo meter. Mono reads +1 and 0% wide; opposite channels -1 and 100%; unrelated noise near 0;
// one side louder shows its balance; silence shows nothing; nothing allocates; the engine feeds it.
static void stereoMeterTests() {
    using alien::StereoMeter;
    const double rate = 48000.0;
    const auto run = [&](auto&& sample) {
        StereoMeter meter; meter.prepare(rate);
        for (int i = 0; i < static_cast<int>(rate * 0.3) * 2; ++i) { const auto [l, r] = sample(i); meter.push(l, r); }
        return std::array<float, 3>{meter.correlation(), meter.width(), meter.balanceDb()};
    };
    const auto sine = [&](int i) { return static_cast<float>(std::sin(2.0 * 3.141592653589793 * 440.0 * i / rate)); };
    const auto mono = run([&](int i) { return std::pair<float, float>{0.5f * sine(i), 0.5f * sine(i)}; });
    require(std::abs(mono[0] - 1.0f) < 1e-4f && mono[1] < 1e-4f && std::abs(mono[2]) < 1e-3f, "mono reads +1, 0% wide, centred");
    const auto opposite = run([&](int i) { return std::pair<float, float>{0.5f * sine(i), -0.5f * sine(i)}; });
    require(std::abs(opposite[0] + 1.0f) < 1e-4f && std::abs(opposite[1] - 1.0f) < 1e-4f, "opposite channels read -1 and 100% wide");
    std::uint32_t seed = 1;
    const auto noise = [&] { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 8388608.0f - 1.0f; };
    const auto unrelated = run([&](int) { return std::pair<float, float>{0.3f * noise(), 0.3f * noise()}; });
    require(std::abs(unrelated[0]) < 0.05f && std::abs(unrelated[1] - 0.5f) < 0.05f, "unrelated channels read about 0, half side");
    const auto left = run([&](int i) { return std::pair<float, float>{0.5f * sine(i), 0.25f * sine(i)}; });
    require(std::abs(left[2] - 6.02f) < 0.05f && std::abs(left[0] - 1.0f) < 1e-4f, "a left twice as loud reads +6 dB left, still correlated");
    const auto oneSide = run([&](int i) { return std::pair<float, float>{0.5f * sine(i), 0.0f}; });
    require(oneSide[0] == 0.0f && std::abs(oneSide[1] - 0.5f) < 1e-4f && oneSide[2] == 60.0f, "one silent side has no correlation and full balance");
    const auto silent = run([](int) { return std::pair<float, float>{0.0f, 0.0f}; });
    require(std::isnan(silent[0]) && std::isnan(silent[1]) && std::isnan(silent[2]), "silence shows nothing");
    {
        StereoMeter meter; meter.prepare(rate);
        const auto before = allocationCount;
        for (int i = 0; i < 48000; ++i) meter.push(0.5f * sine(i), 0.4f * sine(i));
        require(allocationCount == before && std::isfinite(meter.correlation()), "metering stereo allocates nothing");
    }
    {
        alien::SessionAudioClip tone;
        tone.sampleRate = 48000; tone.channels = 1; tone.frames = 48000 * 4; tone.left.resize(tone.frames);
        for (std::size_t i = 0; i < tone.frames; ++i) tone.left[i] = 0.3f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 440.0 * static_cast<double>(i) / 48000.0));
        tone.buildWaveform();
        OfflineEngine offline;
        auto& e = offline.engine;
        e.tracks[0].instrument.store(1);
        e.drumKits[0].samples[0].store(&tone);
        e.patternMode.store(1); e.playing.store(true);
        e.pianoRollNotes[0].publish(heldPattern(36));
        offline.render(48000);
        require(std::isfinite(e.masterStereo.correlation()) && e.masterStereo.correlation() > 0.9f, "the engine meters the Master output's stereo picture");
    }
    std::cout << "PASS: the Master stereo meter reads correlation, width and balance without allocating" << std::endl;
}
