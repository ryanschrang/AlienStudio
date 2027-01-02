#pragma once
#include "PluginHost.h"
#include "UserDevice.h"
#include <functional>
#include <vector>

// REQ-21 slice 1: the model behind the Plug Studio window. It holds the device being built (stock tools in a chain, a
// name, a colour and eight macros), the edits that change it, an Undo list for those edits until Save, and the
// library of saved devices. EXT-01 adds the wiring of a device that is not a chain. No audio runs here; the window only arranges stock processors and their parameters.
namespace alien::plug_studio {
inline constexpr std::size_t maxHistory = 64;

struct Parameter { juce::String id, name; float value{}; };

class Model {
public:
    const user_device::Device& device() const noexcept { return current; }
    int blockCount() const noexcept { return static_cast<int>(current.rack.effects.size()); }
    bool dirty() const noexcept { return !(current == saved); }

    // Adds a stock tool (an index into stock::catalog) at `at` in the chain, or at its end.
    bool addTool(int catalogIndex, int at = -1) {
        if (catalogIndex < 0 || catalogIndex >= static_cast<int>(stock::catalog.size())) return false;
        const auto description = stock::describe(stock::catalog[static_cast<std::size_t>(catalogIndex)]);
        if (description.isInstrument || stock::catalog[static_cast<std::size_t>(catalogIndex)].id == std::string_view("external")) return false;   // outboard hardware is a project setting, not a tool for a device
        if (current.rack.effects.size() >= static_cast<std::size_t>(current.wired ? stock::wiring::maxBlocks : maxEffectSlots)) return false;
        push();
        auto& e = current.rack.effects;
        const int place = at >= 0 && at < blockCount() ? at : blockCount();
        renumber([place](int b) { return b >= place ? b + 1 : b; });
        e.insert(e.begin() + place, PluginState{description.createXml()->toString(), {}, false});
        return true;
    }
    bool move(int from, int to) {
        const int n = blockCount();
        if (from < 0 || from >= n || to < 0 || to >= n || from == to) return false;
        push();
        auto& e = current.rack.effects;
        renumber([from, to](int b) {
            if (b == from) return to;
            if (from < to && b > from && b <= to) return b - 1;
            if (to < from && b >= to && b < from) return b + 1;
            return b;
        });
        auto moved = std::move(e[static_cast<std::size_t>(from)]);
        e.erase(e.begin() + from);
        e.insert(e.begin() + to, std::move(moved));
        return true;
    }
    bool setBypass(int block, bool bypass) {
        if (block < 0 || block >= blockCount() || current.rack.effects[static_cast<std::size_t>(block)].bypass == bypass) return false;
        push();
        current.rack.effects[static_cast<std::size_t>(block)].bypass = bypass;
        return true;
    }
    bool setWet(int block, float wet) {
        if (block < 0 || block >= blockCount() || !(wet >= 0.0f && wet <= 1.0f) || current.rack.effects[static_cast<std::size_t>(block)].wet == wet) return false;
        push();
        current.rack.effects[static_cast<std::size_t>(block)].wet = wet;
        return true;
    }
    bool remove(int block) {
        if (block < 0 || block >= blockCount()) return false;
        push();
        current.wires.erase(std::remove_if(current.wires.begin(), current.wires.end(),
                                           [block](const stock::wiring::Wire& w) { return w.from == block || w.to == block; }), current.wires.end());
        renumber([block](int b) { return b > block ? b - 1 : b; });
        current.rack.effects.erase(current.rack.effects.begin() + block);
        current.rack.dropStaleMacroTargets();
        return true;
    }
    void setName(const juce::String& name) {
        const auto trimmed = name.substring(0, user_device::maxNameChars);
        if (trimmed == current.name) return;
        push(); current.name = trimmed;
    }
    void setColour(juce::uint32 colour) {
        if (colour == current.colour) return;
        push(); current.colour = colour;
    }

    // A block's parameters, as a stock effect of that kind lists them (so a macro can be pointed at one).
    std::vector<Parameter> parameters(int block) const {
        std::vector<Parameter> list;
        if (block < 0 || block >= blockCount()) return list;
        const auto& state = current.rack.effects[static_cast<std::size_t>(block)];
        const auto xml = juce::parseXML(state.descriptionXml);
        juce::PluginDescription description;
        if (xml == nullptr || !description.loadFromXml(*xml) || !stock::isStock(description)) return list;
        juce::String error;
        auto processor = instantiateStock(description, state, false, error);
        if (!processor) return list;
        for (auto* p : processor->getParameters()) {
            auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p);
            if (withId == nullptr || !withId->isAutomatable()) continue;
            list.push_back({withId->paramID, withId->getName(48), withId->getValue()});
        }
        return list;
    }
    // REQ-21 slice 2 (per-block editor): sets one parameter of a block to `value` (0 to 1 of its own range) and keeps the
    // block's state, so the device saves and inserts with that setting. One Undo step in the studio. False for a block
    // or parameter that is not there, a value outside 0 to 1, or a value the block already has.
    bool setParameter(int block, const juce::String& parameterId, float value) {
        if (block < 0 || block >= blockCount() || !(value >= 0.0f && value <= 1.0f)) return false;
        auto& state = current.rack.effects[static_cast<std::size_t>(block)];
        const auto xml = juce::parseXML(state.descriptionXml);
        juce::PluginDescription description;
        if (xml == nullptr || !description.loadFromXml(*xml) || !stock::isStock(description)) return false;
        juce::String error;
        auto processor = instantiateStock(description, state, false, error);
        if (!processor) return false;
        for (auto* p : processor->getParameters()) {
            auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p);
            if (withId == nullptr || withId->paramID != parameterId || !withId->isAutomatable()) continue;
            if (std::abs(withId->getValue() - value) < 1.0e-6f) return false;
            withId->setValue(value);
            juce::MemoryBlock bytes;
            processor->getStateInformation(bytes);
            push();
            state.stateBase64 = bytes.toBase64Encoding();
            return true;
        }
        return false;
    }
    // Whether the macro moves that block's parameter.
    bool isMapped(int macro, int block, const juce::String& parameterId) const {
        if (macro < 0 || macro >= rackMacroCount || block < 0 || block >= blockCount()) return false;
        const auto instance = current.rack.effects[static_cast<std::size_t>(block)].instanceId;
        const auto& targets = std::as_const(current.rack.macros)[static_cast<std::size_t>(macro)].targets;
        return std::any_of(targets.begin(), targets.end(), [&](const MacroTarget& t) { return t.instance == instance && t.parameterId == parameterId; });
    }
    // Points the macro at the parameter from `from` to `to` (0 to 1 of the parameter's own range), or takes it off again.
    bool mapMacro(int macro, int block, const juce::String& parameterId, float from = 0.0f, float to = 1.0f) {
        if (macro < 0 || macro >= rackMacroCount || block < 0 || block >= blockCount() || isMapped(macro, block, parameterId)) return false;
        const auto found = parameters(block);
        if (std::none_of(found.begin(), found.end(), [&](const Parameter& p) { return p.id == parameterId; })) return false;
        if (std::as_const(current.rack.macros)[static_cast<std::size_t>(macro)].targets.size() >= static_cast<std::size_t>(maxMacroTargets)) return false;
        push();
        auto& m = current.rack.macros[static_cast<std::size_t>(macro)];
        m.targets.push_back({current.rack.effects[static_cast<std::size_t>(block)].instanceId, parameterId, from, to});
        return true;
    }
    bool unmapMacro(int macro, int block, const juce::String& parameterId) {
        if (!isMapped(macro, block, parameterId)) return false;
        push();
        const auto instance = current.rack.effects[static_cast<std::size_t>(block)].instanceId;
        auto& targets = current.rack.macros[static_cast<std::size_t>(macro)].targets;
        targets.erase(std::remove_if(targets.begin(), targets.end(), [&](const MacroTarget& t) { return t.instance == instance && t.parameterId == parameterId; }), targets.end());
        return true;
    }
    bool setMacroName(int macro, const juce::String& name) {
        if (macro < 0 || macro >= rackMacroCount) return false;
        const auto trimmed = name.substring(0, maxMacroNameChars);
        if (trimmed == std::as_const(current.rack.macros)[static_cast<std::size_t>(macro)].name) return false;
        push();
        current.rack.macros[static_cast<std::size_t>(macro)].name = trimmed;
        return true;
    }
    bool setMacroValue(int macro, float value) {
        if (macro < 0 || macro >= rackMacroCount || !(value >= 0.0f && value <= 1.0f)) return false;
        if (std::as_const(current.rack.macros)[static_cast<std::size_t>(macro)].value == value) return false;
        push();
        current.rack.macros[static_cast<std::size_t>(macro)].value = value;
        return true;
    }

    // EXT-01: the wiring. A chain has no wires of its own; these are the ones it stands for, and the first change to
    // them makes the device wired. `from` is a block or wiring::input, `to` a block or wiring::output.
    std::vector<stock::wiring::Wire> wires() const { return current.wired ? current.wires : stock::wiring::series(blockCount()); }
    bool wired() const noexcept { return current.wired; }
    // Whether the two can be wired: they are not already, and the wire would make no loop.
    juce::String connectProblem(int from, int to) const {
        auto list = wires();
        list.push_back({from, to, 1.0f});
        return stock::wiring::problem(list, blockCount());
    }
    bool connect(int from, int to, float level = 1.0f) {
        auto list = wires();
        list.push_back({from, to, level});
        if (stock::wiring::problem(list, blockCount()).isNotEmpty()) return false;
        rewire(std::move(list));
        return true;
    }
    bool disconnect(int from, int to) {
        auto list = wires();
        const auto found = std::find_if(list.begin(), list.end(), [=](const stock::wiring::Wire& w) { return w.from == from && w.to == to; });
        if (found == list.end() || blockCount() > stock::wiring::maxBlocks) return false;
        list.erase(found);
        rewire(std::move(list));
        return true;
    }
    bool setLevel(int from, int to, float level) {
        auto list = wires();
        const auto found = std::find_if(list.begin(), list.end(), [=](const stock::wiring::Wire& w) { return w.from == from && w.to == to; });
        if (found == list.end() || !(level >= 0.0f && level <= stock::wiring::maxLevel) || found->level == level
            || blockCount() > stock::wiring::maxBlocks) return false;
        found->level = level;
        rewire(std::move(list));
        return true;
    }
    // Drops the wiring: the blocks run in the order they are listed.
    bool backToChain() {
        if (!current.wired) return false;
        push();
        current.wired = false;
        current.wires.clear();
        return true;
    }

    bool canUndo() const noexcept { return !history.empty(); }
    bool undo() {
        if (history.empty()) return false;
        current = std::move(history.back());
        history.pop_back();
        return true;
    }

    // Starts again from an empty canvas, or from a rack's stock effects (Save rack as user device).
    void clear() { current = {}; saved = current; savedFile = juce::File{}; history.clear(); }
    void startFrom(user_device::Device device) { current = std::move(device); saved = {}; savedFile = juce::File{}; history.clear(); }

    // Why the device cannot be saved yet, or an empty string.
    juce::String saveProblem() const {
        if (current.name.trim().isEmpty()) return "Give the device a name first.";
        return user_device::problem(current);
    }
    // Writes the device into the library folder as "<name>.aliendevice" (or to `file`), replacing a device of the same name.
    bool save(const juce::File& folder, juce::File& written, juce::String& error) {
        error = saveProblem();
        if (error.isNotEmpty()) return false;
        if (!folder.isDirectory() && !folder.createDirectory()) { error = "Cannot create the folder " + folder.getFullPathName(); return false; }
        const auto name = juce::File::createLegalFileName(current.name.trim());
        if (name.isEmpty()) { error = "That name cannot be used as a file name."; return false; }
        written = folder.getChildFile(name + user_device::extension);
        if (!written.replaceWithText(user_device::toJson(current), false, false, nullptr)) { error = "Could not write " + written.getFullPathName() + "."; return false; }
        saved = current; savedFile = written;
        return true;
    }
    bool load(const juce::File& file, juce::String& error) {
        if (file.getSize() > user_device::maxFileBytes) { error = "That user device is too large to load."; return false; }
        auto device = user_device::fromJson(file.loadFileAsString(), error);
        if (!device) return false;
        current = std::move(*device); saved = current; savedFile = file; history.clear();
        return true;
    }
    // Gives a saved device another name, inside its file and as its file name. The new file is written before the old one
    // goes, so a failure leaves the device as it was. A device open here follows, so its next Save goes to the same file.
    // `file` is a copy and `renamed` is set last, so a caller can pass one variable for both.
    bool renameSaved(const juce::File file, const juce::String& wanted, juce::File& renamed, juce::String& error) {
        const auto name = wanted.trim();
        if (name.isEmpty()) { error = "A device needs a name."; return false; }
        if (name.length() > user_device::maxNameChars) { error = "The name can be at most " + juce::String(user_device::maxNameChars) + " characters."; return false; }
        const auto fileName = juce::File::createLegalFileName(name);
        if (fileName.isEmpty()) { error = "That name cannot be used as a file name."; return false; }
        if (!file.existsAsFile()) { error = "That device is no longer in the folder."; return false; }
        if (file.getSize() > user_device::maxFileBytes) { error = "That user device is too large to load."; return false; }
        auto device = user_device::fromJson(file.loadFileAsString(), error);
        if (!device) return false;
        const auto oldName = device->name;
        const auto target = file.getSiblingFile(fileName + user_device::extension);
        const bool sameFile = target == file;   // the same name, or on Windows another case of it
        if (!sameFile && target.exists()) { error = "Another saved device is called " + target.getFileNameWithoutExtension() + "."; return false; }
        device->name = name;
        if (!target.replaceWithText(user_device::toJson(*device), false, false, nullptr)) { error = "Could not write " + target.getFullPathName() + "."; return false; }
        if (sameFile ? !file.moveFileTo(target) : !file.deleteFile()) {
            if (!sameFile) target.deleteFile();
            error = "Could not rename " + file.getFullPathName() + "."; return false;
        }
        if (savedFile != juce::File{} && savedFile == file) {
            savedFile = target; saved.name = name;
            if (current.name == oldName) current.name = name;
            for (auto& step : history) if (step.name == oldName) step.name = name;
        }
        renamed = target;
        return true;
    }
    // Takes a saved device out of the folder with `discard` (the window moves it to the recycle bin). A device open here
    // stays on the canvas, unsaved.
    bool removeSaved(const juce::File& file, const std::function<bool(const juce::File&)>& discard, juce::String& error) {
        if (!file.existsAsFile()) { error = "That device is no longer in the folder."; return false; }
        if (!discard(file)) { error = "Could not delete " + file.getFullPathName() + "."; return false; }
        if (savedFile != juce::File{} && savedFile == file) { savedFile = juce::File{}; saved = {}; }
        return true;
    }
    // The saved devices in a folder, by name.
    static juce::Array<juce::File> library(const juce::File& folder) {
        juce::Array<juce::File> files;
        if (folder.isDirectory()) files = folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + user_device::extension);
        files.sort();
        return files;
    }

private:
    void rewire(std::vector<stock::wiring::Wire> list) {
        push();
        current.wired = true;
        current.wires = std::move(list);
    }
    template <class Map> void renumber(Map map) {
        for (auto& w : current.wires) {
            if (w.from >= 0) w.from = map(w.from);
            if (w.to >= 0) w.to = map(w.to);
        }
    }
    void push() {
        history.push_back(current);
        if (history.size() > maxHistory) history.erase(history.begin());
    }
    user_device::Device current, saved;
    juce::File savedFile;   // where `saved` is; none for a device never saved
    std::vector<user_device::Device> history;
};
} // namespace alien::plug_studio
