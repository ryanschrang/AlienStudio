#pragma once
// T2-03: the Master spectrum. A full-scale sine reads 0 dB in its band and the rest stays far below; levels scale in
// dB; two tones show two peaks; silence is the floor; the tap keeps the latest samples in order without allocating;
// the engine feeds it what the Master output plays.
#include "SpectrumAnalyser.h"

static std::vector<float> spectrumTone(const std::vector<std::pair<double, float>>& tones, double rate) {
    std::vector<float> samples(alien::spectrum::fftSize);
    for (int i = 0; i < alien::spectrum::fftSize; ++i)
        for (const auto& [frequency, amplitude] : tones)
            samples[static_cast<std::size_t>(i)] += amplitude * static_cast<float>(std::sin(2.0 * 3.141592653589793 * frequency * i / rate));
    return samples;
}
static float bandAt(const alien::spectrum::Bands& bands, double hz) {
    std::size_t best = 0;
    for (std::size_t i = 0; i < bands.frequency.size(); ++i)
        if (std::abs(std::log(bands.frequency[i] / hz)) < std::abs(std::log(bands.frequency[best] / hz))) best = i;
    return bands.db[best];
}

static void spectrumTests() {
    namespace sp = alien::spectrum;
    const auto centres = sp::bandCentres();
    require(centres.size() == 61 && centres.front() == 20.0f && std::abs(centres.back() - 20480.0f) < 0.5f, "61 bands, 1/6 octave apart, from 20 Hz past 20 kHz");
    const double rate = 48000.0, binCentred = rate * 85.0 / sp::fftSize;   // about 996 Hz, exactly on a bin
    const auto full = sp::analyse(spectrumTone({{binCentred, 1.0f}}, rate).data(), rate);
    require(full.db.size() == centres.size() && std::abs(bandAt(full, binCentred)) < 0.1f, "a full-scale sine reads 0 dB in its band");
    require(bandAt(full, 100.0) < -60.0f && bandAt(full, 10000.0) < -60.0f, "bands far from the tone stay far below it");
    const auto quiet = sp::analyse(spectrumTone({{binCentred, 0.1f}}, rate).data(), rate);
    require(std::abs(bandAt(quiet, binCentred) + 20.0f) < 0.1f, "a sine at -20 dBFS reads -20 dB");
    const auto two = sp::analyse(spectrumTone({{rate * 17.0 / sp::fftSize, 0.5f}, {rate * 427.0 / sp::fftSize, 0.25f}}, rate).data(), rate);
    require(std::abs(bandAt(two, rate * 17.0 / sp::fftSize) + 6.02f) < 0.2f && std::abs(bandAt(two, rate * 427.0 / sp::fftSize) + 12.04f) < 0.2f
            && bandAt(two, 1000.0) < -50.0f, "two tones show two peaks at their levels");
    std::vector<float> silence(sp::fftSize, 0.0f);
    const auto none = sp::analyse(silence.data(), rate);
    require(std::all_of(none.db.begin(), none.db.end(), [](float db) { return db == sp::floorDb; }), "silence is the floor everywhere");
    const auto low = sp::analyse(spectrumTone({{rate * 2.0 / sp::fftSize, 1.0f}}, rate).data(), rate);   // about 23 Hz, narrower bands than a bin
    require(bandAt(low, rate * 2.0 / sp::fftSize) > -3.0f, "a low tone shows in bands narrower than a bin");

    // Tonal balance: averages by power; a recording's average shows what it plays and for how long; a shift moves it.
    {
        sp::Average average;
        require(average.empty(), "a new average is empty");
        sp::Bands a = full, b = full;
        for (auto& v : a.db) v = -10.0f;
        for (auto& v : b.db) v = -20.0f;
        average.add(a); average.add(b);
        const auto mean = average.result();
        require(average.count() == 2 && std::abs(mean.db[10] - static_cast<float>(10.0 * std::log10((0.1 + 0.01) / 2.0))) < 1e-4f,
                "the average is taken by power, not by dB");
        average.clear();
        require(average.empty() && average.result().db.empty(), "clearing starts again");

        const double low = rate * 17.0 / sp::fftSize, high = rate * 427.0 / sp::fftSize;
        std::vector<float> song(static_cast<std::size_t>(rate * 4));
        for (std::size_t i = 0; i < song.size(); ++i)
            song[i] = static_cast<float>(std::sin(2.0 * 3.141592653589793 * (i < song.size() / 2 ? low : high) * static_cast<double>(i) / rate));
        const auto balance = sp::averageOf(song.data(), nullptr, song.size(), rate);
        require(balance.db.size() == centres.size() && std::abs(bandAt(balance, low) + 3.0f) < 0.6f && std::abs(bandAt(balance, high) + 3.0f) < 0.6f,
                "a song that plays each tone half the time shows both about 3 dB down");
        require(bandAt(balance, 1000.0) < -40.0f, "and little where it plays nothing");
        require(sp::averageOf(song.data(), nullptr, 100, rate).db.empty(), "a recording shorter than one window has no average");
        const auto louder = sp::shifted(balance, 6.0f);
        require(std::abs(bandAt(louder, low) - bandAt(balance, low) - 6.0f) < 1e-4f && sp::shifted(none, 6.0f).db.front() == sp::floorDb,
                "a shift moves every band but the floor");
    }

    // The tap: the latest samples in order, none until there are enough, no allocation.
    {
        sp::Tap tap;
        std::vector<float> out(sp::fftSize);
        require(!tap.latest(out.data(), sp::fftSize), "nothing to show before enough samples");
        const auto before = allocationCount;
        for (int i = 0; i < sp::Tap::capacity + 1000; ++i) tap.push(static_cast<float>(i), static_cast<float>(i));
        require(allocationCount == before, "the tap allocates nothing");
        require(tap.latest(out.data(), sp::fftSize) && out.front() == static_cast<float>(sp::Tap::capacity + 1000 - sp::fftSize)
                && out.back() == static_cast<float>(sp::Tap::capacity + 999), "the tap returns the latest samples, oldest first, across the wrap");
    }
    // The engine feeds the tap what the Master output plays.
    {
        alien::SessionAudioClip tone;
        tone.sampleRate = 48000; tone.channels = 1; tone.frames = 48000 * 4; tone.left.resize(tone.frames);
        for (std::size_t i = 0; i < tone.frames; ++i) tone.left[i] = 0.3f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 2000.0 * static_cast<double>(i) / 48000.0));
        tone.buildWaveform();
        OfflineEngine offline;
        auto& e = offline.engine;
        e.tracks[0].instrument.store(1);
        e.drumKits[0].samples[0].store(&tone);
        e.patternMode.store(1); e.playing.store(true);
        e.pianoRollNotes[0].publish(heldPattern(36));
        offline.render(48000);
        std::vector<float> out(sp::fftSize);
        require(e.masterSpectrum.latest(out.data(), sp::fftSize), "the engine fills the Master spectrum tap");
        const auto heard = sp::analyse(out.data(), 48000.0);
        const auto peak = std::max_element(heard.db.begin(), heard.db.end()) - heard.db.begin();
        require(std::abs(std::log2(heard.frequency[static_cast<std::size_t>(peak)] / 2000.0)) < 0.2, "and its loudest band is the tone that plays");
    }
    std::cout << "PASS: the Master spectrum reads tones at their levels, keeps the latest samples and never allocates in the callback" << std::endl;
}
