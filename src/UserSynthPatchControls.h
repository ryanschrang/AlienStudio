#pragma once
#include "SynthEngine.h"
#include <string_view>

namespace alien::user_synth {
enum class ControlScope { common, wavetable, fm, resonator, pluckedString, bowedString, additive, pulse, unison, modal };

struct Control {
    const char* key;
    const char* label;
    double Patch::* field;
    double min, max, step, midpoint;
    ControlScope scope{ControlScope::common};
    bool retrigger{};

    bool appliesTo(const Patch& patch) const noexcept { return inScope(scope, patch); }
    static bool inScope(ControlScope scope, const Patch& patch) noexcept {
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
            case ControlScope::modal: return patch.waveform == Waveform::modal;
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
    Control{"unisonDetune", "Unison detune (cents)", &Patch::unisonDetune, 0, 50, 0.1, 12, ControlScope::unison, true},
    // INST-09: the second sound in every voice (the wave itself is the "layerWave" choice below).
    Control{"layerSemitones", "Layer pitch (semitones)", &Patch::layerSemitones, -24, 24, 0.01, 0, ControlScope::common, true},
    Control{"layerDetune", "Layer detune (cents)", &Patch::layerDetune, -100, 100, 0.01, 0, ControlScope::common, true},
    Control{"layerMix", "Layer mix", &Patch::layerMix, 0, 1, 0.001, 0.5, ControlScope::common, true},
    Control{"layerPressure", "Layer pressure", &Patch::layerPressure, -1, 1, 0.001, 0, ControlScope::common, true},
    // PARITY-15: the filter's resonance and envelope.
    Control{"resonance", "Filter resonance", &Patch::resonance, 0, 1, 0.001, 0.5},
    Control{"filterEnv", "Filter env (octaves)", &Patch::filterEnv, -4, 4, 0.01, 0},
    Control{"filterAttack", "Filter attack (s)", &Patch::filterAttack, 0, 10, 0.001, 0.1, ControlScope::common, true},
    Control{"filterDecay", "Filter decay (s)", &Patch::filterDecay, 0, 10, 0.001, 0.3, ControlScope::common, true},
    Control{"filterSustain", "Filter sustain", &Patch::filterSustain, 0, 1, 0.001, 0.5, ControlScope::common, true},
    Control{"filterRelease", "Filter release (s)", &Patch::filterRelease, 0, 10, 0.001, 0.4, ControlScope::common, true}
};
// PARITY-15: the filter settings are written only once one of them has been changed, so other patches save as before.
inline bool usesFilter(const Patch& patch) noexcept {
    const Patch plain{};
    return patch.resonance != plain.resonance || patch.filterEnv != plain.filterEnv || patch.filterAttack != plain.filterAttack
        || patch.filterDecay != plain.filterDecay || patch.filterSustain != plain.filterSustain || patch.filterRelease != plain.filterRelease;
}
inline bool written(const Control& control, const Patch& patch) noexcept {
    const std::string_view key = control.key;
    const bool filter = key == "resonance" || key.substr(0, 6) == "filter";
    return !filter || usesFilter(patch);
}
// Older preset files contain only the first eight controls.
inline constexpr std::size_t requiredControlCount = 8;

// INST-05: whole-number choices (an index into a list, so a drop-down rather than a slider). Saved under `key` only for a
// patch the choice applies to; a file without the key keeps the factory base's value, so older files load as before.
struct IntControl {
    const char* key;
    const char* label;
    int Patch::* field;
    int min, max;
    ControlScope scope{ControlScope::common};
    bool appliesTo(const Patch& patch) const noexcept { return Control::inScope(scope, patch); }
};
inline constexpr std::array intControls{
    IntControl{"material", "Material", &Patch::material, 0, modal::materialCount - 1, ControlScope::modal},
    IntControl{"layerWave", "Layer wave", &Patch::layerWave, 0, layerwave::count - 1, ControlScope::common}   // INST-09
};
inline bool validInts(const Patch& patch) noexcept {
    for (const auto& control : intControls)
        if (patch.*control.field < control.min || patch.*control.field > control.max) return false;
    return true;
}

// INST-04: an additive patch's eight harmonic levels (0..1) are editable too. They are saved as "addLevels", an array of
// eight numbers, only for additive patches; a file without them keeps the factory base's levels.
inline bool usesLevels(const Patch& patch) noexcept { return patch.waveform == Waveform::additive; }
inline bool validLevels(const Patch& patch) noexcept {
    for (const auto level : patch.addLevels) if (!std::isfinite(level) || level < 0.0f || level > 1.0f) return false;
    return true;
}
// Editable continuous fields only: waveform and other factory fields come from `base`.
inline bool sameEditable(const Patch& a, const Patch& b) noexcept {
    for (const auto& control : controls)
        if (a.*control.field != b.*control.field) return false;
    for (const auto& control : intControls)
        if (a.*control.field != b.*control.field) return false;
    return a.addLevels == b.addLevels && a.wtUser == b.wtUser;
}

inline bool validLive(int base, const Patch& patch) noexcept {
    if (base < 0 || base >= presetCount || !validLevels(patch) || !validInts(patch)) return false;
    for (const auto& control : controls) {
        const auto value = patch.*control.field;
        if (!std::isfinite(value) || value < control.min || value > control.max) return false;
    }
    return true;
}

} // namespace alien::user_synth
