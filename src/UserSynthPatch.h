#pragma once
#include "SynthEngine.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace alien::user_synth {
struct Control {
    const char* key;
    const char* label;
    double Patch::* field;
    double min, max, step, midpoint;
};
inline constexpr std::array controls{
    Control{"attack", "Attack (s)", &Patch::attack, 0, 10, 0.001, 0.1},
    Control{"decay", "Decay (s)", &Patch::decay, 0, 10, 0.001, 0.3},
    Control{"sustain", "Sustain", &Patch::sustain, 0, 1, 0.001, 0.5},
    Control{"release", "Release (s)", &Patch::release, 0, 10, 0.001, 0.4},
    Control{"cutoff", "Cutoff (Hz)", &Patch::cutoff, 20, 20000, 1, 1500},
    Control{"wtPosition", "Wavetable position", &Patch::wtPosition, 0, 1, 0.001, 0.5},
    Control{"fmRatio", "FM ratio", &Patch::fmRatio, 0.25, 16, 0.01, 2},
    Control{"fmIndex", "FM index", &Patch::fmIndex, 0, 20, 0.01, 3}
};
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
        for (const auto& control : controls) {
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
} // namespace alien::user_synth
