#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// PARITY-34 part 1 (format 104): an LFO on a rack macro. It moves the macro's value around the knob's value while the
// audio runs, so every parameter the macro is mapped to follows it. The LFO is never written into the document as
// the macro moves, so it adds no Undo steps; only its settings are saved and edited.
// Plain numbers only: the audio thread evaluates it, and the document saves it.
namespace alien {
enum class LfoShape : int { sine, triangle, saw, square, random };
inline constexpr int lfoShapeCount = 5;
// One cycle's length in beats when the LFO is synced to the tempo: 1/16 note up to 8 bars of 4/4.
inline constexpr int lfoDivisionCount = 8;
inline constexpr std::array<double, lfoDivisionCount> lfoDivisionBeats{0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0};
inline constexpr float minLfoRate = 0.01f, maxLfoRate = 20.0f;   // Hz, when free-running
inline constexpr float maxFastLfoRate = 1000.0f;                  // REQ-29: Hz, free-running at audio rate
inline constexpr int fastModulationChunk = 16;                    // REQ-29: samples between an audio-rate LFO's steps

// The shape's value, -1 to +1, `position` cycles in (any real number; the whole part counts cycles, so a Random
// shape holds one value per cycle and gives the same value for the same cycle every time).
inline float lfoShape(int shape, double position) noexcept {
    const double whole = std::floor(position);
    const double f = position - whole;
    switch (static_cast<LfoShape>(shape)) {
    case LfoShape::sine: return static_cast<float>(std::sin(6.283185307179586 * f));
    case LfoShape::triangle: return static_cast<float>(f < 0.5 ? 4.0 * f - 1.0 : 3.0 - 4.0 * f);
    case LfoShape::saw: return static_cast<float>(2.0 * f - 1.0);
    case LfoShape::square: return f < 0.5 ? 1.0f : -1.0f;
    case LfoShape::random: {
        auto x = static_cast<std::uint32_t>(static_cast<std::int64_t>(whole));
        x *= 0x9E3779B1u; x ^= x >> 15; x *= 0x85EBCA77u; x ^= x >> 13; x *= 0xC2B2AE3Du; x ^= x >> 16;
        return static_cast<float>(x & 0xFFFFu) / 32767.5f - 1.0f;
    }
    }
    return 0.0f;
}

struct MacroLfo {
    bool on{};
    int shape{};               // LfoShape
    bool sync{true};           // true: one cycle lasts lfoDivisionBeats[division] beats; false: `rate` Hz
    float rate{1.0f};          // Hz, minLfoRate to maxLfoRate
    int division{2};           // index into lfoDivisionBeats
    float depth{0.5f};         // 0 to 1: how far, each way, the macro moves from the knob
    float phase{};             // 0 to 1: where in the cycle it starts
    bool fast{};               // REQ-29, format 161: audio rate; a free-running rate may then reach maxFastLfoRate
    bool operator==(const MacroLfo&) const = default;
    bool isDefault() const { return *this == MacroLfo{}; }
    float highestRate() const { return fast && !sync ? maxFastLfoRate : maxLfoRate; }
    bool valid() const {
        return shape >= 0 && shape < lfoShapeCount && division >= 0 && division < lfoDivisionCount
            && std::isfinite(rate) && rate >= minLfoRate && rate <= highestRate()
            && std::isfinite(depth) && depth >= 0 && depth <= 1 && std::isfinite(phase) && phase >= 0 && phase <= 1;
    }
    // Where the LFO is, in cycles, `seconds` and `beats` after it began (the engine counts both).
    double position(double seconds, double beats) const noexcept {
        return (sync ? beats / lfoDivisionBeats[static_cast<std::size_t>(std::clamp(division, 0, lfoDivisionCount - 1))]
                     : seconds * rate) + phase;
    }
    // The macro's value now: the knob's value moved by the LFO, kept in 0 to 1. Audio thread safe.
    float apply(float base, double seconds, double beats) const noexcept {
        return std::clamp(base + lfoShape(shape, position(seconds, beats)) * depth, 0.0f, 1.0f);
    }
};
} // namespace alien
