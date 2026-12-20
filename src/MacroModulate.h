#pragma once
#include "CommandEngine.h"
#include <vector>

// PARITY-34 part 6: "move this parameter with the LFO". A rack macro already carries an LFO and can drive any parameter
// of its rack's devices, so a modulator on one parameter is that macro retargeted: the macro's old parameters stop
// moving, the chosen one follows the macro across its whole range, and the LFO is on. The result is ordinary commands
// (run them as one batch, one Undo step), so it needs no new command, format or audio code.
namespace alien::macro_modulate {
inline std::vector<command::Command> lfoOnParameter(RackStage stage, int rack, int macro, const std::vector<MacroTarget>& currentTargets,
                                                    const MacroLfo& lfo, std::uint64_t instance, const juce::String& parameterId,
                                                    float valueNow = -1.0f) {
    std::vector<command::Command> edits;
    bool already = false;
    for (const auto& t : currentTargets) {
        if (t.instance == instance && t.parameterId == parameterId) { already = true; continue; }
        edits.push_back(command::UnmapRackMacro{stage, rack, macro, t.instance, t.parameterId});
    }
    if (!already) edits.push_back(command::MapRackMacro{stage, rack, macro, instance, parameterId, 0, 1});
    // The knob sits where the parameter is now, so the LFO swings around the sound the person hears.
    if (!already && valueNow >= 0.0f && valueNow <= 1.0f) edits.push_back(command::SetRackMacro{stage, rack, macro, valueNow});
    edits.push_back(command::SetMacroLfo{stage, rack, macro, true, lfo.shape, lfo.sync, lfo.rate, lfo.division, lfo.depth, lfo.phase});
    return edits;
}
} // namespace alien::macro_modulate
