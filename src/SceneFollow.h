#pragma once
// Scene follow actions (T2-05, LIVE-05, format 47): a Session scene can launch another scene by itself after it has
// played for a number of bars, so a set plays on without a hand on the launch buttons. Pure rules here; the
// controller watches the transport and the engine reports where each scene launch really started.
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace alien {

// `again` (format 94) launches the same scene or clip once more: a loop that is asked for again at each follow point.
enum class FollowAction : std::uint8_t { none, next, previous, first, last, other, stop, again };
inline constexpr std::array<FollowAction, 8> followActions{FollowAction::none, FollowAction::next, FollowAction::previous,
    FollowAction::first, FollowAction::last, FollowAction::other, FollowAction::stop, FollowAction::again};

// Script and file names.
inline constexpr const char* followActionName(FollowAction a) noexcept {
    switch (a) {
    case FollowAction::next: return "next"; case FollowAction::previous: return "previous";
    case FollowAction::first: return "first"; case FollowAction::last: return "last";
    case FollowAction::other: return "other"; case FollowAction::stop: return "stop";
    case FollowAction::again: return "again";
    case FollowAction::none: break;
    }
    return "none";
}
inline std::optional<FollowAction> followActionNamed(std::string_view name) noexcept {
    for (const auto a : followActions) if (name == followActionName(a)) return a;
    return std::nullopt;
}
// Menu text.
inline constexpr const char* followActionTitle(FollowAction a) noexcept {
    switch (a) {
    case FollowAction::next: return "Next scene"; case FollowAction::previous: return "Previous scene";
    case FollowAction::first: return "First scene"; case FollowAction::last: return "Last scene";
    case FollowAction::other: return "Any other scene"; case FollowAction::stop: return "Stop all clips";
    case FollowAction::again: return "Play this scene again";
    case FollowAction::none: break;
    }
    return "None";
}

struct SceneFollow {
    static constexpr int minBars = 1, maxBars = 64;
    FollowAction action{FollowAction::none};
    int bars{4};
    // 7.4 (format 94 for Session clips, format 102 for scenes): a second action and the chance, in percent, that
    // `action` is the one taken at each follow point; `actionB` is taken otherwise. 100 keeps the single action.
    // A `none` that is chosen plays on.
    FollowAction actionB{FollowAction::none};
    int chanceA{100};
    bool operator==(const SceneFollow&) const = default;
    bool isDefault() const noexcept { return *this == SceneFollow{}; }
    bool hasDual() const noexcept { return actionB != FollowAction::none || chanceA != 100; }
    bool follows() const noexcept { return action != FollowAction::none || actionB != FollowAction::none; }
    bool valid() const noexcept {
        return bars >= minBars && bars <= maxBars && static_cast<int>(action) < static_cast<int>(followActions.size())
            && static_cast<int>(actionB) < static_cast<int>(followActions.size()) && chanceA >= 0 && chanceA <= 100;
    }
};

namespace follow {
inline constexpr int stopAll = -1, nothing = -2;
inline constexpr double beatsPerBar = 4.0;   // the Session plays in 4/4

// The scene `action` launches after scene `scene` of `count`: next and previous wrap around, "other" picks one of
// the other scenes from `random`. stopAll stops every clip; nothing when there is nowhere to go.
inline int target(FollowAction action, int scene, int count, std::uint32_t random) noexcept {
    if (count < 1 || scene < 0 || scene >= count) return nothing;
    switch (action) {
    case FollowAction::next: return (scene + 1) % count;
    case FollowAction::previous: return (scene + count - 1) % count;
    case FollowAction::first: return 0;
    case FollowAction::last: return count - 1;
    case FollowAction::other: {
        if (count < 2) return nothing;
        const int pick = static_cast<int>(random % static_cast<std::uint32_t>(count - 1));
        return pick < scene ? pick : pick + 1;
    }
    case FollowAction::stop: return stopAll;
    case FollowAction::again: return scene;
    case FollowAction::none: break;
    }
    return nothing;
}

// Which of the two actions of `f` this follow point takes: `random` is a fresh draw, 100 percent keeps the first.
inline FollowAction pick(const SceneFollow& f, std::uint32_t random) noexcept {
    if (f.chanceA >= 100) return f.action;
    if (f.chanceA <= 0) return f.actionB;
    return static_cast<int>(random % 100u) < f.chanceA ? f.action : f.actionB;
}

// The clip a clip follow action launches after the one in scene `scene`, among the scenes whose cells on that track
// hold a clip (`filled`, ascending): next and previous wrap around among them, "other" picks one of the others from
// `random`. stopAll stops the track; nothing when there is nowhere to go. The clip itself when it is the only one.
inline int targetAmong(FollowAction action, int scene, const std::vector<int>& filled, std::uint32_t random) noexcept {
    if (filled.empty()) return nothing;
    if (action == FollowAction::stop) return stopAll;
    if (action == FollowAction::none) return nothing;
    if (action == FollowAction::again) return scene;
    if (action == FollowAction::first) return filled.front();
    if (action == FollowAction::last) return filled.back();
    const int count = static_cast<int>(filled.size());
    int at = -1;
    for (int i = 0; i < count; ++i) if (filled[static_cast<std::size_t>(i)] == scene) at = i;
    if (at < 0) return filled.front();
    if (action == FollowAction::next) return filled[static_cast<std::size_t>((at + 1) % count)];
    if (action == FollowAction::previous) return filled[static_cast<std::size_t>((at + count - 1) % count)];
    if (count < 2) return scene;
    const int pick = static_cast<int>(random % static_cast<std::uint32_t>(count - 1));
    return filled[static_cast<std::size_t>(pick < at ? pick : pick + 1)];
}

// Whether to ask for the follow launch now. A launch waits for the next boundary of `quantizationSteps`
// sixteenths, so asking in the last window before the follow point makes it start exactly there: `bars` after
// `startBeat`. The window opens only once the boundary before it has passed: at exactly that beat the engine has
// not played the boundary yet, and a launch asked for then would start a window early. Asking late (the window
// was missed) still launches, at the next boundary.
// How long one launch quantum is, in beats: sub-bar steps are sixteenths, a whole number of bars (16, 32...) counts the bars
// of the current time signature.
inline double quantumBeats(int quantizationSteps, double barBeats = beatsPerBar) noexcept {
    if (quantizationSteps <= 0) return barBeats;
    return quantizationSteps >= 16 && quantizationSteps % 16 == 0 ? quantizationSteps / 16 * barBeats : quantizationSteps / 4.0;
}
inline bool due(double startBeat, double nowBeat, int bars, int quantizationSteps, double barBeats = beatsPerBar) noexcept {
    const double window = quantumBeats(quantizationSteps, barBeats);
    return nowBeat - startBeat > bars * barBeats - window + 1e-6;
}
} // namespace follow

} // namespace alien
