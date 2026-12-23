#pragma once
#include "SynthEngine.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

namespace alien::user_synth {
enum class ControlScope { common, wavetable, fm, resonator, pluckedString, bowedString, additive, pulse, unison, modal, operators };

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
            case ControlScope::operators: return patch.waveform == Waveform::operators;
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
    Control{"filterRelease", "Filter release (s)", &Patch::filterRelease, 0, 10, 0.001, 0.4, ControlScope::common, true},
    // PARITY-15: the LFO rates and the matrix amounts.
    Control{"lfo1Rate", "LFO 1 rate (Hz)", &Patch::lfo1Rate, 0.05, 20, 0.01, 4},
    Control{"lfo2Rate", "LFO 2 rate (Hz)", &Patch::lfo2Rate, 0.05, 20, 0.01, 4},
    Control{"modAmount1", "Mod 1 amount", &Patch::modAmount1, -1, 1, 0.001, 0},
    Control{"modAmount2", "Mod 2 amount", &Patch::modAmount2, -1, 1, 0.001, 0},
    Control{"modAmount3", "Mod 3 amount", &Patch::modAmount3, -1, 1, 0.001, 0},
    Control{"modAmount4", "Mod 4 amount", &Patch::modAmount4, -1, 1, 0.001, 0},
    // PARITY-15: the synth's own effects.
    Control{"fxDrive", "Drive", &Patch::fxDrive, 0, 1, 0.001, 0.5},
    Control{"fxCrush", "Bit crush", &Patch::fxCrush, 0, 1, 0.001, 0.5},
    Control{"fxChorus", "Chorus", &Patch::fxChorus, 0, 1, 0.001, 0.5},
    Control{"fxChorusRate", "Chorus rate (Hz)", &Patch::fxChorusRate, 0.05, 5, 0.01, 1},
    // INST-04 operator FM (the routing and the operators themselves are below).
    Control{"fmFeedback", "Feedback", &Patch::fmFeedback, 0, 1, 0.001, 0.5, ControlScope::operators, true}
};
// PARITY-15: the filter settings are written only once one of them has been changed, so other patches save as before.
inline bool usesFilter(const Patch& patch) noexcept {
    const Patch plain{};
    return patch.resonance != plain.resonance || patch.filterEnv != plain.filterEnv || patch.filterAttack != plain.filterAttack
        || patch.filterDecay != plain.filterDecay || patch.filterSustain != plain.filterSustain || patch.filterRelease != plain.filterRelease;
}

// PARITY-15: a continuous control by its saved key, and its value as a 0 to 1 position with the slider's own curve.
inline const Control* controlFor(std::string_view key) noexcept {
    for (const auto& control : controls)
        if (key == control.key) return &control;
    return nullptr;
}
inline double controlSkew(const Control& control) noexcept {
    return control.midpoint > control.min && control.midpoint < control.max
        ? std::log(0.5) / std::log((control.midpoint - control.min) / (control.max - control.min)) : 1.0;
}
inline float controlPosition(const Control& control, const Patch& patch) noexcept {
    const double part = std::clamp((static_cast<double>(patch.*control.field) - control.min) / (control.max - control.min), 0.0, 1.0);
    return static_cast<float>(std::pow(part, controlSkew(control)));
}
inline void setControlPosition(const Control& control, Patch& patch, float position) noexcept {
    const double part = std::pow(std::clamp(static_cast<double>(position), 0.0, 1.0), 1.0 / controlSkew(control));
    patch.*control.field = std::clamp(static_cast<float>(control.min + part * (control.max - control.min)),
                                      static_cast<float>(control.min), static_cast<float>(control.max));
}

// The patch a track's built-in synth plays, or none for a track that plays something else.
template <class Settings> std::optional<Patch> synthPatchOf(const Settings& s) {
    if (s.instrument != 0 || s.preset < 0 || s.preset >= presetCount) return std::nullopt;
    return s.usesCustomPatch ? s.customPatch : presets[static_cast<std::size_t>(s.preset)];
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
    IntControl{"layerWave", "Layer wave", &Patch::layerWave, 0, layerwave::count - 1, ControlScope::common},   // INST-09
    // PARITY-15: the LFO shapes and each matrix slot's source and target.
    IntControl{"lfo1Shape", "LFO 1 shape", &Patch::lfo1Shape, 0, lfoshape::count - 1},
    IntControl{"lfo2Shape", "LFO 2 shape", &Patch::lfo2Shape, 0, lfoshape::count - 1},
    IntControl{"modSource1", "Mod 1 source", &Patch::modSource1, 0, modsource::count - 1},
    IntControl{"modSource2", "Mod 2 source", &Patch::modSource2, 0, modsource::count - 1},
    IntControl{"modSource3", "Mod 3 source", &Patch::modSource3, 0, modsource::count - 1},
    IntControl{"modSource4", "Mod 4 source", &Patch::modSource4, 0, modsource::count - 1},
    IntControl{"modTarget1", "Mod 1 target", &Patch::modTarget1, 0, modtarget::count - 1},
    IntControl{"modTarget2", "Mod 2 target", &Patch::modTarget2, 0, modtarget::count - 1},
    IntControl{"modTarget3", "Mod 3 target", &Patch::modTarget3, 0, modtarget::count - 1},
    IntControl{"modTarget4", "Mod 4 target", &Patch::modTarget4, 0, modtarget::count - 1},
    IntControl{"fmAlgorithm", "Routing", &Patch::fmAlgorithm, 0, fm::algorithmCount - 1, ControlScope::operators}   // INST-04
};
// PARITY-15: the LFO and matrix settings, saved together once any of them has been changed.
inline bool isModulationKey(std::string_view key) noexcept { return key.substr(0, 3) == "lfo" || key.substr(0, 3) == "mod"; }
inline bool usesModulation(const Patch& patch) noexcept {
    const Patch plain{};
    if (patch.lfo1Rate != plain.lfo1Rate || patch.lfo2Rate != plain.lfo2Rate || patch.lfo1Shape != 0 || patch.lfo2Shape != 0) return true;
    for (const auto& slot : modSlots(patch))
        if (slot.source != 0 || slot.target != 0 || slot.amount != 0.0) return true;
    return false;
}
inline bool usesEffects(const Patch& patch) noexcept {
    return patch.fxDrive != 0.0 || patch.fxCrush != 0.0 || patch.fxChorus != 0.0 || patch.fxChorusRate != Patch{}.fxChorusRate;
}
inline bool written(const char* name, const Patch& patch) noexcept {
    const std::string_view key = name;
    if (key == "resonance" || key.substr(0, 6) == "filter") return usesFilter(patch);
    if (isModulationKey(key)) return usesModulation(patch);
    if (key.substr(0, 2) == "fx") return usesEffects(patch);
    if (key == "fmFeedback") return patch.waveform == Waveform::operators;
    return true;
}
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
// INST-04: each operator's settings, saved as "fmOperators" (six rows of these seven numbers) for operator FM patches.
struct OperatorControl {
    const char* label;
    double fm::Operator::* field;
    double min, max, step, midpoint;
};
inline constexpr std::array<OperatorControl, 7> operatorControls{{
    {"Operator ratio", &fm::Operator::ratio, 0.25, 32, 0.01, 4},
    {"Operator detune (cents)", &fm::Operator::detune, -100, 100, 0.1, 0},
    {"Operator level", &fm::Operator::level, 0, 1, 0.001, 0.5},
    {"Operator attack (s)", &fm::Operator::attack, 0, 10, 0.001, 0.1},
    {"Operator decay (s)", &fm::Operator::decay, 0, 10, 0.001, 0.5},
    {"Operator sustain", &fm::Operator::sustain, 0, 1, 0.001, 0.5},
    {"Operator release (s)", &fm::Operator::release, 0, 10, 0.001, 0.4}
}};
inline bool validOperators(const Patch& patch) noexcept {
    for (const auto& op : patch.fmOps)
        for (const auto& control : operatorControls) {
            const double value = op.*control.field;
            if (!std::isfinite(value) || value < control.min || value > control.max) return false;
        }
    return true;
}

// Editable continuous fields only: waveform and other factory fields come from `base`.
inline bool sameEditable(const Patch& a, const Patch& b) noexcept {
    for (const auto& control : controls)
        if (a.*control.field != b.*control.field) return false;
    for (const auto& control : intControls)
        if (a.*control.field != b.*control.field) return false;
    return a.addLevels == b.addLevels && a.fmOps == b.fmOps && a.wtUser == b.wtUser;
}

inline bool validLive(int base, const Patch& patch) noexcept {
    if (base < 0 || base >= presetCount || !validLevels(patch) || !validOperators(patch) || !validInts(patch)) return false;
    for (const auto& control : controls) {
        const auto value = patch.*control.field;
        if (!std::isfinite(value) || value < control.min || value > control.max) return false;
    }
    return true;
}

} // namespace alien::user_synth
