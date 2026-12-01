#pragma once
#include "MasteringTargets.h"
// T2-03: the mastering reference. Its loudness is measured like the mastering assistant's (BS.1770), its level can be
// matched to a target, it plays from the Song position while the transport plays, and the engine plays it in place
// of the mix, at the master volume, without allocating.
static std::shared_ptr<alien::SessionAudioClip> referenceSine(double rate, double seconds, float amplitude, int channels = 2) {
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = rate; clip->channels = channels;
    clip->frames = static_cast<std::size_t>(rate * seconds);
    clip->left.resize(clip->frames);
    for (std::size_t i = 0; i < clip->frames; ++i)
        clip->left[i] = amplitude * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 1000.0 * static_cast<double>(i) / rate));
    if (channels == 2) clip->right = clip->left;
    clip->buildWaveform();
    return clip;
}

static void referenceTrackTests() {
    namespace ref = alien::reference;
    // A 1 kHz stereo sine at -20 dBFS measures -20 LUFS (BS.1770's calibration), at 48 kHz and resampled from 44.1 kHz.
    const auto at48 = ref::loudness(*referenceSine(48000, 4, 0.1f));
    const auto at44 = ref::loudness(*referenceSine(44100, 4, 0.1f));
    require(at48 && std::abs(*at48 + 20.0) < 0.2, "a -20 dBFS 1 kHz stereo sine measures -20 LUFS");
    require(at44 && std::abs(*at44 + 20.0) < 0.3, "and the same at 44.1 kHz, resampled for the meter");
    alien::SessionAudioClip silent; silent.sampleRate = 48000; silent.channels = 1; silent.frames = 48000; silent.left.assign(48000, 0.0f);
    require(!ref::loudness(silent), "silence has no loudness");
    require(std::abs(ref::matchGain(-10.0, -14.0) - std::pow(10.0f, -4.0f / 20.0f)) < 1e-5f, "a reference 4 dB louder than the target is turned down 4 dB");
    require(std::abs(ref::matchGain(-60.0, -14.0) - std::pow(10.0f, 12.0f / 20.0f)) < 1e-4f && std::abs(ref::matchGain(0.0, -40.0) - std::pow(10.0f, -24.0f / 20.0f)) < 1e-6f,
            "matching stays between -24 and +12 dB");

    // What the level is matched to: the mix once measured, else the target; or nothing.
    {
        using ref::Match;
        const auto mix = ref::chooseMatch(Match::mix, -10.0, -12.0f, -14.0);
        require(mix.basis == Match::mix && mix.toLufs == -12.0 && std::abs(mix.gain - ref::matchGain(-10.0, -12.0)) < 1e-6f, "a reference is matched to the mix's measured loudness");
        const auto early = ref::chooseMatch(Match::mix, -10.0, -INFINITY, -14.0);
        require(early.basis == Match::target && early.toLufs == -14.0, "before the mix is measured, it is matched to the target");
        const auto target = ref::chooseMatch(Match::target, -10.0, -12.0f, -14.0);
        require(target.basis == Match::target && std::abs(target.gain - ref::matchGain(-10.0, -14.0)) < 1e-6f, "or to the target when chosen");
        require(ref::chooseMatch(Match::asIs, -10.0, -12.0f, -14.0).gain == 1.0f && ref::chooseMatch(Match::mix, std::nullopt, -12.0f, -14.0).gain == 1.0f,
                "as it is, or a silent reference, plays at unity");
    }

    // The player: an 8 kHz ramp (sample i is i / 8000, so its value is its time in seconds) heard at 8 kHz, gain 0.5.
    {
        auto ramp = std::make_shared<alien::SessionAudioClip>();
        ramp->sampleRate = 8000; ramp->channels = 1; ramp->frames = 24000; ramp->left.resize(24000);
        for (std::size_t i = 0; i < 24000; ++i) ramp->left[i] = static_cast<float>(i) / 8000.0f;
        ramp->buildWaveform();
        require(ramp->valid(), "fixture: a valid ramp");
        const ref::Audio audio{ramp, 0.5f};
        const auto heardAt = [](float value) { return value / 0.5f; };   // the seconds a heard sample was taken from
        ref::Player player;
        player.begin(&audio, false, 0.5, 8000);
        require(player.next() == std::array<float, 2>{0.0f, 0.0f}, "stopped, the reference is silent");
        player.begin(&audio, true, 0.5, 8000);
        const auto first = player.next();
        require(std::abs(heardAt(first[0]) - 0.5f) < 1e-5f && first[0] == first[1], "it starts at the Song position, mono on both sides, at its gain");
        for (int i = 0; i < 79; ++i) player.next();
        player.begin(&audio, true, 0.52, 8000);
        require(std::abs(heardAt(player.next()[0]) - 0.51f) < 1e-5f, "a small difference from the Song position is not a jump");
        player.begin(&audio, true, 2.0, 8000);
        require(std::abs(heardAt(player.next()[0]) - 2.0f) < 1e-5f, "a seek or a loop moves it to the Song position");
        player.begin(&audio, true, 3.5, 8000);
        require(player.next() == std::array<float, 2>{0.0f, 0.0f}, "past its end it is silent");
        player.begin(&audio, false, -1.0, 8000);
        player.begin(&audio, true, -1.0, 8000);
        require(player.next()[0] == 0.0f && std::abs(heardAt(player.next()[0]) - 1.0f / 8000.0f) < 1e-6f, "outside the Song it plays from its start");
        player.begin(nullptr, true, 0.0, 8000);
        require(player.next() == std::array<float, 2>{0.0f, 0.0f}, "with no reference it is silent");
        // A reference at another rate is stepped through at its own rate.
        player.begin(&audio, false, 0.0, 16000);
        player.begin(&audio, true, 1.0, 16000);
        player.next();
        require(std::abs(heardAt(player.next()[0]) - (1.0f + 0.5f / 8000.0f)) < 1e-5f, "an 8 kHz reference at a 16 kHz output advances half a sample at a time");
    }

    // The engine: with nothing playing the mix is silent; hearing the reference plays it instead, allocating nothing.
    {
        OfflineEngine offline;
        auto& e = offline.engine;
        e.patternMode.store(1); e.playing.store(true);
        auto audio = std::make_shared<ref::Audio>();
        audio->clip = referenceSine(48000, 2, 0.25f, 1); audio->gain = 1.0f;
        require(e.referenceMailbox.publish(audio), "publish the reference");
        require(offline.render(2048) == 0.0, "the mix is heard while the reference is loaded but not chosen");
        e.referenceListening.store(true);
        const auto before = allocationCount;
        const double heard = offline.render(4096);
        require(allocationCount == before, "playing the reference allocates nothing in the callback");
        require(heard > 10.0, "Hear reference plays the reference in place of the mix");
        e.referenceListening.store(false);
        require(offline.render(2048) == 0.0, "switching back plays the mix again");
        // While the reference is heard, the Master meter pauses, so it measures only the mix.
        e.masterLoudness.requestReset();
        e.referenceListening.store(true);
        offline.render(48000);
        require(e.masterLoudness.momentary() == alien::LiveLoudness::none, "the Master meter does not measure the reference");
        e.playing.store(false); e.referenceListening.store(true);
        require(offline.render(2048) == 0.0, "stopped, the reference is silent too");
    }
    // Its tonal balance (T2-03, Match the reference track): a 1 kHz sine is all mid band; white noise rises with
    // frequency per octave; silence has none. The same, resampled from 44.1 kHz.
    {
        const auto tone = ref::balance(*referenceSine(48000, 2, 0.1f));
        require(tone && (*tone)[alien::SpectralBalance48k::mid] == 0.0 && (*tone)[alien::SpectralBalance48k::low] < -40.0
                && (*tone)[alien::SpectralBalance48k::high] < -30.0, "a 1 kHz tone reads as the mid band alone");
        const auto tone44 = ref::balance(*referenceSine(44100, 2, 0.1f));
        require(tone44 && (*tone44)[alien::SpectralBalance48k::low] < -40.0, "and the same from 44.1 kHz");
        auto noise = std::make_shared<alien::SessionAudioClip>();
        noise->sampleRate = 48000; noise->channels = 1; noise->frames = 96000; noise->left.resize(96000);
        std::uint32_t seed = 12345;
        for (auto& x : noise->left) { seed = seed * 1664525u + 1013904223u; x = 0.2f * (static_cast<float>(seed >> 8) / 16777216.0f - 0.5f); }
        noise->buildWaveform();
        const auto white = ref::balance(*noise);
        require(white && (*white)[0] < (*white)[1] && (*white)[1] < 0.0 && (*white)[3] > 0.0, "white noise rises toward the highs, per octave");
        require(!ref::balance(silent), "silence has no balance");
        // As a mastering target: the reference's loudness and its balance (MasteringChainTests checks the assistant's moves).
        const auto target = alien::mastering::referenceTarget(-9.0, *white);
        require(target.lufs == -9.0 && target.balance() == *white && alien::mastering::targets.front().balance() != *white,
                "Match the reference track is the reference's own loudness and balance");
    }
    std::cout << "PASS: the mastering reference is measured, matched and played in place of the mix" << std::endl;
}
