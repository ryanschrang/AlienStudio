#pragma once
#include "AutomationClips.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// T1-07 / PARITY-18: linked automation stamps. A stamp remembers which clip was written where. The clips live in the
// project (a pool, by name), so editing one clip rewrites every lane range stamped from it, as one Undo step.
// The lane keeps its ordinary points: playback and export read them as before and only the editing is linked.
// A stamp names a Session track by its stable id (so deleting or moving other tracks does not shift it) or a plugin
// parameter by its instance id; macro and MIDI effect lanes cannot be stamped as links.
namespace alien::automation_links {
inline constexpr std::size_t maxClips = 64;
inline constexpr std::size_t maxStamps = 256;
inline constexpr int maxRepeats = 64;

struct Stamp {
    std::string clip;                 // name of a clip in the pool
    std::uint64_t track{};            // stable id of the Session track for a track lane; 0 for a plugin lane
    automation::Parameter parameter{automation::Parameter::volume};   // track lane
    std::uint64_t instance{};         // plugin instance for a plugin lane; 0 for a track lane
    std::string parameterId;
    std::int64_t start{};             // first tick written
    std::int64_t span{1};             // ticks the stamp covers, across all repeats
    int repeats{1};
    float low{0.0f}, high{1.0f};      // the lane values the clip's 0 and 1 map to
    bool operator==(const Stamp&) const = default;

    bool onPlugin() const noexcept { return instance != 0; }
    bool valid() const noexcept {
        if (!automation_clips::validName(clip) || start < 0 || span < 1 || span > automation_clips::maxLength - start || repeats < 1 || repeats > maxRepeats
            || !std::isfinite(low) || !std::isfinite(high) || low > high) return false;
        if (onPlugin()) return track == 0 && !parameterId.empty() && parameterId.size() <= 1024 && parameterId.find('\0') == std::string::npos;
        return track != 0 && parameterId.empty() && automation::validParameter(parameter);
    }
};

struct Links {
    std::vector<automation_clips::Clip> pool;
    std::vector<Stamp> stamps;

    bool empty() const noexcept { return pool.empty() && stamps.empty(); }
    const automation_clips::Clip* find(const std::string& name) const noexcept {
        for (const auto& clip : pool) if (clip.name == name) return &clip;
        return nullptr;
    }
    bool valid() const noexcept {
        if (pool.size() > maxClips || stamps.size() > maxStamps) return false;
        for (std::size_t i = 0; i < pool.size(); ++i) {
            if (!automation_clips::valid(pool[i])) return false;
            for (std::size_t j = i + 1; j < pool.size(); ++j) if (pool[j].name == pool[i].name) return false;
        }
        return std::all_of(stamps.begin(), stamps.end(), [this](const Stamp& s) { return s.valid() && find(s.clip) != nullptr; });
    }
    bool operator==(const Links&) const = default;
};
} // namespace alien::automation_links
