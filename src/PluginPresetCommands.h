#pragma once
#include "DeviceCommands.h"

namespace alien::preset_edit {
struct Target {
    std::uint32_t scope{};
    RackStage stage{RackStage::track};
    TrackId owner;
    std::uint64_t instance{};
    bool instrument{};
};
inline TrackRole role(RackStage stage) {
    switch (stage) {
    case RackStage::track: return TrackRole::session;
    case RackStage::bus: return TrackRole::bus;
    case RackStage::returnTrack: return TrackRole::returnTrack;
    case RackStage::master: return TrackRole::master;
    case RackStage::channel: return TrackRole::rack;
    }
    return TrackRole::session;
}
inline Target capture(const ProjectDocument& d, RackStage stage, int rack, int slot) {
    const auto* devices = sidechain_edit::rackOf(d, stage, rack);
    if (!devices || device_edit::missingDevice(*devices, stage, slot).isNotEmpty()) return {};
    const auto& device = slot == -1 ? devices->instrument : devices->effects[static_cast<std::size_t>(slot)];
    return {d.identityScope, stage, d.trackId(role(stage), rack), device.instanceId, slot == -1};
}
inline std::pair<int, int> resolve(const ProjectDocument& d, const Target& target) {
    if (!target.instance || d.identityScope != target.scope) return {-1, -1};
    const int rack = d.trackSlot(target.owner, role(target.stage));
    const auto* devices = sidechain_edit::rackOf(d, target.stage, rack);
    if (rack < 0 || !devices) return {-1, -1};
    if (target.instrument) return target.stage == RackStage::track && devices->instrument.instanceId == target.instance
        ? std::pair{rack, -1} : std::pair{-1, -1};
    for (int slot = 0; slot < static_cast<int>(devices->effects.size()); ++slot)
        if (devices->effects[static_cast<std::size_t>(slot)].instanceId == target.instance) return {rack, slot};
    return {-1, -1};
}
// The device a resolved target names (targetRefusal first).
inline const PluginState& deviceAt(const ProjectDocument& d, const Target& target) {
    const auto [rack, slot] = resolve(d, target);
    const auto* devices = sidechain_edit::rackOf(d, target.stage, rack);
    return slot == -1 ? devices->instrument : devices->effects[static_cast<std::size_t>(slot)];
}
// Whether preset state may be installed there: a VST3 plugin, or a stock effect or instrument (INST-08 factory presets).
inline juce::String targetRefusal(const ProjectDocument& d, const Target& target) {
    const auto [rack, slot] = resolve(d, target);
    if (rack < 0) return "That plugin is no longer available. Open its presets again.";
    if (target.stage == RackStage::track && d.tracks[static_cast<std::size_t>(rack)].settings.frozen())
        return "Unfreeze the track before loading a preset.";
    juce::PluginDescription description;
    const auto xml = juce::parseXML(deviceAt(d, target).descriptionXml);
    return xml && description.loadFromXml(*xml)
        && (description.pluginFormatName == "VST3" || stock::isStock(description))
        ? juce::String{} : juce::String("Only VST3 plugins load plugin presets.");
}
// Preset files and programs stay VST3 only.
inline juce::String fileTargetRefusal(const ProjectDocument& d, const Target& target) {
    if (const auto why = targetRefusal(d, target); why.isNotEmpty()) return why;
    juce::PluginDescription description;
    const auto xml = juce::parseXML(deviceAt(d, target).descriptionXml);
    return xml && description.loadFromXml(*xml) && description.pluginFormatName == "VST3"
        ? juce::String{} : juce::String("Only VST3 plugins load plugin presets.");
}
// INST-08: a script names the device and a factory preset instead, and the state is prepared when the command runs.
struct FactoryRequest { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}; juce::String preset; };
struct Prepared { Target target; PluginState before; juce::String state; std::optional<FactoryRequest> factory{}; };
inline juce::String refusal(const ProjectDocument& d, const Prepared& edit, bool beforeCapture = false) {
    if (const auto why = targetRefusal(d, edit.target); why.isNotEmpty()) return why;
    const auto [rack, slot] = resolve(d, edit.target);
    const auto* devices = sidechain_edit::rackOf(d, edit.target.stage, rack);
    const auto& device = slot == -1 ? devices->instrument : devices->effects[static_cast<std::size_t>(slot)];
    auto expected = device;
    if (beforeCapture) expected.stateBase64 = edit.before.stateBase64;
    if (expected != edit.before) return "The plugin changed while preparing the preset. Try again.";
    juce::MemoryBlock bytes;
    if (!stateFits(device.descriptionXml, edit.state) || !bytes.fromBase64Encoding(edit.state))
        return "The preset has invalid or oversized plugin state.";
    return {};
}
inline juce::String apply(ProjectDocument& d, const Prepared& edit) {
    if (const auto why = refusal(d, edit); why.isNotEmpty()) return why;
    const auto [rack, slot] = resolve(d, edit.target);
    auto* devices = sidechain_edit::rackOf(d, edit.target.stage, rack);
    (slot == -1 ? devices->instrument : devices->effects[static_cast<std::size_t>(slot)]).stateBase64 = edit.state;
    return {};
}
} // namespace alien::preset_edit
