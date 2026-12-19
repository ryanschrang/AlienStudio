#pragma once
#include "UserSynthPatchControls.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace alien::user_synth {
struct Preset {
    juce::String name;
    int base{};
    Patch patch{presets[0]};
};

inline bool valid(const Preset& preset) noexcept {
    if (preset.name.isEmpty() || preset.name.length() > 64 || preset.base < 0 || preset.base >= presetCount) return false;
    for (const auto& control : controls) {
        const auto value = preset.patch.*control.field;
        if (!std::isfinite(value) || value < control.min || value > control.max) return false;
    }
    return true;
}

inline constexpr int maxPresets = 256;
inline std::optional<std::vector<Preset>> load(const juce::File& file) {
    if (!file.existsAsFile()) return std::vector<Preset>{};
    if (file.getSize() > 1024 * 1024) return std::nullopt;
    const auto data = juce::JSON::parse(file);
    const auto* entries = data.getArray();
    if (!entries || entries->size() > maxPresets) return std::nullopt;
    std::vector<Preset> result;
    for (const auto& entry : *entries) {
        if (!entry.isObject()) return std::nullopt;
        const auto base = entry.getProperty("base", {});
        const auto name = entry.getProperty("name", {});
        if (!base.isInt() || !name.isString()) return std::nullopt;
        const int index = static_cast<int>(base);
        if (index < 0 || index >= presetCount) return std::nullopt;
        Preset preset{name.toString(), index, presets[static_cast<std::size_t>(index)]};
        for (std::size_t i = 0; i < controls.size(); ++i) {
            const auto& control = controls[i];
            if (i >= requiredControlCount && !entry.hasProperty(control.key)) continue;
            const auto value = entry.getProperty(control.key, {});
            if (!value.isDouble() && !value.isInt()) return std::nullopt;
            preset.patch.*control.field = static_cast<double>(value);
        }
        if (!valid(preset)) return std::nullopt;
        result.push_back(std::move(preset));
    }
    return result;
}

inline bool save(const juce::File& file, const std::vector<Preset>& entries) {
    if (entries.size() > maxPresets || !file.getParentDirectory().createDirectory().wasOk()) return false;
    juce::Array<juce::var> data;
    for (const auto& preset : entries) {
        if (!valid(preset)) return false;
        juce::var value(new juce::DynamicObject());
        auto* object = value.getDynamicObject();
        object->setProperty("name", preset.name);
        object->setProperty("base", preset.base);
        for (const auto& control : controls) object->setProperty(control.key, preset.patch.*control.field);
        data.add(value);
    }
    juce::TemporaryFile temp(file);
    return temp.getFile().replaceWithText(juce::JSON::toString(juce::var(data)))
        && temp.overwriteTargetFileWithTemporary();
}

// Project / command JSON for a live custom patch (format 119). Writes `base` and every editable control.
inline juce::var toVar(int base, const Patch& patch) {
    juce::var value(new juce::DynamicObject());
    auto* object = value.getDynamicObject();
    object->setProperty("base", base);
    for (const auto& control : controls) object->setProperty(control.key, patch.*control.field);
    return value;
}

// Reads `base` plus editable controls. Missing optional controls inherit the factory base. Returns nullopt on bad input.
inline std::optional<Preset> fromVar(const juce::var& value) {
    if (!value.isObject()) return std::nullopt;
    const auto base = value.getProperty("base", {});
    if (!base.isInt()) return std::nullopt;
    const int index = static_cast<int>(base);
    if (index < 0 || index >= presetCount) return std::nullopt;
    Preset preset{{}, index, presets[static_cast<std::size_t>(index)]};
    for (std::size_t i = 0; i < controls.size(); ++i) {
        const auto& control = controls[i];
        if (i >= requiredControlCount && !value.hasProperty(control.key)) continue;
        const auto field = value.getProperty(control.key, {});
        if (!field.isDouble() && !field.isInt()) return std::nullopt;
        preset.patch.*control.field = static_cast<double>(field);
    }
        if (!validLive(preset.base, preset.patch)) return std::nullopt;
    return preset;
}

// Message thread publishes; audio thread reads the latest patch without locks or allocation.
struct LivePatchSlot {
    void clear() noexcept { active.store(false, std::memory_order_release); }
    void publish(Patch patch) noexcept {
        buffers[back] = patch;
        back = middle.exchange(back | dirty, std::memory_order_acq_rel) & indexMask;
        active.store(true, std::memory_order_release);
    }
    // Refresh the front slot when a newer publish is waiting, then return whether a custom patch is live.
    bool consume(Patch& out) noexcept {
        if ((middle.load(std::memory_order_acquire) & dirty) != 0)
            front = middle.exchange(front, std::memory_order_acq_rel) & indexMask;
        if (!active.load(std::memory_order_acquire)) return false;
        out = buffers[front];
        return true;
    }
private:
    static constexpr unsigned dirty = 4, indexMask = 3;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<Patch, 3> buffers{};
    std::atomic<unsigned> middle{1};
    unsigned front{}, back{2};
    std::atomic<bool> active{false};
};
} // namespace alien::user_synth
