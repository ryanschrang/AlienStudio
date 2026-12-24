#pragma once
#include "CommandEngine.h"
#include <vector>

// PARITY-34 part 6 and REQ-29: "move this parameter with the LFO" (or the envelope follower). A rack macro already carries both and can drive any parameter
// of its rack's devices, so a modulator on one parameter is that macro retargeted: the macro's old parameters stop
// moving, the chosen one follows the macro across its whole range, and the LFO is on. The result is ordinary commands
// (run them as one batch, one Undo step), so it needs no new command, format or audio code.
namespace alien::macro_modulate {
// The macro's old parameters stop moving, the chosen one takes its whole range, and the knob sits where the parameter is
// now, so the modulator moves around the sound the person hears.
inline std::vector<command::Command> retarget(RackStage stage, int rack, int macro, const std::vector<MacroTarget>& currentTargets,
                                              std::uint64_t instance, const juce::String& parameterId, float valueNow) {
    std::vector<command::Command> edits;
    bool already = false;
    for (const auto& t : currentTargets) {
        if (t.instance == instance && t.parameterId == parameterId) { already = true; continue; }
        edits.push_back(command::UnmapRackMacro{stage, rack, macro, t.instance, t.parameterId});
    }
    if (!already) edits.push_back(command::MapRackMacro{stage, rack, macro, instance, parameterId, 0, 1});
    if (!already && valueNow >= 0.0f && valueNow <= 1.0f) edits.push_back(command::SetRackMacro{stage, rack, macro, valueNow});
    return edits;
}

inline std::vector<command::Command> lfoOnParameter(RackStage stage, int rack, int macro, const std::vector<MacroTarget>& currentTargets,
                                                    const MacroLfo& lfo, std::uint64_t instance, const juce::String& parameterId,
                                                    float valueNow = -1.0f) {
    auto edits = retarget(stage, rack, macro, currentTargets, instance, parameterId, valueNow);
    edits.push_back(command::SetMacroLfo{stage, rack, macro, true, lfo.shape, lfo.sync, lfo.rate, lfo.division, lfo.depth, lfo.phase, lfo.fast});
    return edits;
}

// REQ-29: the same for the envelope follower. `source` is SetMacroFollower's number for what is listened to: a Session
// track, returnFollowBase + a return, masterFollow, or -1 to keep what the follower already listens to.
inline std::vector<command::Command> followerOnParameter(RackStage stage, int rack, int macro, const std::vector<MacroTarget>& currentTargets,
                                                         const MacroFollower& f, int source, std::uint64_t instance,
                                                         const juce::String& parameterId, float valueNow = -1.0f) {
    auto edits = retarget(stage, rack, macro, currentTargets, instance, parameterId, valueNow);
    edits.push_back(command::SetMacroFollower{stage, rack, macro, true, source, f.attackMs, f.releaseMs, f.depth, f.gain, f.curve, f.threshold});
    return edits;
}

// REQ-29: the same for a note envelope, started by the notes of Session track `track`.
inline std::vector<command::Command> envelopeOnParameter(RackStage stage, int rack, int macro, const std::vector<MacroTarget>& currentTargets,
                                                         const MacroEnvelope& v, int track, std::uint64_t instance,
                                                         const juce::String& parameterId, float valueNow = -1.0f) {
    auto edits = retarget(stage, rack, macro, currentTargets, instance, parameterId, valueNow);
    edits.push_back(command::SetMacroEnvelope{stage, rack, macro, true, track, v.attackMs, v.decayMs, v.sustain, v.releaseMs, v.depth});
    return edits;
}
// REQ-29: which macro should modulate a parameter chosen on its own, without disturbing what the others move. A macro
// that moves only this parameter is reused; otherwise the first macro that moves nothing and has no modulator, after
// `release` takes the parameter off the macro that shares it. -1: none is free, and nothing is changed.
struct Picked { int macro{-1}; std::vector<command::Command> release; };
inline Picked macroFor(RackStage stage, int rack, const std::array<RackMacro, rackMacroCount>& macros,
                       std::uint64_t instance, const juce::String& parameterId) {
    Picked picked;
    int shared = -1, free = -1;
    for (int m = 0; m < rackMacroCount; ++m) {
        const auto& macro = macros[static_cast<std::size_t>(m)];
        for (const auto& t : macro.targets)
            if (t.instance == instance && t.parameterId == parameterId) {
                if (macro.targets.size() == 1) return {m, {}};
                shared = m;
            }
        if (free < 0 && macro.targets.empty() && !macro.lfo.on && !macro.follower.on && !macro.envelope.on && !macro.shaper.on && !macro.formula.on) free = m;
    }
    picked.macro = free;
    if (free >= 0 && shared >= 0) picked.release.push_back(command::UnmapRackMacro{stage, rack, shared, instance, parameterId});
    return picked;
}
} // namespace alien::macro_modulate
