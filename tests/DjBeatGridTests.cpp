// DJ-03: the beat grid fit and track analysis, on synthetic tracks with a known tempo and first beat.
#include "DjAnalysis.h"
#include <cstdlib>
#include <iostream>
#include <random>

static int failures = 0;
static void check(bool ok, const std::string& message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }

namespace {
using Audio = std::vector<float>;
std::atomic<bool> running{false};

void hit(Audio& audio, double second, double rate, float level, double frequency, double decay, std::mt19937& random) {
    std::uniform_real_distribution<float> noise(-1, 1);
    const auto start = static_cast<std::size_t>(second * rate);
    const auto length = static_cast<std::size_t>(decay * 5 * rate);
    for (std::size_t n = 0; n < length && start + n < audio.size(); ++n) {
        const double t = static_cast<double>(n) / rate;
        audio[start + n] += level * static_cast<float>(std::exp(-t / decay)) * (static_cast<float>(std::sin(2 * 3.14159265358979 * frequency * t)) * .7f + noise(random) * .3f);
    }
}
// Kick on every beat, a softer hat on the off-beats, starting `offset` seconds in.
Audio track(double bpm, double offset, double seconds, double rate) {
    std::mt19937 random(5);
    Audio audio(static_cast<std::size_t>(seconds * rate), 0.f);
    const double beat = 60.0 / bpm;
    for (double at = offset; at < seconds; at += beat) {
        hit(audio, at, rate, .9f, 60, .05, random);
        hit(audio, at + beat / 2, rate, .15f, 7000, .012, random);
    }
    return audio;
}
// Distance from the found first beat to the nearest true beat, in seconds.
double beatError(const alien::dj::TrackAnalysis& a, double bpm, double offset, double rate) {
    const double beat = 60.0 / bpm;
    double d = std::fmod(a.firstBeatFrames / rate - offset, beat);
    if (d < 0) d += beat;
    return std::min(d, beat - d);
}
double signedError(const alien::dj::TrackAnalysis& a, double bpm, double offset, double rate) {
    const double beat = 60.0 / bpm;
    double d = std::fmod(a.firstBeatFrames / rate - offset, beat);
    if (d < 0) d += beat;
    return d > beat / 2 ? d - beat : d;
}
}

int main() {
    struct Case { double bpm, offset, rate; };
    for (const Case c : {Case{128.0, 0.137, 48000.0}, Case{123.45, 0.0, 44100.0}, Case{140.0, 0.31, 48000.0}, Case{90.0, 0.2, 48000.0}}) {
        const auto audio = track(c.bpm, c.offset, 60.0, c.rate);
        const auto a = alien::dj::analyseTrack(audio.data(), audio.data(), audio.size(), c.rate, running);
        const auto name = std::to_string(c.bpm) + " BPM at offset " + std::to_string(c.offset);
        std::cout << name << ": found " << a.bpm << " BPM, first beat error " << beatError(a, c.bpm, c.offset, c.rate) * 1000 << " ms (signed " << signedError(a, c.bpm, c.offset, c.rate) * 1000 << ")\n";
        check(a.hasGrid, name + ": a grid is found");
        // Half or double time are the same pulse; the grid is allowed to lock to either.
        const double ratio = a.bpm / c.bpm;
        const bool octave = std::abs(ratio - 1.0) < 0.002 || std::abs(ratio - 2.0) < 0.004 || std::abs(ratio - 0.5) < 0.001;
        check(octave, name + ": tempo is exact to 0.2 %");
        if (std::abs(ratio - 1.0) < 0.002) check(beatError(a, c.bpm, c.offset, c.rate) < 0.012, name + ": first beat within 12 ms");
    }
    {   // The fit does better than the detector's tenth of a BPM: 0.05 BPM at a long track.
        const auto audio = track(126.37, 0.05, 100.0, 48000.0);
        const auto a = alien::dj::analyseTrack(audio.data(), audio.data(), audio.size(), 48000.0, running);
        check(a.hasGrid && std::abs(a.bpm - 126.37) < 0.06, "tempo to 0.06 BPM on a 100 s track");
    }
    {   // Silence and noise have no grid; a bad hint is refused.
        Audio quiet(48000 * 20, 0.f);
        check(!alien::dj::analyseTrack(quiet.data(), quiet.data(), quiet.size(), 48000.0, running).hasGrid, "silence has no grid");
        std::mt19937 random(3); std::uniform_real_distribution<float> noise(-.3f, .3f);
        Audio hiss(48000 * 20); for (auto& v : hiss) v = noise(random);
        check(!alien::dj::analyseTrack(hiss.data(), hiss.data(), hiss.size(), 48000.0, running).hasGrid, "noise has no grid");
        check(!alien::dj::fitBeatGrid({1, 2, 3}, 200, 120).valid && !alien::dj::fitBeatGrid(std::vector<float>(1000, 1.f), 200, 10).valid, "bad input is refused");
        check(!alien::dj::analyseTrack(nullptr, nullptr, 10, 48000.0, running).hasGrid, "null audio is refused");
    }
    {   // Key: an A minor triad drone. Encoded as root + 12 if minor.
        Audio chord(48000 * 12, 0.f);
        for (std::size_t i = 0; i < chord.size(); ++i) {
            const double t = static_cast<double>(i) / 48000.0;
            for (const double f : {220.0, 261.63, 329.63}) chord[i] += .2f * static_cast<float>(std::sin(2 * 3.14159265358979 * f * t));
        }
        const auto a = alien::dj::analyseTrack(chord.data(), chord.data(), chord.size(), 48000.0, running);
        std::cout << "key code " << a.key << '\n';
        check(a.key == 9 + 12 || a.key == 0, "A minor drone reads as A minor (or its relative C major)");
    }
    if (failures) { std::cerr << failures << " check(s) failed\n"; return 1; }
    std::cout << "DjBeatGridTests passed\n";
    return 0;
}
