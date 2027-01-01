#pragma once
// INST-08: the script form of SetPluginPreset, loading a factory preset. The command names the device by where it is
// and the preset by its stable id; the state is prepared from what the document holds and installed like the panel's
// Presets button installs it. A caller with live racks captures them first and rebuilds them after.
#include "../PluginPresetCommands.h"
#include "StockPresets.h"

namespace alien::factory_preset {
// Fills `out` with the edit that loads `preset` there. Empty on success, otherwise why not.
inline juce::String prepare(const ProjectDocument& d, RackStage stage, int rack, int slot, const juce::String& preset,
                            preset_edit::Prepared& out) {
    const auto target = preset_edit::capture(d, stage, rack, slot);
    if (!target.instance) return "There is no effect or instrument there.";
    if (const auto why = preset_edit::targetRefusal(d, target); why.isNotEmpty()) return why;
    const auto& before = preset_edit::deviceAt(d, target);
    const auto effect = stock_presets::effectOf(before);
    if (effect.isEmpty()) return "Factory presets are for Alien Studio's own effects and instruments.";
    const auto presets = stock_presets::forEffect(effect.toRawUTF8());
    juce::StringArray ids;
    for (const auto* found : presets) {
        if (preset == found->id) {
            out = {target, before, {}};
            return stock_presets::prepare(before, *found, stage == RackStage::returnTrack, out.state);
        }
        ids.add(found->id);
    }
    return ids.isEmpty() ? "\"" + effect + "\" has no factory presets."
                         : "\"" + effect + "\" has no factory preset \"" + preset + "\". It has: " + ids.joinIntoString(", ") + ".";
}
// The SetPluginPreset command that asks for `preset` there.
inline preset_edit::Prepared request(RackStage stage, int rack, int slot, const juce::String& preset) {
    preset_edit::Prepared edit;
    edit.factory = preset_edit::FactoryRequest{stage, rack, slot, preset};
    return edit;
}
inline juce::String prepare(const ProjectDocument& d, const preset_edit::FactoryRequest& r, preset_edit::Prepared& out) {
    return prepare(d, r.stage, r.rack, r.slot, r.preset, out);
}
} // namespace alien::factory_preset
