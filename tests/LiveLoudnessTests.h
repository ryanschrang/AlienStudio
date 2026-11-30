#pragma once
// T2-03: the live loudness meter on the Master output. It agrees with BS.1770's figures and with the offline meter the
// mastering assistant uses, gates as the standard does, works at any device rate, resets on request, and never
// allocates in the callback.
#include "IntegratedLoudness48k.h"

static void pushSine(alien::LiveLoudness& meter, double rate, double seconds, float amplitude, double frequency = 1000.0) {
    const auto frames = static_cast<int>(rate * seconds);
    for (int i = 0; i < frames; ++i) {
        const auto value = amplitude * static_cast<float>(std::sin(2.0 * 3.141592653589793 * frequency * i / rate));
        meter.push(value, value);
    }
}

static void liveLoudnessTests() {
    using alien::LiveLoudness;
    // At 48 kHz the designed K-weighting equals the coefficients printed in the standard.
    {
        const auto k = LiveLoudness::kWeighting(48000.0);
        const std::array<double, 5> shelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
        const std::array<double, 5> got{k[0].b0, k[0].b1, k[0].b2, k[0].a1, k[0].a2};
        for (std::size_t i = 0; i < 5; ++i) require(std::abs(got[i] - shelf[i]) < 1e-8, "the 48 kHz shelf matches BS.1770's table");
        require(k[1].b0 == 1.0 && k[1].b1 == -2.0 && k[1].b2 == 1.0 && std::abs(k[1].a1 + 1.99004745483398) < 1e-8 && std::abs(k[1].a2 - 0.99007225036621) < 1e-8,
                "the 48 kHz high-pass matches BS.1770's table");
    }
    // A -20 dBFS 1 kHz stereo sine is -20 LUFS (the standard's calibration), at every common device rate.
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        LiveLoudness meter; meter.prepare(rate);
        require(meter.momentary() == LiveLoudness::none, "nothing is shown before any signal");
        pushSine(meter, rate, 0.3, 0.1f);
        require(meter.momentary() == LiveLoudness::none, "momentary needs 400 ms");
        pushSine(meter, rate, 0.2, 0.1f);
        require(std::isfinite(meter.momentary()) && meter.shortTerm() == LiveLoudness::none, "momentary after 400 ms, short-term not before 3 s");
        pushSine(meter, rate, 4.5, 0.1f);
        require(std::abs(meter.momentary() + 20.0f) < 0.1f && std::abs(meter.shortTerm() + 20.0f) < 0.1f && std::abs(meter.integrated() + 20.0f) < 0.1f,
                "momentary, short-term and integrated read -20 LUFS for a -20 dBFS 1 kHz sine");
    }
    // It agrees with the offline meter on a changing signal (three tones at three levels).
    {
        LiveLoudness live; live.prepare(48000.0);
        alien::IntegratedLoudness48k offline;
        const std::array<std::pair<double, float>, 3> parts{{{220.0, 0.3f}, {3000.0, 0.05f}, {60.0, 0.5f}}};
        for (const auto& [frequency, amplitude] : parts)
            for (int i = 0; i < 48000 * 3; ++i) {
                const auto value = amplitude * static_cast<float>(std::sin(2.0 * 3.141592653589793 * frequency * i / 48000.0));
                live.push(value, value * 0.5f); offline.push(value, value * 0.5f);
            }
        require(offline.lufs() && std::abs(live.integrated() - static_cast<float>(*offline.lufs())) < 0.1f, "live integrated loudness agrees with the offline meter");
    }
    // Gating: 10 s at -20 then 10 s at -40. The quiet part is below the relative gate, so integrated stays at -20.
    {
        LiveLoudness meter; meter.prepare(48000.0);
        pushSine(meter, 48000.0, 10.0, 0.1f);
        pushSine(meter, 48000.0, 10.0, 0.01f);
        require(std::abs(meter.integrated() + 20.0f) < 0.15f && std::abs(meter.momentary() + 40.0f) < 0.1f,
                "blocks 10 LU below the mean are gated out of the integrated loudness");
    }
    // Silence has no loudness; a reset starts again; the callback never allocates.
    {
        LiveLoudness meter; meter.prepare(48000.0);
        for (int i = 0; i < 48000 * 2; ++i) meter.push(0.0f, 0.0f);
        require(meter.integrated() == LiveLoudness::none, "silence has no integrated loudness");
        const auto before = allocationCount;
        pushSine(meter, 48000.0, 4.0, 0.1f);
        require(allocationCount == before, "metering allocates nothing");
        require(std::isfinite(meter.integrated()), "fixture: a measured integrated loudness");
        meter.requestReset();
        meter.push(0.0f, 0.0f);
        require(meter.integrated() == LiveLoudness::none && meter.momentary() == LiveLoudness::none, "a reset clears every value");
    }
    // The engine meters its Master output.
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
        const auto before = allocationCount;
        offline.render(48000);
        require(allocationCount == before, "metering the Master output allocates nothing in the callback");
        require(std::isfinite(e.masterLoudness.momentary()) && e.masterLoudness.momentary() < 0.0f, "the engine meters what the Master output plays");
    }
    std::cout << "PASS: the live loudness meter reads BS.1770 loudness at any rate, gates, resets and never allocates" << std::endl;
}
