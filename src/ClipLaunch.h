#pragma once
// Per-clip launch settings (ROADMAP 7.4, format 93): how one Session clip starts and stops. Pure rules here; the
// controller applies the mode to presses and releases, and the engine honours the quantization and legato flag.
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace alien {

// What a press and a release of the clip's pad do.
//   trigger: a press launches the clip and the release does nothing (the default).
//   gate:    the clip plays while the pad is held and the track stops on release.
//   toggle:  a press on the clip that is playing stops the track; any other press launches it.
//   repeat:  holding the pad launches the clip again at every launch boundary, so it restarts rhythmically.
enum class LaunchMode : std::uint8_t { trigger, gate, toggle, repeat };
inline constexpr std::array<LaunchMode, 4> launchModes{LaunchMode::trigger, LaunchMode::gate, LaunchMode::toggle, LaunchMode::repeat};

inline constexpr const char* launchModeName(LaunchMode m) noexcept {
    switch (m) {
    case LaunchMode::gate: return "gate"; case LaunchMode::toggle: return "toggle"; case LaunchMode::repeat: return "repeat";
    case LaunchMode::trigger: break;
    }
    return "trigger";
}
inline std::optional<LaunchMode> launchModeNamed(std::string_view name) noexcept {
    for (const auto m : launchModes) if (name == launchModeName(m)) return m;
    return std::nullopt;
}
inline constexpr const char* launchModeTitle(LaunchMode m) noexcept {
    switch (m) {
    case LaunchMode::gate: return "Gate (plays while held)"; case LaunchMode::toggle: return "Toggle (press again to stop)";
    case LaunchMode::repeat: return "Repeat (restarts while held)"; case LaunchMode::trigger: break;
    }
    return "Trigger";
}

struct ClipLaunch {
    // Where a launch waits for, in sixteenths: projectDefault follows the project's Beat / Bar setting; 0 starts on
    // the next sixteenth (the engine's timing grid, so the clip stays in step with every other track); 1, 2, 4 and
    // 8 are a 1/16, 1/8, 1/4 and 1/2 note; 16 * n is n bars, 1 to maxBars.
    static constexpr int projectDefault = -1, maxBars = 8, maxSteps = 16 * maxBars;
    int quantization{projectDefault};
    LaunchMode mode{LaunchMode::trigger};
    // A launch on a track that is playing a clip carries on at the playing clip's position instead of starting from
    // its beginning, so the track keeps its phase when clips are switched part-way through a bar.
    bool legato{};

    static constexpr bool validQuantization(int steps) noexcept {
        return steps == projectDefault || steps == 0 || steps == 1 || steps == 2 || steps == 4 || steps == 8
            || (steps >= 16 && steps <= maxSteps && steps % 16 == 0);
    }
    bool valid() const noexcept { return validQuantization(quantization) && static_cast<int>(mode) < static_cast<int>(launchModes.size()); }
    bool isDefault() const noexcept { return *this == ClipLaunch{}; }
    bool operator==(const ClipLaunch&) const = default;
    // The steps the engine waits for given the project's own setting (never projectDefault).
    int steps(int projectSteps) const noexcept { return quantization == projectDefault ? projectSteps : quantization; }
};

// The quantization menu, in the order it is shown.
inline constexpr std::array<int, 14> launchQuantizationChoices{ClipLaunch::projectDefault, 0, 1, 2, 4, 8, 16, 32, 48, 64, 80, 96, 112, 128};

inline const char* launchQuantizationTitle(int steps) noexcept {
    switch (steps) {
    case ClipLaunch::projectDefault: return "Project setting";
    case 0: return "None"; case 1: return "1/16 note"; case 2: return "1/8 note"; case 4: return "1/4 note"; case 8: return "1/2 note";
    case 16: return "1 bar"; case 32: return "2 bars"; case 48: return "3 bars"; case 64: return "4 bars";
    case 80: return "5 bars"; case 96: return "6 bars"; case 112: return "7 bars"; case 128: return "8 bars";
    default: break;
    }
    return "Custom";
}

} // namespace alien
