#pragma once
// What the mastering assistant is set to (T2-03, FINISH-02), saved with the project (format 140): the target, the
// assistant's strength and compressor, and the reference track with the level it plays at.
#include "MasteringTargets.h"
#include "ReferenceTrack.h"
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <optional>

namespace alien::mastering {
struct Settings {
    // Indices below customTarget are alien::mastering::targets.
    static constexpr int customTarget = static_cast<int>(targets.size());
    static constexpr int referenceTrackTarget = customTarget + 1;
    static constexpr double minCustomLufs = -30.0, maxCustomLufs = -6.0;
    static constexpr int maxPathLength = 2048;

    int target{0};
    // The custom loudness target: its loudness, and the balance it was made from. Used only when target is customTarget.
    double customLufs{-14.0}, customTilt{1.5}, customLow{0.0};
    int strength{defaultStrength};   // an index into strengths
    int character{0};                // an index into chainPresets
    reference::Match level{reference::Match::mix};
    juce::String referencePath;      // the reference track's full path, or empty

    static constexpr std::array<const char*, targets.size() + 2> targetIds{
        "streaming", "pop", "hiphop", "rock", "acoustic", "speech", "custom", "reference"};
    static constexpr std::array<const char*, 3> levelIds{"mix", "target", "asIs"};   // indexed like reference::Match
    const char* targetId() const noexcept { return targetIds[static_cast<std::size_t>(target)]; }
    const char* levelId() const noexcept { return levelIds[static_cast<std::size_t>(level)]; }
    static std::optional<int> targetNamed(const juce::String& id) {
        for (std::size_t i = 0; i < targetIds.size(); ++i) if (id == targetIds[i]) return static_cast<int>(i);
        return std::nullopt;
    }
    static std::optional<reference::Match> levelNamed(const juce::String& id) {
        for (std::size_t i = 0; i < levelIds.size(); ++i) if (id == levelIds[i]) return static_cast<reference::Match>(i);
        return std::nullopt;
    }
    bool isDefault() const noexcept { return *this == Settings{}; }
    bool valid() const noexcept {
        return target >= 0 && target <= referenceTrackTarget
            && std::isfinite(customLufs) && customLufs >= minCustomLufs && customLufs <= maxCustomLufs
            && std::isfinite(customTilt) && customTilt >= 0.0 && customTilt <= 6.0
            && std::isfinite(customLow) && customLow >= -12.0 && customLow <= 12.0
            && strength >= 0 && strength < static_cast<int>(strengths.size())
            && character >= 0 && character < static_cast<int>(chainPresets.size())
            && static_cast<std::size_t>(level) < levelIds.size() && referencePath.length() <= maxPathLength;
    }
    bool operator==(const Settings&) const = default;

    // The settings as a project file and a command script write them: every value, under the same names.
    void write(juce::DynamicObject& o) const {
        o.setProperty("target", juce::String(targetId()));
        o.setProperty("customLufs", customLufs); o.setProperty("customTilt", customTilt); o.setProperty("customLow", customLow);
        o.setProperty("strength", strength); o.setProperty("character", character);
        o.setProperty("referenceLevel", juce::String(levelId())); o.setProperty("reference", referencePath);
    }
    // Reads what write() wrote; nothing for a missing, mistyped or out-of-range value.
    static std::optional<Settings> read(const juce::var& value) {
        const auto* o = value.getDynamicObject();
        if (o == nullptr) return std::nullopt;
        const auto text = [o](const char* name) { return o->getProperty(name); };
        const auto number = [](const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); };
        for (const char* name : {"customLufs", "customTilt", "customLow", "strength", "character"})
            if (!number(o->getProperty(name))) return std::nullopt;
        for (const char* name : {"strength", "character"})
            if (const auto v = o->getProperty(name); static_cast<double>(v) != std::floor(static_cast<double>(v))) return std::nullopt;
        if (!text("target").isString() || !text("referenceLevel").isString() || !text("reference").isString()) return std::nullopt;
        const auto targetValue = targetNamed(text("target").toString());
        const auto levelValue = levelNamed(text("referenceLevel").toString());
        if (!targetValue || !levelValue) return std::nullopt;
        Settings s;
        s.target = *targetValue; s.level = *levelValue;
        s.customLufs = static_cast<double>(o->getProperty("customLufs"));
        s.customTilt = static_cast<double>(o->getProperty("customTilt"));
        s.customLow = static_cast<double>(o->getProperty("customLow"));
        s.strength = static_cast<int>(o->getProperty("strength")); s.character = static_cast<int>(o->getProperty("character"));
        s.referencePath = text("reference").toString();
        if (!s.valid()) return std::nullopt;
        return s;
    }
};
} // namespace alien::mastering
