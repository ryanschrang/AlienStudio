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
// Eight effects at the per-plugin state limit, with room for the descriptions.
inline constexpr juce::int64 maxFileBytes = 8LL * maxPluginStateChars + 4 * 1024 * 1024;

// What a preset keeps of a rack: its effects, without sidechain keys, and the macros' targets on them.
inline PluginRackState capture(const PluginRackState& rack) {
    PluginRackState preset;
    preset.effects = rack.effects;
    for (auto& e : preset.effects) { e.sidechain = -1; e.sidechainFrom = KeySource::track; }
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
