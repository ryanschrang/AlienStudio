#pragma once
#include "MacroLfo.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// PARITY-34 (format 155): the Shaper on a rack macro. A row of up to 16 drawn steps, each from -1 to +1, that repeats in
// time with the tempo: one pass lasts lfoDivisionBeats[division] beats, so every parameter the macro moves follows a
// shape the producer drew instead of a fixed wave. `smooth` rounds the edges between steps (0 holds each step, 1 glides
// across the whole step). Like the LFO it adds to the macro's value and is never written into the document as it moves.
// Plain numbers only: the audio thread evaluates it.
namespace alien {
inline constexpr int maxShaperSteps = 16;

struct MacroShaper {
    bool on{};
    int count{8};                              // 2 to 16 steps in one pass
    std::array<float, maxShaperSteps> steps{}; // -1 to 1 each; only the first `count` play
    int division{2};                           // index into lfoDivisionBeats: how long one pass lasts
    float depth{0.5f};                         // 0 to 1: how far, each way, the macro moves from the knob
    float smooth{};                            // 0 to 1: how much of each step is spent gliding to the next
    float phase{};                             // 0 to 1: where in the pass it starts
    bool operator==(const MacroShaper&) const = default;
    bool isDefault() const { return *this == MacroShaper{}; }
    bool valid() const {
        if (count < 2 || count > maxShaperSteps || division < 0 || division >= lfoDivisionCount) return false;
        if (!std::isfinite(depth) || depth < 0 || depth > 1 || !std::isfinite(smooth) || smooth < 0 || smooth > 1
            || !std::isfinite(phase) || phase < 0 || phase > 1) return false;
        return std::all_of(steps.begin(), steps.end(), [](float v) { return std::isfinite(v) && v >= -1.0f && v <= 1.0f; });
    }
    // The shape's value, -1 to +1, `beats` after the audio started. Audio thread safe.
    float level(double beats) const noexcept {
        const double cycles = beats / lfoDivisionBeats[static_cast<std::size_t>(std::clamp(division, 0, lfoDivisionCount - 1))] + phase;
        const double f = cycles - std::floor(cycles);
        const int n = std::clamp(count, 2, maxShaperSteps);
        const double at = f * n;
        const int i = std::min(static_cast<int>(at), n - 1);
        const float here = steps[static_cast<std::size_t>(i)], next = steps[static_cast<std::size_t>((i + 1) % n)];
        if (smooth <= 0.0f) return here;
        // the last `smooth` share of the step glides to the next one
        const float within = static_cast<float>(at - i), start = 1.0f - smooth;
        if (within <= start) return here;
        const float k = (within - start) / smooth;
        return here + (next - here) * k;
    }
    // The macro's value now. Audio thread safe.
    float apply(float base, double beats) const noexcept { return std::clamp(base + level(beats) * depth, 0.0f, 1.0f); }
};

// The patterns the Plugins page offers (PARITY-34), and the choices beside them.
struct ShaperPattern { const char* name; int count; std::array<float, maxShaperSteps> steps; };
inline constexpr int shaperPatternCount = 6;
inline constexpr std::array<ShaperPattern, shaperPatternCount> shaperPatterns{{
    {"Ramp up", 8, {-1.0f, -0.75f, -0.5f, -0.25f, 0.0f, 0.25f, 0.5f, 0.75f}},
    {"Ramp down", 8, {1.0f, 0.75f, 0.5f, 0.25f, 0.0f, -0.25f, -0.5f, -0.75f}},
    {"Pulse", 4, {1.0f, -1.0f, -1.0f, -1.0f}},
    {"Stairs", 4, {-1.0f, -0.33f, 0.33f, 1.0f}},
    {"Zigzag", 8, {-1.0f, 1.0f, -0.5f, 0.5f, -1.0f, 1.0f, -0.5f, 0.5f}},
    {"Gate", 16, {1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f}},
}};
inline constexpr std::array<const char*, lfoDivisionCount> shaperDivisionNames{"1/16 note", "1/8 note", "1 beat", "2 beats", "1 bar", "2 bars", "4 bars", "8 bars"};
inline constexpr std::array<float, 5> shaperDepths{0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
inline constexpr std::array<float, 3> shaperSmooths{0.0f, 0.5f, 1.0f};
} // namespace alien
