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
struct MacroFollower {
    bool on{};
    std::uint64_t source{};      // the Session track listened to, by its universal track identity (0: none)
    float attackMs{10.0f};       // 1 to 1000
    float releaseMs{200.0f};     // 5 to 5000
    float depth{0.5f};           // -1 to 1: how far the macro moves at full level; below 0 it moves the other way
    float gain{1.0f};            // 0.1 to 16: how much of the track's peak counts as full level
    static constexpr float minAttackMs = 1.0f, maxAttackMs = 1000.0f, minReleaseMs = 5.0f, maxReleaseMs = 5000.0f;
    static constexpr float minGain = 0.1f, maxGain = 16.0f;
    bool operator==(const MacroFollower&) const = default;
    bool isDefault() const { return *this == MacroFollower{}; }
    bool valid() const {
        return std::isfinite(attackMs) && attackMs >= minAttackMs && attackMs <= maxAttackMs
            && std::isfinite(releaseMs) && releaseMs >= minReleaseMs && releaseMs <= maxReleaseMs
            && std::isfinite(depth) && depth >= -1.0f && depth <= 1.0f && std::isfinite(gain) && gain >= minGain && gain <= maxGain
            && (!on || source != 0);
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
} // namespace alien
