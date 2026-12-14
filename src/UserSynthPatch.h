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
} // namespace alien::user_synth
