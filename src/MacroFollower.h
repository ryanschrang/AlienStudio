#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// PARITY-34 part 2 (format 105): an envelope follower on a rack macro. It listens to a Session track's level and moves
// the macro with it, so every parameter the macro is mapped to follows how loud that track is: a bass ducks under a
// kick, a filter opens with a vocal. The level is the track's peak in the block before, smoothed with an attack and a
// release time; the document keeps only the settings. Plain numbers: the audio thread evaluates it.
namespace alien {
// The most followers that run at once, across every rack; the audio thread keeps one smoothed level for each.
inline constexpr int maxMacroFollowers = 64;
// PARITY-34 part 5: besides a Session track (0 and up), a follower can listen to a return track or the master. The
// command names them by number: returnFollowBase + the return's slot (0 to maxReturns - 1), or masterFollow. The
// document stores the source as the track's universal identity, so no file format changes; a build from before this
// part reads such a follower as having lost its track (silent), the way a deleted track already behaves.
inline constexpr int returnFollowBase = 1000, masterFollow = 2000;
struct MacroFollower {
    bool on{};
    std::uint64_t source{};      // the Session track listened to, by its universal track identity (0: none)
    float attackMs{10.0f};       // 1 to 1000
    float releaseMs{200.0f};     // 5 to 5000
    float depth{0.5f};           // -1 to 1: how far the macro moves at full level; below 0 it moves the other way
    float gain{1.0f};            // 0.1 to 16: how much of the track's peak counts as full level
    float curve{};               // -1 to 1 (format 107): 0 is straight; above 0 quiet levels count for more, below 0 for less
    float threshold{};           // 0 to 0.9 (format 107): levels up to this are ignored; the rest is stretched to fill 0 to 1
    static constexpr float minAttackMs = 1.0f, maxAttackMs = 1000.0f, minReleaseMs = 5.0f, maxReleaseMs = 5000.0f;
    static constexpr float minGain = 0.1f, maxGain = 16.0f, maxThreshold = 0.9f;
    bool operator==(const MacroFollower&) const = default;
    bool isDefault() const { return *this == MacroFollower{}; }
    bool valid() const {
        return std::isfinite(attackMs) && attackMs >= minAttackMs && attackMs <= maxAttackMs
            && std::isfinite(releaseMs) && releaseMs >= minReleaseMs && releaseMs <= maxReleaseMs
            && std::isfinite(depth) && depth >= -1.0f && depth <= 1.0f && std::isfinite(gain) && gain >= minGain && gain <= maxGain
            && std::isfinite(curve) && curve >= -1.0f && curve <= 1.0f && std::isfinite(threshold) && threshold >= 0.0f && threshold <= maxThreshold
            && (!on || source != 0);
    }
    // The response curve (format 107): the smoothed level with the threshold taken off and the rest stretched back to
    // 0 to 1, then bent by `curve` (level to the power 2^(-curve), so 0 changes nothing, 1 is a square root and -1 a square).
    // 0 stays 0 and 1 stays 1. Audio thread safe.
    float shape(float level) const noexcept {
        const float x = std::clamp(level, 0.0f, 1.0f);
        const float t = x <= threshold ? 0.0f : (x - threshold) / (1.0f - threshold);
        return curve == 0.0f ? t : std::pow(t, std::exp2(-curve));
    }
    // The smoothed level after one block: `envelope` moved toward the block's `peak` (scaled by the gain, kept 0 to 1)
    // by the attack time when it is rising and the release time when it is falling. Audio thread safe.
    float follow(float envelope, float peak, double blockSeconds) const noexcept {
        const float level = std::clamp(peak * gain, 0.0f, 1.0f);
        const float ms = level > envelope ? attackMs : releaseMs;
        const float step = 1.0f - static_cast<float>(std::exp(-blockSeconds * 1000.0 / std::max(0.5f, ms)));
        return std::clamp(envelope + (level - envelope) * step, 0.0f, 1.0f);
    }
};
// PARITY-34 part 4: the choices the macro menu offers for the response curve and threshold, from loudest-weighted to
// quietest-weighted and from off to half the level. Each is a valid MacroFollower value.
inline constexpr float followerCurves[] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
inline constexpr const char* followerCurveNames[] = {"Square (loud parts count more)", "Gentle, loud parts count more", "Straight",
                                                     "Gentle, quiet parts count more", "Square root (quiet parts count more)"};
inline constexpr float followerThresholds[] = {0.0f, 0.05f, 0.1f, 0.25f, 0.5f};
inline constexpr const char* followerThresholdNames[] = {"Off", "5% of full level", "10% of full level", "25% of full level", "50% of full level"};
} // namespace alien
