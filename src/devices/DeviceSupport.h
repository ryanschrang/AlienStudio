#pragma once
// Shared by the new stock devices (docs/NEW_DEVICES_PLAN.md): tempo and song position, steps through the project
// scale, repeatable randomness and smoothing. Everything here is safe on the audio thread.
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>
#include <cstdint>

namespace alien::devices {

// ---- Tempo and song position -------------------------------------------------

struct SongTime {
    double bpm{120.0};
    double ppq{};       // quarter notes at the first sample of the block
    bool playing{};
    bool jumped{};      // the position is not where the last block led: start, seek or loop
};

// Call advance once for every block. While the transport is stopped, time runs on freely at the project tempo.
class BeatClock {
public:
    void prepare(double sampleRate) noexcept {
        rate = sampleRate > 0.0 ? sampleRate : 44100.0;
        reset();
    }
    void reset() noexcept {
        expected = 0.0;
        wasPlaying = started = false;
    }
    SongTime advance(const juce::AudioPlayHead* head, int samples) noexcept {
        SongTime now;
        now.bpm = tempo;
        if (head != nullptr)
            if (const auto position = head->getPosition()) {
                if (const auto bpm = position->getBpm(); bpm && std::isfinite(*bpm) && *bpm > 0.0) now.bpm = *bpm;
                if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite(*ppq) && position->getIsPlaying()) {
                    now.playing = true;
                    now.ppq = *ppq;
                }
            }
        if (!now.playing) now.ppq = expected;
        else now.jumped = started && (!wasPlaying || std::abs(now.ppq - expected) > jumpQuarters);
        tempo = now.bpm;
        expected = now.ppq + samples * now.bpm / (60.0 * rate);
        wasPlaying = now.playing;
        started = true;
        return now;
    }

private:
    static constexpr double jumpQuarters = 0.05;   // wider than the drift of a tempo ramp within a block
    double rate{44100.0}, tempo{120.0}, expected{};
    bool wasPlaying{}, started{};
};

// ---- Steps through the project scale -------------------------------------------
// `classes` is stock::projectScaleClasses (bit 0 is C). 0 means no project scale: every note counts.

inline int pitchClass(int note) noexcept { return ((note % 12) + 12) % 12; }

inline bool inScale(int note, std::uint16_t classes) noexcept {
    return (classes & 0x0fff) == 0 || ((classes >> pitchClass(note)) & 1) != 0;
}

// The closest note of the scale; of two equally close, the lower.
inline int nearestScaleNote(int note, std::uint16_t classes) noexcept {
    for (int distance = 0; distance < 12; ++distance) {
        if (inScale(note - distance, classes)) return note - distance;
        if (inScale(note + distance, classes)) return note + distance;
    }
    return note;
}

// `steps` scale notes above (negative: below) the scale note closest to `note`.
inline int scaleStep(int note, int steps, std::uint16_t classes) noexcept {
    int result = nearestScaleNote(note, classes);
    const int direction = steps > 0 ? 1 : -1;
    while (steps != 0) {
        result += direction;
        if (inScale(result, classes)) steps -= direction;
    }
    return result;
}

// The first note at or above `low` whose pitch class is `root` (stock::projectScaleRoot).
inline int rootAtOrAbove(int low, int root) noexcept { return low + pitchClass(root - low); }

// ---- Repeatable randomness -------------------------------------------------------
// Seed from the note and the song position, never from the clock, so two exports of a project match.

inline std::uint64_t mixBits(std::uint64_t x) noexcept {   // SplitMix64
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}
inline std::uint64_t seedFrom(std::uint64_t first, std::uint64_t second = 0) noexcept { return mixBits(mixBits(first) ^ second); }
// A song position as a whole number (960 ticks a quarter note), so rounding noise cannot change a seed.
inline std::uint64_t songTick(double ppq) noexcept { return static_cast<std::uint64_t>(std::llround(ppq * 960.0)); }

class Random {
public:
    explicit Random(std::uint64_t seed = 0) noexcept : state(seed) {}
    void reseed(std::uint64_t seed) noexcept { state = seed; }
    float unit() noexcept {   // 0 up to, but not including, 1
        const auto bits = mixBits(state);
        state += 0x9e3779b97f4a7c15ull;
        return static_cast<float>(bits >> 40) * (1.0f / 16777216.0f);
    }
    float bipolar() noexcept { return unit() * 2.0f - 1.0f; }

private:
    std::uint64_t state{};
};

// ---- Smoothing -------------------------------------------------------------------

// One-pole glide towards a target; `seconds` is the time to cover about 63 % of a step.
class Smoother {
public:
    void prepare(double sampleRate, double seconds) noexcept {
        coefficient = sampleRate > 0.0 && seconds > 0.0 ? static_cast<float>(std::exp(-1.0 / (seconds * sampleRate))) : 0.0f;
    }
    void snap(float value) noexcept { current = target = value; }
    void aim(float value) noexcept { target = value; }
    float next() noexcept {
        current = target + (current - target) * coefficient;
        if (std::abs(current - target) < 1.0e-6f) current = target;
        return current;
    }
    float value() const noexcept { return current; }

private:
    float coefficient{}, current{}, target{};
};

} // namespace alien::devices
