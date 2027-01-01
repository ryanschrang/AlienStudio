#pragma once
// INST-08: factory presets for the stock effects. A preset is applied to an isolated copy of the effect that starts from
// its current state, so anything that is not a parameter (a learned noise profile, a loaded response) is kept. The
// result is installed with SetPluginPreset, one Undo step. The project stores only the effect's state.
#include "ColourPresets.h"
#include "CorePresets.h"
#include "DevicePresets.h"
#include "DynamicsPresets.h"
#include "InstrumentPresets.h"
#include "ModulationPresets.h"
#include "../PluginState.h"
#include "../StockEffects.h"
#include <cmath>
#include <functional>
#include <string_view>
#include <vector>

namespace alien::stock_presets {
// The owner's choice: on a return track, the time-based effects load nearly all wet-free so the send stays in charge.
inline constexpr float returnTrackMix = 0.2f;
inline bool usesReturnMix(std::string_view effect) {
    return effect == "reverb" || effect == "delay" || effect == "echo" || effect == "graindelay";
}

inline std::vector<const Preset*> forEffect(std::string_view effect) {
    std::vector<const Preset*> found;
    const auto add = [&](std::span<const Preset> table) {
        for (const auto& preset : table)
            if (effect == preset.effect) found.push_back(&preset);
    };
    add(corePresets);
    add(dynamicsPresets);
    add(modulationPresets);
    add(colourPresets);
    add(devicePresets);
    add(instrumentPresets);
    return found;
}

// The stock effect or instrument a saved device is, or empty (an empty slot or a hosted plugin).
inline juce::String effectOf(const PluginState& device) {
    juce::PluginDescription description;
    const auto xml = juce::parseXML(device.descriptionXml);
    return xml && description.loadFromXml(*xml) && stock::isStock(description) ? description.fileOrIdentifier : juce::String{};
}

// The value `preset` gives one parameter, normalised as the parameter takes it.
inline float wanted(const Preset& preset, const juce::RangedAudioParameter& parameter, bool onReturn) {
    const auto id = parameter.getParameterID();
    if (onReturn && id == "mix" && usesReturnMix(preset.effect)) return parameter.convertTo0to1(returnTrackMix);
    for (const auto& value : preset.values)
        if (id == value.parameter) return parameter.convertTo0to1(value.value);
    return parameter.getDefaultValue();
}

// Sound parameters are the automatable ones; a switch such as Denoise's Learn is left as it is.
inline void set(juce::AudioProcessor& effect, const Preset& preset, bool onReturn) {
    for (auto* p : effect.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->isAutomatable())
            ranged->setValueNotifyingHost(wanted(preset, *ranged, onReturn));
}

// Whether the effect's knobs stand where `preset` would put them.
inline bool matches(const juce::AudioProcessor& effect, const Preset& preset, bool onReturn) {
    for (auto* p : effect.getParameters())
        if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->isAutomatable())
            if (std::abs(ranged->getValue() - wanted(preset, *ranged, onReturn)) > 1.0e-4f) return false;
    return true;
}

// Makes the stock device an identifier names, effect or instrument. Tests pass their own.
using Maker = std::function<std::unique_ptr<stock::Effect>(const juce::String&)>;
inline std::unique_ptr<stock::Effect> makeDevice(const juce::String& id) {
    if (auto effect = stock::create(id)) return effect;
    return stock::createInstrument(id);
}

// The state the device `before` becomes once `change` has moved its knobs. It starts from the device's current state, so
// anything that is not a parameter is kept. Empty on success, otherwise why not. The playing device is not touched.
inline juce::String prepareWith(const PluginState& before, const juce::String& id,
                                const std::function<void(juce::AudioProcessor&)>& change, juce::String& state,
                                const Maker& make = makeDevice) {
    state.clear();
    if (effectOf(before) != id) return "That preset is for another effect.";
    auto effect = make(id);
    if (!effect) return "Unknown stock effect.";
    juce::MemoryBlock bytes;
    if (before.stateBase64.isNotEmpty()) {
        if (!bytes.fromBase64Encoding(before.stateBase64)) return "Invalid plugin state data";
        effect->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    }
    change(*effect);
    juce::MemoryBlock result;
    effect->getStateInformation(result);
    state = result.toBase64Encoding();
    return {};
}

// The state `before` becomes with a factory preset loaded.
inline juce::String prepare(const PluginState& before, const Preset& preset, bool onReturn, juce::String& state,
                            const Maker& make = makeDevice) {
    return prepareWith(before, preset.effect, [&](juce::AudioProcessor& effect) { set(effect, preset, onReturn); }, state, make);
}
} // namespace alien::stock_presets
