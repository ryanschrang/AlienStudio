#pragma once
#include "SidechainCommands.h"
#include "StockEffects.h"
#include <type_traits>

// Pure document edits for the devices in a plugin rack. The controller and command
// Preview share them, so what Preview predicts is what the live edit does. They never
// touch a plugin: the host captures live state first and rebuilds the racks afterwards.
namespace alien::device_edit {
inline constexpr int instrumentSlot = -1;
inline constexpr int midiEffectSlot = -100;   // REQ-02: a track's MIDI effect (insert, remove, bypass)
inline constexpr int maxEffects = maxEffectSlots;

// addLayer, removeLayer and setLayer edit a track's instrument layers (instrument racks part 2): `slot` is the layer.
// addLayerEffect and removeLayerEffect edit a layer's own FX (part 3): `slot` is the layer, `to` the effect removed.
// setChains, setChainMix and setChain edit the rack's parallel chains (ROADMAP 6.3): setChains turns the chains on (2 to 4) or off
// setPatcher (PARITY-37) edits the rack's Patcher graph: `patchOp` 0 turns it off, 1 on (wired in series), 2 connects `slot` to `to` at level `gain`, 3 disconnects them (-1 is the rack's input, -2 its output).
// (0) and sets the selector; setChainMix sets one chain's level, pan and mute; setChain moves an FX slot to a chain.
enum class Kind { insert, remove, move, bypass, addLayer, removeLayer, setLayer, addLayerEffect, removeLayerEffect, setChains, setChainMix, setChain, label, setPostFader, setPatcher };   // label (REQ-16): give a device a name of the user's
struct Edit {
    Kind kind{Kind::remove};
    RackStage stage{RackStage::track};
    int rack{-1};                 // a track, return slot or bus slot; 0 for the master
    int slot{instrumentSlot};     // an FX slot, or the instrument slot on a track; a layer for the layer kinds
    int to{-1};                   // move: the FX slot it ends up in
    bool bypassed{};              // bypass: the new state
    PluginState device;           // insert, addLayer: carries its identity, so Preview and execute agree
    int lowKey{0}, highKey{127};  // addLayer, setLayer
    float gain{1.0f};             // addLayer, setLayer
    int lowVelocity{1}, highVelocity{127};   // addLayer, setLayer
    int transpose{0};                        // addLayer, setLayer
    int chains{0};                           // setChains: 0 for a serial rack, else 2 to 4
    int chain{0};                            // setChainMix, setChain
    float pan{0.0f};                         // setChainMix (the level is `gain`)
    bool mute{false};                        // setChainMix
    bool selectorOn{false};                  // setChains
    float selector{0.0f};                    // setChains
    float crossover{0.0f};                   // setChainMix: the edge above the chain in a frequency split, Hz (0 = default)
    bool freqSplit{false};                   // setChains: each chain hears one band of the signal (PARITY-37)
    int patchOp{0};                          // setPatcher
    bool midSide{false};                     // setChains: two chains that hear the mid and the side (PARITY-37)
    juce::String label;                      // label: the new name, empty to go back to the plugin's own
};
inline bool patchKind(Kind k) noexcept { return k == Kind::setPatcher; }
inline bool chainKind(Kind k) noexcept { return k == Kind::setChains || k == Kind::setChainMix || k == Kind::setChain; }
inline bool layerKind(Kind k) noexcept {
    return k == Kind::addLayer || k == Kind::removeLayer || k == Kind::setLayer || k == Kind::addLayerEffect || k == Kind::removeLayerEffect;
}

inline bool identityUsed(const ProjectDocument& d, std::uint64_t id) {
    const auto inRack = [id](const PluginRackState& rack) {
        if (rack.instrument.instanceId == id) return true;
        for (const auto& midi : rack.midiEffect) if (midi.instanceId == id) return true;
        if (std::any_of(rack.layers.begin(), rack.layers.end(), [id](const InstrumentLayer& l) { return l.has(id); })) return true;
        return std::any_of(rack.effects.begin(), rack.effects.end(), [id](const PluginState& effect) { return effect.instanceId == id; });
    };
    if (inRack(d.masterPlugins)) return true;
    for (const auto& track : d.tracks) if (inRack(track.plugins)) return true;
    for (const auto& slot : d.returns) if (slot.used && inRack(slot.plugins)) return true;
    for (const auto& slot : d.buses) if (slot.used && inRack(slot.plugins)) return true;
    return false;
}

inline juce::String missingDevice(const PluginRackState& rack, RackStage stage, int slot) {
    if (slot == instrumentSlot) {
        if (stage != RackStage::track) return "Only a track has an instrument slot.";
        return rack.instrument.descriptionXml.isEmpty() ? "This track has no instrument." : juce::String{};
    }
    if (slot == midiEffectSlot) return rack.midiEffect.empty() ? juce::String("This track has no MIDI effect.") : juce::String{};
    return slot >= 0 && slot < static_cast<int>(rack.effects.size()) ? juce::String{} : "There is no effect in FX slot " + juce::String(slot + 1) + ".";
}

inline juce::String refusal(const ProjectDocument& d, const Edit& e) {
    const auto* rack = sidechain_edit::rackOf(d, e.stage, e.rack);
    if (rack == nullptr) return "There is no plugin rack " + juce::String(e.rack) + " of that kind.";
    if (e.stage == RackStage::track && d.tracks[static_cast<std::size_t>(e.rack)].settings.frozen()) return "Unfreeze the track before editing its instrument or effects.";
    if (e.kind == Kind::setPostFader) {
        if (e.stage != RackStage::track) return "Only a track has post-fader effects.";
        if (rack->parallel.routed() && e.to != 0) return "Turn off parallel chains or the Patcher first.";
        return e.to >= 0 && e.to <= static_cast<int>(rack->effects.size()) ? juce::String{} : "This track has " + juce::String(static_cast<int>(rack->effects.size())) + " FX.";
    }
    if (patchKind(e.kind)) {
        const int fx = static_cast<int>(rack->effects.size());
        const auto& patch = rack->parallel.patch;
        if (e.patchOp < 0 || e.patchOp > 3) return "The Patcher is turned off (0), on (1), or connects (2) or disconnects (3) two nodes.";
        if (e.patchOp == 0) return {};
        if (e.patchOp == 1) {
            if (rack->parallel.active()) return "Turn off parallel chains first.";
            if (fx > patcher::maxFx) return "A patched rack holds at most " + juce::String(patcher::maxFx) + " FX.";
            return rack->postFader != 0 ? "Run every FX pre-fader before turning on the Patcher." : juce::String{};
        }
        if (!patch.on) return "Turn on the Patcher first.";
        if (e.patchOp == 3) return patch.find(e.slot, e.to) >= 0 ? juce::String{} : "Those two are not connected.";
        if (!std::isfinite(e.gain) || e.gain < 0.0f || e.gain > patcher::maxGain) return "A connection's level goes from 0 to +12 dB (0 to 4).";
        auto trial = patch;
        if (!trial.connect(e.slot, e.to, e.gain, fx)) return patch.count >= patcher::maxEdges && patch.find(e.slot, e.to) < 0 ? "The Patcher holds at most " + juce::String(patcher::maxEdges) + " connections."
            : "That connection is not allowed: it would make a loop, or one end is not a node of this rack.";
        return {};
    }
    if (chainKind(e.kind)) {
        if (e.kind == Kind::setChains) {
            if (rack->parallel.patch.on && e.chains != 0) return "Turn off the Patcher first.";
            if (e.chains != 0 && (e.chains < 2 || e.chains > maxParallelChains)) return "A rack has 0 (no parallel chains) or 2 to " + juce::String(maxParallelChains) + " chains.";
            if (!std::isfinite(e.selector) || e.selector < 0.0f || e.selector > 1.0f) return "The chain selector goes from 0 to 1.";
            if (e.selectorOn && e.chains == 0) return "The chain selector needs parallel chains.";
            if (e.freqSplit && (e.chains < 2 || e.selectorOn || e.midSide)) return "A frequency split is 2 to 4 chains, without the chain selector or a mid/side split.";
            if (e.midSide && (e.chains != 2 || e.selectorOn)) return "A mid/side split is exactly two chains, without the chain selector.";
            return {};
        }
        if (!rack->parallel.active()) return "Turn on parallel chains first.";
        if (e.chain < 0 || e.chain >= rack->parallel.chains) return "There is no chain " + juce::String(e.chain + 1) + " (this rack has " + juce::String(rack->parallel.chains) + ").";
        if (e.kind == Kind::setChain) return e.slot >= 0 && e.slot < static_cast<int>(rack->effects.size()) ? juce::String{} : "There is no effect in FX slot " + juce::String(e.slot + 1) + ".";
        if (!std::isfinite(e.gain) || e.gain < 0.0f || e.gain > ChainMix::maxGain) return "A chain's level goes from 0 to +12 dB (0 to 4).";
        if (!std::isfinite(e.pan) || e.pan < -1.0f || e.pan > 1.0f) return "A chain's pan goes from -1 (left) to +1 (right).";
        if (e.kind == Kind::setChainMix && e.crossover != 0.0f) {
            if (!rack->parallel.freqSplit) return "Only a frequency split has crossovers.";
            if (!std::isfinite(e.crossover) || e.crossover < 20.0f || e.crossover > 20000.0f) return "A crossover goes from 20 Hz to 20 kHz.";
            if (e.chain >= rack->parallel.chains - 1) return "The last band has no crossover above it.";
            auto after = rack->parallel; after.mix[static_cast<std::size_t>(e.chain)].crossover = e.crossover;
            for (int c = 1; c < after.chains - 1; ++c) if (!(after.edge(c) > after.edge(c - 1))) return "Each crossover must be above the one before.";
        }
        return {};
    }
    if (layerKind(e.kind)) {
        if (e.stage != RackStage::track) return "Only a track has instrument layers.";
        const int layers = static_cast<int>(rack->layers.size());
        if (e.kind == Kind::addLayerEffect || e.kind == Kind::removeLayerEffect) {
            if (e.slot < 0 || e.slot >= layers) return "This track has no layer " + juce::String(e.slot + 1) + ".";
            const auto& fx = rack->layers[static_cast<std::size_t>(e.slot)].effects;
            if (e.kind == Kind::removeLayerEffect)
                return e.to >= 0 && e.to < static_cast<int>(fx.size()) ? juce::String{} : "Layer " + juce::String(e.slot + 1) + " has no FX " + juce::String(e.to + 1) + ".";
            const auto xml = e.device.descriptionXml.isEmpty() ? nullptr : juce::parseXML(e.device.descriptionXml);
            if (xml == nullptr || !xml->hasTagName("PLUGIN") || !e.device.valid() || e.device.sidechain != -1) return "That is not a usable plugin description.";
            if (xml->getBoolAttribute("isInstrument")) return "A layer's FX are effects; add an instrument as a layer of its own.";
            if (static_cast<int>(fx.size()) >= maxLayerEffects) return "A layer has at most " + juce::String(maxLayerEffects) + " FX.";
            return identityUsed(d, e.device.instanceId) ? "That device is already in the project." : juce::String{};
        }
        if (e.kind != Kind::removeLayer) {
            if (e.lowKey < 0 || e.highKey > 127 || e.lowKey > e.highKey) return "A layer plays a key range from 0 to 127, its lowest key first.";
            if (!std::isfinite(e.gain) || e.gain < 0.0f || e.gain > InstrumentLayer::maxGain) return "A layer's level is from 0 to 4 (+12 dB).";
            if (e.lowVelocity < 1 || e.highVelocity > 127 || e.lowVelocity > e.highVelocity) return "A layer plays velocities from 1 to 127, its lowest first.";
            if (e.transpose < -InstrumentLayer::maxTranspose || e.transpose > InstrumentLayer::maxTranspose) return "A layer is transposed by -24 to +24 semitones.";
            if (e.kind == Kind::addLayer) {
                const auto xml = e.device.descriptionXml.isEmpty() ? nullptr : juce::parseXML(e.device.descriptionXml);
                if (xml == nullptr || !xml->hasTagName("PLUGIN") || !InstrumentLayer{e.device, e.lowKey, e.highKey, e.gain, {}, e.lowVelocity, e.highVelocity, e.transpose}.valid()) return "That is not a usable plugin description.";
                if (!xml->getBoolAttribute("isInstrument")) return "A layer is an instrument; effects go in FX slots.";
                if (layers >= maxInstrumentLayers) return "A track has at most " + juce::String(maxInstrumentLayers) + " instrument layers.";
                return identityUsed(d, e.device.instanceId) ? "That device is already in the project." : juce::String{};
            }
        }
        return e.slot >= 0 && e.slot < layers ? juce::String{} : "This track has no layer " + juce::String(e.slot + 1) + ".";
    }
    const int count = static_cast<int>(rack->effects.size());
    if (e.kind == Kind::insert) {
        const auto xml = e.device.descriptionXml.isEmpty() ? nullptr : juce::parseXML(e.device.descriptionXml);
        if (xml == nullptr || !xml->hasTagName("PLUGIN") || !e.device.valid()) return "That is not a usable plugin description.";
        const bool instrument = xml->getBoolAttribute("isInstrument");
        if (e.slot == midiEffectSlot) {
            if (e.stage != RackStage::track) return "Only a track has a MIDI effect slot.";
            if (instrument) return "A MIDI effect cannot be an instrument.";
            if (juce::PluginDescription d; d.loadFromXml(*xml) && stock::isStock(d)) return "The MIDI effect slot takes third-party plugins.";
            if (!rack->midiEffect.empty()) return "Remove this track's MIDI effect first.";
        } else if (e.slot == instrumentSlot) {
            if (e.stage != RackStage::track) return "Only a track has an instrument slot.";
            if (!instrument) return "Select an instrument for the instrument slot, or an FX plugin for Add FX.";
        } else {
            if (instrument) return "Select an instrument for the instrument slot, or an FX plugin for Add FX.";
            if (count >= maxEffects) return "Each rack supports 32 FX slots.";
            if (rack->parallel.patch.on && count >= patcher::maxFx) return "A patched rack holds at most " + juce::String(patcher::maxFx) + " FX.";
            if (e.slot < 0 || e.slot > count) return "An effect goes in FX slot 1 to " + juce::String(count + 1) + " of this rack.";
        }
        return identityUsed(d, e.device.instanceId) ? "That device is already in the project." : juce::String{};
    }
    if (const auto why = missingDevice(*rack, e.stage, e.slot); why.isNotEmpty()) return why;
    if (e.kind == Kind::label && (e.label.length() > maxPluginLabelChars || e.label.containsAnyOf("\r\n\t"))) return "A plugin's name is at most " + juce::String(maxPluginLabelChars) + " characters on one line.";
    if (e.kind == Kind::move) {
        if (e.slot == midiEffectSlot) return "A MIDI effect stays in its own slot.";
        if (e.slot == instrumentSlot) return "An instrument stays in its own slot.";
        if (e.to < 0 || e.to >= count) return "There is no FX slot " + juce::String(e.to + 1) + " to move to.";
    }
    return {};
}

inline juce::String apply(ProjectDocument& d, const Edit& e) {
    if (const auto why = refusal(d, e); why.isNotEmpty()) return why;
    auto& rack = *sidechain_edit::rackOf(d, e.stage, e.rack);
    const auto at = [&rack](int slot) { return rack.effects.begin() + slot; };
    switch (e.kind) {
    case Kind::insert:
        if (e.slot == midiEffectSlot) rack.midiEffect = {e.device};
        else if (e.slot == instrumentSlot) rack.instrument = e.device;
        else {
            // An FX put among the post-fader ones, or after them, runs after the fader too.
            if (rack.postFader > 0 && e.slot > static_cast<int>(rack.effects.size()) - rack.postFader) ++rack.postFader;
            rack.effects.insert(at(e.slot), e.device);
            if (rack.parallel.patch.on) rack.parallel.patch.fxInserted(e.slot);
        }
        break;
    case Kind::remove:
        if (e.slot == midiEffectSlot) rack.midiEffect.clear();
        else if (e.slot == instrumentSlot) rack.instrument = {};
        else {
            if (e.slot >= static_cast<int>(rack.effects.size()) - rack.postFader) --rack.postFader;
            rack.effects.erase(at(e.slot));
            if (rack.parallel.patch.on) rack.parallel.patch.fxRemoved(e.slot);
        }
        break;
    case Kind::move: {
        auto moving = rack.effects[static_cast<std::size_t>(e.slot)];
        rack.effects.erase(at(e.slot));
        rack.effects.insert(at(e.to), std::move(moving));
        if (rack.parallel.patch.on) rack.parallel.patch.fxMoved(e.slot, e.to);
        break;
    }
    case Kind::bypass:
        (e.slot == midiEffectSlot ? rack.midiEffect.front() : e.slot == instrumentSlot ? rack.instrument
            : rack.effects[static_cast<std::size_t>(e.slot)]).bypass = e.bypassed;
        break;
    case Kind::label:
        (e.slot == midiEffectSlot ? rack.midiEffect.front() : e.slot == instrumentSlot ? rack.instrument
            : rack.effects[static_cast<std::size_t>(e.slot)]).label = e.label.trim();
        break;
    case Kind::addLayer: rack.layers.push_back({e.device, e.lowKey, e.highKey, e.gain, {}, e.lowVelocity, e.highVelocity, e.transpose}); break;
    case Kind::addLayerEffect: rack.layers[static_cast<std::size_t>(e.slot)].effects.push_back(e.device); break;
    case Kind::removeLayerEffect: {
        auto& fx = rack.layers[static_cast<std::size_t>(e.slot)].effects;
        fx.erase(fx.begin() + e.to);
        break;
    }
    case Kind::setPatcher:
        if (e.patchOp == 0) rack.parallel.patch = {};
        else if (e.patchOp == 1) { if (!rack.parallel.patch.on) rack.parallel.patch = patcher::Graph::serial(static_cast<int>(rack.effects.size())); }
        else if (e.patchOp == 2) rack.parallel.patch.connect(e.slot, e.to, e.gain, static_cast<int>(rack.effects.size()));
        else rack.parallel.patch.disconnect(e.slot, e.to);
        break;
    case Kind::setChains: {
        // Slots in a chain that no longer exists fold into the last one; with no chains every slot is in the one serial chain.
        auto& par = rack.parallel;
        const int before = par.chains;
        par.chains = e.chains;
        for (int c = e.chains; c < maxParallelChains; ++c) par.mix[static_cast<std::size_t>(c)] = {};
        par.selectorOn = e.chains >= 2 && e.selectorOn; par.selector = par.selectorOn ? e.selector : 0.0f;
        par.midSide = e.chains == 2 && e.midSide;
        par.freqSplit = e.chains >= 2 && e.freqSplit && !par.midSide;
        if (!par.freqSplit) for (auto& m : par.mix) m.crossover = 0.0f;
        else par.mix[static_cast<std::size_t>(e.chains - 1)].crossover = 0.0f;
        for (auto& fx : rack.effects) fx.chain = e.chains == 0 ? 0 : std::min(fx.chain, e.chains - 1);
        (void) before;
        if (e.chains != 0) rack.postFader = 0;
        break;
    }
    case Kind::setChainMix: rack.parallel.mix[static_cast<std::size_t>(e.chain)] = {e.gain, e.pan, e.mute, rack.parallel.freqSplit ? e.crossover : 0.0f}; break;
    case Kind::setPostFader: rack.postFader = e.to; break;
    case Kind::setChain: rack.effects[static_cast<std::size_t>(e.slot)].chain = e.chain; break;
    case Kind::removeLayer: rack.layers.erase(rack.layers.begin() + e.slot); break;
    case Kind::setLayer: {
        auto& layer = rack.layers[static_cast<std::size_t>(e.slot)];
        layer.lowKey = e.lowKey; layer.highKey = e.highKey; layer.gain = e.gain;
        layer.lowVelocity = e.lowVelocity; layer.highVelocity = e.highVelocity; layer.transpose = e.transpose;
        break;
    }
    }
    rack.dropStaleMacroTargets();   // a removed or replaced device takes its macro targets with it
    return {};
}
struct SlotMixTarget {
    RackStage stage{RackStage::track};
    int rack{}, layer{-1}, effect{-1};
    std::uint64_t instance{};
};

template<class Rack>
auto mixEffect(Rack& rack, int layer, int effect) {
    using State = std::remove_reference_t<decltype(rack.effects[0])>;
    if (effect < 0 || layer < -1 || layer >= static_cast<int>(rack.layers.size())) return static_cast<State*>(nullptr);
    auto& effects = layer < 0 ? rack.effects : rack.layers[static_cast<std::size_t>(layer)].effects;
    return effect < static_cast<int>(effects.size()) ? &effects[static_cast<std::size_t>(effect)] : nullptr;
}

inline juce::String applySlotMix(ProjectDocument& d, const SlotMixTarget& target, float wet) {
    auto* rack = sidechain_edit::rackOf(d, target.stage, target.rack);
    if (rack == nullptr || (target.stage == RackStage::track && d.tracks[static_cast<std::size_t>(target.rack)].settings.frozen()))
        return "Choose an effect on an unfrozen rack.";
    auto* effect = mixEffect(*rack, target.layer, target.effect);
    if (effect == nullptr || target.instance == 0 || effect->instanceId != target.instance)
        return "The effect is no longer available.";
    if (!std::isfinite(wet) || wet < 0.0f || wet > 1.0f) return "The effect mix goes from 0 to 100%.";
    effect->wet = wet;
    return {};
}

struct ConvolutionResponseEdit {
    std::uint32_t scope{};
    RackStage stage{RackStage::track};
    int rack{-1}, slot{-1};
    std::uint64_t instance{};
    juce::String state;
};

// Applies an already encoded response without constructing a processor.
inline juce::String convolutionRefusal(const ProjectDocument& d, const ConvolutionResponseEdit& edit) {
    if (d.identityScope != edit.scope) return "The project changed while preparing the impulse response.";
    const auto* rack = sidechain_edit::rackOf(d, edit.stage, edit.rack);
    if (!rack || edit.slot < 0 || edit.slot >= static_cast<int>(rack->effects.size()))
        return "The effect is no longer available for this edit.";
    if (edit.stage == RackStage::track && d.tracks[static_cast<std::size_t>(edit.rack)].settings.frozen())
        return "Unfreeze the track before changing its impulse response.";
    auto& effect = rack->effects[static_cast<std::size_t>(edit.slot)];
    if (!edit.instance || effect.instanceId != edit.instance)
        return "The effect is no longer available for this edit.";
    if (edit.state.length() > maxPluginStateChars)
        return "The impulse response exceeds the saved plugin state limit.";
    const auto xml = juce::parseXML(effect.descriptionXml);
    juce::PluginDescription description;
    if (!xml || !description.loadFromXml(*xml) || !stock::isStock(description)
        || description.fileOrIdentifier != stock::catalog[16].id)
        return "The target is not the stock convolution reverb.";
    return {};
}

inline juce::String applyConvolutionResponse(ProjectDocument& d, const ConvolutionResponseEdit& edit) {
    if (const auto why = convolutionRefusal(d, edit); why.isNotEmpty()) return why;
    auto& effects = sidechain_edit::rackOf(d, edit.stage, edit.rack)->effects;
    effects[static_cast<std::size_t>(edit.slot)].stateBase64 = edit.state;
    return {};
}

} // namespace alien::device_edit
