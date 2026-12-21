#pragma once
#include "SpectralBalance48k.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

// The mastering assistant's targets (T2-03, FINISH-02), apart from MasteringChain.h so the plugin panel can list them.
namespace alien::mastering {
// Targets (T2-03): a loudness and a balance for the kind of music being mastered. Each balance is the same pink-noise
// tilt, steeper or gentler, with more or less low end; like the reference, these are broad starting points chosen for
// this assistant, not measured genre curves. The first is the default.
struct Target {
    const char* name;
    double lufs;                  // integrated loudness the limiter's gain leans toward
    double tiltDbPerOctave;       // the balance falls by this much per octave
    double lowDb;                 // added to the low band (about 50 Hz)
    // A balance measured from a real recording (the reference track) in place of the tilt, or nothing.
    std::optional<std::array<double, SpectralBalance48k::count>> measured{};
    std::array<double, SpectralBalance48k::count> balance() const {
        if (measured) return *measured;
        // Each band's centre, in octaves below the mid band's (about 50 Hz, 245 Hz, 1.4 kHz and 10 kHz).
        constexpr std::array<double, SpectralBalance48k::count> octaves{4.87, 2.53, 0.0, -2.8};
        std::array<double, SpectralBalance48k::count> b{};
        for (std::size_t i = 0; i < b.size(); ++i) b[i] = std::round(10.0 * tiltDbPerOctave * octaves[i]) / 10.0;
        b[SpectralBalance48k::low] += lowDb;
        return b;
    }
};
inline constexpr std::array<Target, 6> targets{{
    {"Streaming, balanced", -14.0, 1.5, 0.0},
    {"Pop and electronic, loud", -9.0, 1.5, 1.5},
    {"Hip-hop and bass-heavy", -10.0, 1.5, 3.0},
    {"Rock", -11.0, 1.5, 0.0},
    {"Acoustic, jazz and classical", -18.0, 1.8, -1.0},
    {"Speech and podcast", -16.0, 1.0, -4.0}}};
// Matching the reference track (T2-03): its own integrated loudness and its own four-band balance, as measured
// when it was loaded, so the assistant leans the mix toward that record rather than a broad curve.
inline constexpr const char* referenceTargetName = "Match the reference track";
inline Target referenceTarget(double lufs, const std::array<double, SpectralBalance48k::count>& balance) {
    Target t{referenceTargetName, lufs, 0.0, 0.0};
    t.measured = balance;
    return t;
}
// How hard the assistant pushes (FINISH-02): the share of the distance to the target balance the EQ moves, the most it
// moves a band, and the share of the loudness gap the limiter closes.
struct Strength {
    const char* name;
    double eqShare, maxEqDb, loudnessShare;
};
inline constexpr std::array<Strength, 3> strengths{{{"Light", 0.25, 1.0, 0.5}, {"Normal", 0.5, 2.0, 1.0}, {"Strong", 0.75, 3.0, 1.0}}};
inline constexpr int defaultStrength = 1;
// The chain's character: what Add mastering chain offers, and the compressor the assistant sets.
struct ChainPreset {
    const char* name;
    float lowMidGain, highGain, ratio, attackMs, releaseMs;
};
inline constexpr std::array<ChainPreset, 3> chainPresets{{
    {"Gentle", -1.0f, 1.0f, 1.5f, 30.0f, 200.0f},
    {"Transparent", 0.0f, 0.0f, 1.2f, 40.0f, 250.0f},
    {"Punch", -0.5f, 0.5f, 1.8f, 45.0f, 120.0f}
}};
inline const Target& targetAt(int index) { return targets[static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(targets.size()) - 1))]; }
} // namespace alien::mastering
