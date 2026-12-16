#pragma once
#include "CommandEngine.h"
#include <map>
#include <optional>
#include <vector>

// FX rack presets (RACK-01, T2-02): a rack's effects with their eight macros, saved to a file and loaded into any
// track, bus, return or master rack. A preset holds effects only: an instrument, and macro targets on it, stay with the
// track. Sidechain keys name tracks of one project, so they are not kept either. The file reuses the project's rack
// form (rackToVar), so it is read with the same checks a project is. Loading replaces the rack's effects and all eight
// macros in one Undo step, built from the ordinary device and macro commands: no new command and no format change.
namespace alien::rack_preset {
inline constexpr const char* kind = "Alien Studio FX rack preset";
inline constexpr int version = 1;
inline constexpr const char* extension = ".alienrack";
inline constexpr const char* undoLabel = "Load FX rack preset";
// A full rack of effects at the per-plugin state limit, with room for the descriptions.
inline constexpr juce::int64 maxFileBytes = static_cast<juce::int64>(maxEffectSlots) * maxPluginStateChars + 4 * 1024 * 1024;

// What a preset keeps of a rack: its effects, without sidechain keys, and the macros' targets on them.
inline PluginRackState capture(const PluginRackState& rack) {
    PluginRackState preset;
    preset.effects = rack.effects;
    for (auto& e : preset.effects) { e.sidechain = -1; e.sidechainFrom = KeySource::track; e.chain = 0; }   // a preset keeps its effects in series (parallel chains stay with the rack)
    for (int m = 0; m < rackMacroCount; ++m) {
        const auto& from = rack.macros[static_cast<std::size_t>(m)];
        if (from.isDefault()) continue;
        auto& to = preset.macros[static_cast<std::size_t>(m)];
        to.name = from.name; to.value = from.value;
        for (const auto& t : from.targets)
            if (t.instance != rack.instrument.instanceId && preset.hasDevice(t.instance)) to.targets.push_back(t);
    }
    return preset;
}

inline juce::String toJson(const PluginRackState& preset) {
    auto value = juce::var(new juce::DynamicObject());
    value.getDynamicObject()->setProperty("kind", kind);
    value.getDynamicObject()->setProperty("version", version);
    value.getDynamicObject()->setProperty("rack", rackToVar(preset));
    return juce::JSON::toString(value);
}

// The preset in `json`, its effects given identities of their own (so the same preset can be loaded into several
// racks, or twice into one project), or why it cannot be used.
inline std::optional<PluginRackState> fromJson(const juce::String& json, juce::String& error) {
    const auto value = juce::JSON::parse(json);
    const auto* o = value.getDynamicObject();
    if (o == nullptr || o->getProperty("kind").toString() != kind) { error = "That file is not an Alien Studio FX rack preset."; return std::nullopt; }
    if (!o->getProperty("version").isInt() || static_cast<int>(o->getProperty("version")) > version) {
        error = "That FX rack preset was saved by a newer Alien Studio."; return std::nullopt;
    }
    PluginRackState saved;
    if (!rackFromVar(o->getProperty("rack"), saved)) { error = "That FX rack preset is damaged."; return std::nullopt; }
    if (!saved.instrument.descriptionXml.isEmpty()) { error = "An FX rack preset holds effects only."; return std::nullopt; }
    PluginRackState preset;
    std::map<std::uint64_t, std::uint64_t> renamed;
    for (const auto& e : saved.effects) {
        const auto xml = juce::parseXML(e.descriptionXml);
        if (xml == nullptr || !xml->hasTagName("PLUGIN") || xml->getBoolAttribute("isInstrument") || e.sidechain != -1) {
            error = "An FX rack preset holds effects only."; return std::nullopt;
        }
        PluginState fresh(e.descriptionXml, e.stateBase64, e.bypass);   // a new identity
        renamed[e.instanceId] = fresh.instanceId;
        preset.effects.push_back(std::move(fresh));
    }
    for (int m = 0; m < rackMacroCount; ++m) {
        const auto& from = saved.macros[static_cast<std::size_t>(m)];
        if (from.isDefault()) continue;
        auto& to = preset.macros[static_cast<std::size_t>(m)];
        to.name = from.name; to.value = from.value;
        for (auto t : from.targets) {
            const auto found = renamed.find(t.instance);
            if (found == renamed.end()) { error = "That FX rack preset is damaged."; return std::nullopt; }
            t.instance = found->second;
            to.targets.push_back(std::move(t));
        }
    }
    if (!preset.valid()) { error = "That FX rack preset is damaged."; return std::nullopt; }
    return preset;
}

// The commands that make the rack hold the preset: its effects removed, the macros' targets left on its instrument
// unmapped, the preset's effects added in order, then each macro named, mapped and set. `preset` must come from
// fromJson (or carry identities not yet in the project).
inline std::vector<command::Command> commands(const ProjectDocument& d, RackStage stage, int rack, const PluginRackState& preset) {
    std::vector<command::Command> list;
    const auto* current = sidechain_edit::rackOf(d, stage, rack);
    if (current == nullptr) return list;
    for (int slot = static_cast<int>(current->effects.size()) - 1; slot >= 0; --slot) list.push_back(command::RemoveDevice{stage, rack, slot});
    for (int m = 0; m < rackMacroCount; ++m)
        for (const auto& t : current->macros[static_cast<std::size_t>(m)].targets)
            // Targets on the effects go with them; those on the instrument and its layers are unmapped here.
            if (std::none_of(current->effects.begin(), current->effects.end(), [&](const PluginState& e) { return e.instanceId == t.instance; }))
                list.push_back(command::UnmapRackMacro{stage, rack, m, t.instance, t.parameterId});
    for (std::size_t i = 0; i < preset.effects.size(); ++i) list.push_back(command::InsertDevice{stage, rack, static_cast<int>(i), preset.effects[i]});
    for (int m = 0; m < rackMacroCount; ++m) {
        const auto& macro = preset.macros[static_cast<std::size_t>(m)];
        list.push_back(command::RenameRackMacro{stage, rack, m, macro.name});
        for (const auto& t : macro.targets) list.push_back(command::MapRackMacro{stage, rack, m, t.instance, t.parameterId, t.from, t.to});
        list.push_back(command::SetRackMacro{stage, rack, m, macro.value});
    }
    return list;
}

// Loads the preset as one Undo step through CommandEngine::batchWithPlugins: live plugin state is captured only once the edit is known to
// be accepted, and the racks are rebuilt only if it was made.
template <class Capture, class Rebuild>
inline command::Result load(ProjectController& controller, RackStage stage, int rack, const PluginRackState& preset, Capture&& capture, Rebuild&& rebuild) {
    const auto refused = [](const juce::String& why) { command::Result r; r.error = why; return r; };
    if (controller.isBusy()) return refused("The project is busy; try again when it has finished.");
    if (!controller.canEditMidiClips()) return refused("Stop recording before changing plugins.");
    if (sidechain_edit::rackOf(controller.document(), stage, rack) == nullptr) return refused("There is no plugin rack there.");
    return command::CommandEngine(controller).batchWithPlugins(commands(controller.document(), stage, rack, preset), undoLabel, capture, rebuild);
}
} // namespace alien::rack_preset


// Instrument rack presets (RACK-01, T2-02): a track's whole rack - its instrument, its instrument layers with their keys,
// velocities, transpose, level and own FX, its effects and its eight macros - saved to a file and loaded in place of
// another track's rack. Sidechain keys are not kept (they name tracks of one project). The same rack form as a project
// is used, so the file is read with the same checks; loading is one Undo step built from the ordinary device, layer
// and macro commands: no new command and no format change.
namespace alien::instrument_preset {
inline constexpr const char* kind = "Alien Studio instrument rack preset";
inline constexpr int version = 1;
inline constexpr const char* extension = rack_preset::extension;   // one kind of file in the preset folder; `kind` tells them apart
inline constexpr const char* undoLabel = "Load instrument rack preset";
// An instrument, three layers with four FX each and a full rack of effects, each at the per-plugin state limit.
inline constexpr juce::int64 maxFileBytes = static_cast<juce::int64>(1 + maxInstrumentLayers * (1 + maxLayerEffects) + maxEffectSlots) * maxPluginStateChars + 4 * 1024 * 1024;

// Whether `json` names itself an instrument rack preset (so the loader knows which reader to use).
inline bool isInstrumentPreset(const juce::String& json) {
    const auto value = juce::JSON::parse(json);
    const auto* o = value.getDynamicObject();
    return o != nullptr && o->getProperty("kind").toString() == kind;
}

// What a preset keeps of a track's rack: everything but the sidechain keys.
inline PluginRackState capture(const PluginRackState& rack) {
    PluginRackState preset = rack;
    preset.instrument.sidechain = -1; preset.instrument.sidechainFrom = KeySource::track;
    preset.parallel = {};
    for (auto& e : preset.effects) { e.sidechain = -1; e.sidechainFrom = KeySource::track; e.chain = 0; }   // a preset keeps its effects in series (parallel chains stay with the rack)
    return preset;
}

inline juce::String toJson(const PluginRackState& preset) {
    auto value = juce::var(new juce::DynamicObject());
    value.getDynamicObject()->setProperty("kind", kind);
    value.getDynamicObject()->setProperty("version", version);
    value.getDynamicObject()->setProperty("rack", rackToVar(preset));
    return juce::JSON::toString(value);
}

// The preset in `json`, every device given an identity of its own (so it can be loaded into several tracks), the
// macro targets following them, or why it cannot be used.
inline std::optional<PluginRackState> fromJson(const juce::String& json, juce::String& error) {
    const auto value = juce::JSON::parse(json);
    const auto* o = value.getDynamicObject();
    if (o == nullptr || o->getProperty("kind").toString() != kind) { error = "That file is not an Alien Studio instrument rack preset."; return std::nullopt; }
    if (!o->getProperty("version").isInt() || static_cast<int>(o->getProperty("version")) > version) {
        error = "That instrument rack preset was saved by a newer Alien Studio."; return std::nullopt;
    }
    PluginRackState saved;
    if (!rackFromVar(o->getProperty("rack"), saved)) { error = "That instrument rack preset is damaged."; return std::nullopt; }
    const auto isInstrument = [](const PluginState& p) {
        const auto xml = juce::parseXML(p.descriptionXml);
        return xml != nullptr && xml->hasTagName("PLUGIN") && xml->getBoolAttribute("isInstrument");
    };
    if (saved.instrument.descriptionXml.isEmpty() && saved.layers.empty()) { error = "An instrument rack preset needs an instrument."; return std::nullopt; }
    std::map<std::uint64_t, std::uint64_t> renamed;
    bool sound = true;
    const auto fresh = [&](const PluginState& p, bool instrument) {
        if (isInstrument(p) != instrument || p.sidechain != -1) sound = false;
        PluginState made(p.descriptionXml, p.stateBase64, p.bypass);   // a new identity
        renamed[p.instanceId] = made.instanceId;
        return made;
    };
    PluginRackState preset;
    if (!saved.instrument.descriptionXml.isEmpty()) preset.instrument = fresh(saved.instrument, true);
    for (const auto& l : saved.layers) {
        InstrumentLayer layer = l;
        layer.instrument = fresh(l.instrument, true);
        for (auto& e : layer.effects) e = fresh(e, false);
        preset.layers.push_back(std::move(layer));
    }
    for (const auto& e : saved.effects) preset.effects.push_back(fresh(e, false));
    if (!sound) { error = "That instrument rack preset has an effect where an instrument goes, or the other way round."; return std::nullopt; }
    for (int m = 0; m < rackMacroCount; ++m) {
        const auto& from = saved.macros[static_cast<std::size_t>(m)];
        if (from.isDefault()) continue;
        auto& to = preset.macros[static_cast<std::size_t>(m)];
        to.name = from.name; to.value = from.value;
        for (auto t : from.targets) {
            const auto found = renamed.find(t.instance);
            if (found == renamed.end()) { error = "That instrument rack preset is damaged."; return std::nullopt; }
            t.instance = found->second;
            to.targets.push_back(std::move(t));
        }
    }
    if (!preset.valid()) { error = "That instrument rack preset is damaged."; return std::nullopt; }
    return preset;
}

// The commands that make track `track` hold the preset: every macro target unmapped, the effects and layers removed,
// the instrument replaced (or removed when the preset plays only layers), the layers added with their FX, the effects
// added in order, then each macro named, mapped and set.
inline std::vector<command::Command> commands(const ProjectDocument& d, int track, const PluginRackState& preset) {
    std::vector<command::Command> list;
    if (track < 0 || track >= d.trackCount()) return list;
    const auto& current = d.tracks[static_cast<std::size_t>(track)].plugins;
    for (int m = 0; m < rackMacroCount; ++m)
        for (const auto& t : current.macros[static_cast<std::size_t>(m)].targets)
            list.push_back(command::UnmapRackMacro{RackStage::track, track, m, t.instance, t.parameterId});
    for (int slot = static_cast<int>(current.effects.size()) - 1; slot >= 0; --slot) list.push_back(command::RemoveDevice{RackStage::track, track, slot});
    for (int layer = static_cast<int>(current.layers.size()) - 1; layer >= 0; --layer) list.push_back(command::RemoveInstrumentLayer{track, layer});
    if (!preset.instrument.descriptionXml.isEmpty()) list.push_back(command::InsertDevice{RackStage::track, track, -1, preset.instrument});
    else if (!current.instrument.descriptionXml.isEmpty()) list.push_back(command::RemoveDevice{RackStage::track, track, -1});
    for (std::size_t l = 0; l < preset.layers.size(); ++l) {
        const auto& layer = preset.layers[l];
        list.push_back(command::AddInstrumentLayer{track, layer.instrument, layer.lowKey, layer.highKey, layer.gain,
                                                   layer.lowVelocity, layer.highVelocity, layer.transpose});
        for (const auto& e : layer.effects) list.push_back(command::AddLayerEffect{track, static_cast<int>(l), e});
    }
    for (std::size_t i = 0; i < preset.effects.size(); ++i) list.push_back(command::InsertDevice{RackStage::track, track, static_cast<int>(i), preset.effects[i]});
    for (int m = 0; m < rackMacroCount; ++m) {
        const auto& macro = preset.macros[static_cast<std::size_t>(m)];
        list.push_back(command::RenameRackMacro{RackStage::track, track, m, macro.name});
        for (const auto& t : macro.targets) list.push_back(command::MapRackMacro{RackStage::track, track, m, t.instance, t.parameterId, t.from, t.to});
        list.push_back(command::SetRackMacro{RackStage::track, track, m, macro.value});
    }
    return list;
}

// Loads the preset into track `track` as one Undo step (see rack_preset::load).
template <class Capture, class Rebuild>
inline command::Result load(ProjectController& controller, int track, const PluginRackState& preset, Capture&& capture, Rebuild&& rebuild) {
    const auto refused = [](const juce::String& why) { command::Result r; r.error = why; return r; };
    if (controller.isBusy()) return refused("The project is busy; try again when it has finished.");
    if (!controller.canEditMidiClips()) return refused("Stop recording before changing plugins.");
    if (track < 0 || track >= controller.document().trackCount()) return refused("An instrument rack preset loads into a track.");
    return command::CommandEngine(controller).batchWithPlugins(commands(controller.document(), track, preset), undoLabel, capture, rebuild);
}
} // namespace alien::instrument_preset
