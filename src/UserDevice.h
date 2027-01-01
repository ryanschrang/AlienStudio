#pragma once
#include "RackPreset.h"
#include "StockEffects.h"
#include <optional>
#include <vector>

// REQ-21 slice 1: user devices. A user device is a named, coloured chain of Alien Studio's own stock effects with its
// parameter values, host dry/wet, bypass and up to eight macros, built in the Plug Studio window and saved as a file.
// Inserting it adds its effects, as fresh devices, to the end of a rack and maps its macros onto the rack's free macro
// knobs, as one Undo step built from the ordinary device and macro commands: no new command and no format change.
// It holds stock effects only (no third-party plugin, no instrument, no sidechain key).
// Slice 2: Insert puts the whole device in one rack slot (UserDeviceEffect.h); "Insert blocks" still expands it.
// EXT-01: a device may be wired (DeviceWiring.h) instead of a chain. Such a file is version 2.
namespace alien::user_device {
inline constexpr const char* kind = "Alien Studio user device";
inline constexpr int version = 2;   // 1 a chain, 2 a wired device
namespace wiring = stock::wiring;
inline constexpr const char* extension = ".aliendevice";
inline constexpr const char* undoLabel = "Insert user device";
inline constexpr int maxNameChars = 48;
inline constexpr juce::uint32 defaultColour = 0xff4aa3df;
inline constexpr juce::int64 maxFileBytes = rack_preset::maxFileBytes;

struct Device {
    juce::String name;
    juce::uint32 colour{defaultColour};
    PluginRackState rack;   // the effects, and the macros whose targets are those effects
    bool wired{};           // false: the effects run in a chain, and `wires` is empty
    std::vector<wiring::Wire> wires;
    bool operator==(const Device&) const = default;
};

// Whether an effect is one of Alien Studio's own (not a third-party plugin and not an instrument).
inline bool isStockEffect(const PluginState& p) {
    const auto xml = juce::parseXML(p.descriptionXml);
    juce::PluginDescription description;
    return xml != nullptr && description.loadFromXml(*xml) && stock::isStock(description) && !description.isInstrument;
}

// The stock identifier of an effect, or an empty string.
inline juce::String stockId(const PluginState& p) {
    const auto xml = juce::parseXML(p.descriptionXml);
    juce::PluginDescription description;
    return xml != nullptr && description.loadFromXml(*xml) && stock::isStock(description) ? description.fileOrIdentifier : juce::String{};
}

// Why the device cannot be saved or inserted, or an empty string. Audition passes `needsOutput` false: a wiring that does
// not reach Out yet is played as the silence it makes.
inline juce::String problem(const Device& device, bool needsOutput = true) {
    if (device.rack.effects.empty()) return "The canvas is empty. Add at least one stock tool.";
    if (device.rack.effects.size() > static_cast<std::size_t>(maxEffectSlots)) return "A rack holds at most " + juce::String(maxEffectSlots) + " effects.";
    for (const auto& e : device.rack.effects) {
        if (!isStockEffect(e)) return pluginDisplayName(e) + " is not one of Alien Studio's own effects. A user device holds stock tools only.";
        if (stockId(e) == stock::userdevice::info.id) return "A user device cannot hold another user device.";
    }
    if (device.name.length() > maxNameChars) return "The name can be at most " + juce::String(maxNameChars) + " characters.";
    if (!device.rack.valid()) return "The device is not valid (a macro points at something that is gone).";
    if (device.wired) {
        if (const auto why = wiring::problem(device.wires, static_cast<int>(device.rack.effects.size())); why.isNotEmpty()) return why;
        if (needsOutput && !wiring::reachesOutput(device.wires)) return "Nothing is wired to Out, so the device would be silent.";
    }
    return {};
}

// What a device keeps of a rack's effects: the effects in series and the macros that target them.
inline Device fromRack(const PluginRackState& rack, const juce::String& name) {
    Device device;
    device.name = name;
    device.rack = rack_preset::capture(rack);
    return device;
}

inline juce::String toJson(const Device& device) {
    auto value = juce::var(new juce::DynamicObject());
    value.getDynamicObject()->setProperty("kind", kind);
    value.getDynamicObject()->setProperty("version", device.wired ? 2 : 1);
    value.getDynamicObject()->setProperty("name", device.name);
    value.getDynamicObject()->setProperty("colour", juce::String::toHexString(static_cast<int>(device.colour)));
    value.getDynamicObject()->setProperty("rack", rackToVar(device.rack));
    if (device.wired) {
        juce::Array<juce::var> wires;
        for (const auto& w : device.wires) {
            auto wire = juce::var(new juce::DynamicObject());
            wire.getDynamicObject()->setProperty("from", w.from);
            wire.getDynamicObject()->setProperty("to", w.to);
            wire.getDynamicObject()->setProperty("level", static_cast<double>(w.level));
            wires.add(wire);
        }
        value.getDynamicObject()->setProperty("wires", wires);
    }
    return juce::JSON::toString(value);
}

// The device in `json`, its effects given identities of their own, or why it cannot be used. The rack part is read as
// an FX rack preset is (same checks), then each effect's host dry/wet and label are put back.
inline std::optional<Device> fromJson(const juce::String& json, juce::String& error) {
    const auto value = juce::JSON::parse(json);
    const auto* o = value.getDynamicObject();
    if (o == nullptr || o->getProperty("kind").toString() != kind) { error = "That file is not an Alien Studio user device."; return std::nullopt; }
    if (!o->getProperty("version").isInt() || static_cast<int>(o->getProperty("version")) > version) {
        error = "That user device was saved by a newer Alien Studio."; return std::nullopt;
    }
    auto asPreset = juce::var(new juce::DynamicObject());
    asPreset.getDynamicObject()->setProperty("kind", rack_preset::kind);
    asPreset.getDynamicObject()->setProperty("version", rack_preset::version);
    asPreset.getDynamicObject()->setProperty("rack", o->getProperty("rack"));
    juce::String presetError;
    const auto preset = rack_preset::fromJson(juce::JSON::toString(asPreset), presetError);
    if (!preset) { error = "That user device is damaged."; return std::nullopt; }
    PluginRackState saved;
    if (!rackFromVar(o->getProperty("rack"), saved) || saved.effects.size() != preset->effects.size()) { error = "That user device is damaged."; return std::nullopt; }
    Device device;
    device.name = o->getProperty("name").toString();
    device.colour = static_cast<juce::uint32>(o->getProperty("colour").toString().getHexValue32());
    if (device.colour == 0) device.colour = defaultColour;
    device.rack = *preset;
    for (std::size_t i = 0; i < saved.effects.size(); ++i) {
        device.rack.effects[i].wet = saved.effects[i].wet;
        device.rack.effects[i].label = saved.effects[i].label;
    }
    if (static_cast<int>(o->getProperty("version")) == 2) {
        const auto* wires = o->getProperty("wires").getArray();
        if (wires == nullptr || wires->size() > wiring::maxWires) { error = "That user device is damaged."; return std::nullopt; }
        device.wired = true;
        for (const auto& entry : *wires) {
            const auto* wire = entry.getDynamicObject();
            const auto level = wire != nullptr ? wire->getProperty("level") : juce::var();
            if (wire == nullptr || !wire->getProperty("from").isInt() || !wire->getProperty("to").isInt() || !(level.isInt() || level.isDouble())) {
                error = "That user device is damaged."; return std::nullopt;
            }
            device.wires.push_back({static_cast<int>(wire->getProperty("from")), static_cast<int>(wire->getProperty("to")),
                                    static_cast<float>(static_cast<double>(level))});
        }
    }
    if (const auto why = problem(device); why.isNotEmpty()) { error = why; return std::nullopt; }
    return device;
}

inline juce::File libraryFolder() {
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Alien Studio/User Devices");
}

// The commands that add the device to the end of a rack: its effects (fresh identities, so the same device can be
// inserted twice) and then each of its macros on the next free macro knob of the rack. An empty list and `error` say
// why the device cannot go in.
inline std::vector<command::Command> insertCommands(const ProjectDocument& d, RackStage stage, int rack, const Device& device, juce::String& error) {
    std::vector<command::Command> list;
    const auto* current = sidechain_edit::rackOf(d, stage, rack);
    if (current == nullptr) { error = "There is no plugin rack there."; return list; }
    if (device.wired) { error = "This device has its own wiring, which a rack cannot show as separate effects. Use Insert."; return list; }
    if (const auto why = problem(device); why.isNotEmpty()) { error = why; return list; }
    if (current->effects.size() + device.rack.effects.size() > static_cast<std::size_t>(maxEffectSlots)) {
        error = "That rack has room for " + juce::String(maxEffectSlots - static_cast<int>(current->effects.size())) + " more effects; the device has "
              + juce::String(device.rack.effects.size()) + ".";
        return list;
    }
    std::vector<int> free;
    for (int m = 0; m < rackMacroCount; ++m)
        if (current->macros[static_cast<std::size_t>(m)].isDefault()) free.push_back(m);
    std::vector<int> wanted;
    for (int m = 0; m < rackMacroCount; ++m)
        if (!device.rack.macros[static_cast<std::size_t>(m)].isDefault()) wanted.push_back(m);
    if (wanted.size() > free.size()) {
        error = "The device uses " + juce::String(wanted.size()) + " macro knobs and that rack has " + juce::String(free.size()) + " free.";
        return list;
    }
    std::map<std::uint64_t, std::uint64_t> renamed;
    const auto base = static_cast<int>(current->effects.size());
    for (std::size_t i = 0; i < device.rack.effects.size(); ++i) {
        const auto& e = device.rack.effects[i];
        PluginState fresh(e.descriptionXml, e.stateBase64, e.bypass);
        fresh.wet = e.wet; fresh.label = e.label;
        renamed[e.instanceId] = fresh.instanceId;
        list.push_back(command::InsertDevice{stage, rack, base + static_cast<int>(i), std::move(fresh)});
    }
    for (std::size_t k = 0; k < wanted.size(); ++k) {
        const auto& macro = device.rack.macros[static_cast<std::size_t>(wanted[k])];
        const int slot = free[k];
        list.push_back(command::RenameRackMacro{stage, rack, slot, macro.name});
        for (const auto& t : macro.targets) {
            const auto found = renamed.find(t.instance);
            if (found != renamed.end()) list.push_back(command::MapRackMacro{stage, rack, slot, found->second, t.parameterId, t.from, t.to});
        }
        list.push_back(command::SetRackMacro{stage, rack, slot, macro.value});
    }
    return list;
}

// Inserts the device as one Undo step through CommandEngine::batchWithPlugins (the same way an FX rack preset loads).
template <class Capture, class Rebuild>
inline command::Result insert(ProjectController& controller, RackStage stage, int rack, const Device& device, Capture&& capture, Rebuild&& rebuild) {
    const auto refused = [](const juce::String& why) { command::Result r; r.error = why; return r; };
    if (controller.isBusy()) return refused("The project is busy; try again when it has finished.");
    if (!controller.canEditMidiClips()) return refused("Stop recording before changing plugins.");
    juce::String error;
    auto commands = insertCommands(controller.document(), stage, rack, device, error);
    if (commands.empty()) return refused(error);
    return command::CommandEngine(controller).batchWithPlugins(std::move(commands), undoLabel, capture, rebuild);
}
// The whole device as one effect slot, named after the device. Nothing, with `error`, when it cannot go in one.
inline std::optional<PluginState> slotState(const Device& device, juce::String& error, bool needsOutput = true) {
    if (error = problem(device, needsOutput); error.isNotEmpty()) return std::nullopt;
    stock::userdevice::Spec spec;
    spec.name = device.name;
    spec.colour = device.colour;
    spec.wired = device.wired;
    spec.wires = device.wires;
    for (const auto& e : device.rack.effects) {
        const auto id = stockId(e);
        if (!stock::userdevice::canHold(id)) {
            error = pluginDisplayName(e) + " cannot run inside one slot. Use Insert blocks.";
            return std::nullopt;
        }
        spec.blocks.push_back({id, e.stateBase64, e.bypass, e.wet});
    }
    for (int m = 0; m < rackMacroCount; ++m) {
        const auto& macro = device.rack.macros[static_cast<std::size_t>(m)];
        auto& knob = spec.knobs[static_cast<std::size_t>(m)];
        knob.name = macro.name;
        knob.value = macro.value;
        for (const auto& t : macro.targets)
            for (std::size_t i = 0; i < device.rack.effects.size(); ++i)
                if (device.rack.effects[i].instanceId == t.instance) knob.targets.push_back({static_cast<int>(i), t.parameterId, t.from, t.to});
    }
    stock::UserDeviceEffect effect;
    effect.load(spec, true);
    juce::MemoryBlock bytes;
    effect.getStateInformation(bytes);
    PluginState slot(stock::describe(stock::userdevice::info).createXml()->toString(), bytes.toBase64Encoding());
    slot.label = device.name.removeCharacters("\r\n\t").substring(0, maxPluginLabelChars);
    if (!slot.valid()) { error = "The device is too large to save in a project."; return std::nullopt; }
    return slot;
}

// Adds the device to the end of a rack as one slot, as one Undo step.
template <class Capture, class Rebuild>
inline command::Result insertSlot(ProjectController& controller, RackStage stage, int rack, const Device& device, Capture&& capture, Rebuild&& rebuild) {
    const auto refused = [](const juce::String& why) { command::Result r; r.error = why; return r; };
    if (controller.isBusy()) return refused("The project is busy; try again when it has finished.");
    if (!controller.canEditMidiClips()) return refused("Stop recording before changing plugins.");
    const auto* current = sidechain_edit::rackOf(controller.document(), stage, rack);
    if (current == nullptr) return refused("There is no plugin rack there.");
    if (current->effects.size() >= static_cast<std::size_t>(maxEffectSlots)) return refused("That rack is full.");
    juce::String error;
    auto slot = slotState(device, error);
    if (!slot) return refused(error);
    std::vector<command::Command> commands;
    commands.push_back(command::InsertDevice{stage, rack, static_cast<int>(current->effects.size()), std::move(*slot)});
    return command::CommandEngine(controller).batchWithPlugins(std::move(commands), undoLabel, capture, rebuild);
}
} // namespace alien::user_device
