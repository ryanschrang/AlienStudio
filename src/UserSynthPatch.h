#pragma once
#include "SynthEngine.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace alien::user_synth {
enum class ControlScope { common, wavetable, fm, resonator, pluckedString, bowedString, additive, pulse, unison };

struct Control {
    const char* key;
    const char* label;
    double Patch::* field;
    double min, max, step, midpoint;
    ControlScope scope{ControlScope::common};
    bool retrigger{};

    bool appliesTo(const Patch& patch) const noexcept {
        switch (scope) {
            case ControlScope::common: return true;
            case ControlScope::wavetable: return patch.waveform == Waveform::wavetable;
            case ControlScope::fm: return patch.waveform == Waveform::fm;
            case ControlScope::resonator:
                return patch.waveform == Waveform::modal || (patch.waveform == Waveform::string && !patch.stringBow);
            case ControlScope::pluckedString: return patch.waveform == Waveform::string && !patch.stringBow;
            case ControlScope::bowedString: return patch.waveform == Waveform::string && patch.stringBow;
            case ControlScope::additive: return patch.waveform == Waveform::additive;
            case ControlScope::pulse: return patch.waveform == Waveform::pulse;
            case ControlScope::unison: return patch.waveform == Waveform::unison;
    }
        return false;
    }
};
inline constexpr std::array controls{
    Control{"attack", "Attack (s)", &Patch::attack, 0, 10, 0.001, 0.1, ControlScope::common, true},
    Control{"decay", "Decay (s)", &Patch::decay, 0, 10, 0.001, 0.3, ControlScope::common, true},
    Control{"sustain", "Sustain", &Patch::sustain, 0, 1, 0.001, 0.5, ControlScope::common, true},
    Control{"release", "Release (s)", &Patch::release, 0, 10, 0.001, 0.4, ControlScope::common, true},
    Control{"cutoff", "Cutoff (Hz)", &Patch::cutoff, 20, 20000, 1, 1500},
    Control{"wtPosition", "Wavetable position", &Patch::wtPosition, 0, 1, 0.001, 0.5, ControlScope::wavetable},
    Control{"fmRatio", "FM ratio", &Patch::fmRatio, 0.25, 16, 0.01, 2, ControlScope::fm},
    Control{"fmIndex", "FM index", &Patch::fmIndex, 0, 20, 0.01, 3, ControlScope::fm},
    Control{"wtSweep", "Wavetable sweep", &Patch::wtSweep, -1, 1, 0.001, 0, ControlScope::wavetable},
    Control{"wtTime", "Sweep time (s)", &Patch::wtTime, 0.01, 10, 0.001, 0.5, ControlScope::wavetable, true},
    Control{"fmDecay", "FM decay (s)", &Patch::fmDecay, 0.01, 10, 0.001, 0.5, ControlScope::fm, true},
    Control{"hardness", "Strike hardness", &Patch::hardness, 0, 1, 0.001, 0.5, ControlScope::resonator, true},
    Control{"ring", "Ring time (s)", &Patch::ring, 0.01, 10, 0.001, 1, ControlScope::resonator, true},
    Control{"stringPosition", "Pluck position", &Patch::stringPosition, 0.02, 0.5, 0.001, 0.2, ControlScope::pluckedString, true},
    Control{"stringStiffness", "String stiffness", &Patch::stringStiffness, 0, 0.02, 0.00001, 0.001, ControlScope::pluckedString, true},
    Control{"stringBowPressure", "Bow pressure", &Patch::stringBowPressure, 0, 1, 0.001, 0.5, ControlScope::bowedString, true},
    Control{"stringBowSpeed", "Bow speed", &Patch::stringBowSpeed, 0, 1, 0.001, 0.5, ControlScope::bowedString, true},
    Control{"addFade", "Harmonic fade (s)", &Patch::addFade, 0, 10, 0.001, 0.5, ControlScope::additive, true},
    Control{"pulseWidth", "Pulse width", &Patch::pulseWidth, 0.05, 0.5, 0.001, 0.25, ControlScope::pulse, true},
    Control{"pwmDepth", "PWM depth", &Patch::pwmDepth, 0, 1, 0.001, 0.5, ControlScope::pulse, true},
    Control{"pwmRate", "PWM rate (Hz)", &Patch::pwmRate, 0.05, 20, 0.01, 4, ControlScope::pulse, true},
    Control{"unisonDetune", "Unison detune (cents)", &Patch::unisonDetune, 0, 50, 0.1, 12, ControlScope::unison, true}
};
// Older preset files contain only the first eight controls.
inline constexpr std::size_t requiredControlCount = 8;

// INST-04: an additive patch's eight harmonic levels (0..1) are editable too. They are saved as "addLevels", an array of
// eight numbers, only for additive patches; a file without them keeps the factory base's levels.
inline constexpr const char* levelsKey = "addLevels";
inline bool usesLevels(const Patch& patch) noexcept { return patch.waveform == Waveform::additive; }
inline bool validLevels(const Patch& patch) noexcept {
    for (const auto level : patch.addLevels) if (!std::isfinite(level) || level < 0.0f || level > 1.0f) return false;
    return true;
}
inline void writeLevels(juce::DynamicObject& object, const Patch& patch) {
    if (!usesLevels(patch)) return;
    juce::Array<juce::var> levels;
    for (const auto level : patch.addLevels) levels.add(static_cast<double>(level));
    object.setProperty(levelsKey, levels);
}
// False when "addLevels" is present but is not eight numbers from 0 to 1 (an absent one is fine).
inline bool readLevels(const juce::var& value, Patch& patch) {
    if (!value.hasProperty(levelsKey)) return true;
    const auto* levels = value.getProperty(levelsKey, {}).getArray();
    if (!levels || levels->size() != static_cast<int>(patch.addLevels.size())) return false;
    for (std::size_t i = 0; i < patch.addLevels.size(); ++i) {
        const auto& entry = (*levels)[static_cast<int>(i)];
        if (!entry.isDouble() && !entry.isInt()) return false;
        patch.addLevels[i] = static_cast<float>(static_cast<double>(entry));
    }
    return validLevels(patch);
}

struct Preset {
    juce::String name;
    int base{};
    Patch patch{presets[0]};
};

inline bool valid(const Preset& preset) noexcept {
    if (preset.name.isEmpty() || preset.name.length() > 64 || preset.base < 0 || preset.base >= presetCount || !validLevels(preset.patch)) return false;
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
        if (!readLevels(entry, preset.patch) || !valid(preset)) return std::nullopt;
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
        writeLevels(*object, preset.patch);
        data.add(value);
    }
    juce::TemporaryFile temp(file);
    return temp.getFile().replaceWithText(juce::JSON::toString(juce::var(data)))
        && temp.overwriteTargetFileWithTemporary();
}

// Editable continuous fields only: waveform and other factory fields come from `base`.
inline bool sameEditable(const Patch& a, const Patch& b) noexcept {
    for (const auto& control : controls)
        if (a.*control.field != b.*control.field) return false;
    return a.addLevels == b.addLevels;
}

inline bool validLive(int base, const Patch& patch) noexcept {
    if (base < 0 || base >= presetCount || !validLevels(patch)) return false;
    for (const auto& control : controls) {
        const auto value = patch.*control.field;
        if (!std::isfinite(value) || value < control.min || value > control.max) return false;
    }
    return true;
}

// Project / command JSON for a live custom patch (format 119). Writes `base` and every editable control.
inline juce::var toVar(int base, const Patch& patch) {
    juce::var value(new juce::DynamicObject());
    auto* object = value.getDynamicObject();
    object->setProperty("base", base);
    for (const auto& control : controls) object->setProperty(control.key, patch.*control.field);
    writeLevels(*object, patch);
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
    if (!readLevels(value, preset.patch) || !validLive(preset.base, preset.patch)) return std::nullopt;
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
