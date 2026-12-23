#pragma once

// REQ-30: opens another DAW's project as a session. Worker thread. Plugins are matched against the ones this
// computer has already scanned; nothing is loaded here.

#include "AbletonImport.h"
#include "DawProjectFile.h"
#include "FlStudioImport.h"
#include "ForeignProject.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace alien::foreign_import {

inline constexpr const char* wildcard = "*.dawproject;*.als;*.flp";

// The scanned plugin a file means, or nullptr. CLAP ids survive in PluginDescription::uniqueId (ClapHost.h). VST3
// class ids do not, so a VST3 is matched by name, and by maker when both say one.
inline const juce::PluginDescription* find(const juce::Array<juce::PluginDescription>& known, const dawproject::PluginRef& ref) {
    const juce::PluginDescription* byName = nullptr;
    for (const auto& d : known) {
        if (!d.pluginFormatName.equalsIgnoreCase(ref.format)) continue;
        if (ref.format == "CLAP" && ref.id.isNotEmpty() && d.uniqueId == ref.id.hashCode()) return &d;
        if (ref.name.isEmpty() || !d.name.equalsIgnoreCase(ref.name)) continue;
        if (ref.vendor.isEmpty() || d.manufacturerName.equalsIgnoreCase(ref.vendor)) return &d;
        byName = &d;
    }
    return byName;
}

inline bool resolve(const juce::Array<juce::PluginDescription>& known, const dawproject::PluginRef& ref, PluginState& out) {
    const auto* description = find(known, ref);
    if (description == nullptr) return false;
    const auto xml = description->createXml();
    if (xml == nullptr) return false;
    juce::MemoryBlock state;
    if (ref.format == "VST3") {
        plugin_state::Vst3Chunks chunks;
        if (plugin_state::readVstPreset(ref.state, chunks)) state = plugin_state::juceVst3State(chunks);
    } else state = ref.state;
    if (state.getSize() > plugin_state::maxStateBytes) state.reset();
    PluginState loaded(xml->toString(), state.isEmpty() ? juce::String{} : state.toBase64Encoding());
    if (!loaded.valid()) return false;
    out = std::move(loaded);
    return true;
}

// Where an import's audio is copied: beside the file, or in the application's folder when that cannot be written.
inline juce::File mediaFolder(const juce::File& file) {
    const auto name = file.getFileNameWithoutExtension() + " media";
    auto parent = file.getParentDirectory();
    if (!parent.hasWriteAccess())
        parent = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio").getChildFile("Imported media");
    return parent.getNonexistentChildFile(name, "", true);
}

// A sample a Live set names: in its project folder first, else where the set says it was.
inline juce::String abletonMedia(const juce::File& set, const juce::String& relative, const juce::String& absolute) {
    if (relative.isNotEmpty() && !juce::File::isAbsolutePath(relative) && dawproject::usableOutsidePath(relative))
        for (const auto& folder : {set.getParentDirectory(), set.getParentDirectory().getParentDirectory()})
            if (const auto file = folder.getChildFile(relative); file.existsAsFile()) return file.getFullPathName();
    if (juce::File::isAbsolutePath(absolute) && dawproject::usableOutsidePath(absolute))
        if (const juce::File file(absolute); file.existsAsFile()) return file.getFullPathName();
    return {};
}

// A sample an FL project names: where it says, else a file of that name beside the project.
inline juce::String flStudioMedia(const juce::File& project, const juce::String& path) {
    if (!dawproject::usableOutsidePath(path)) return {};
    if (juce::File::isAbsolutePath(path))
        if (const juce::File file(path); file.existsAsFile()) return file.getFullPathName();
    const auto name = path.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false);
    const auto beside = project.getSiblingFile(name);
    return name.isNotEmpty() && beside.existsAsFile() ? beside.getFullPathName() : juce::String{};
}

inline foreign::Built load(const juce::File& file, const juce::Array<juce::PluginDescription>& known) {
    foreign::Built built;
    foreign::Project project;
    const auto plugin = [&known](const dawproject::PluginRef& ref, PluginState& state) { return resolve(known, ref, state); };
    if (!file.existsAsFile()) built.error = "The file does not exist.";
    else if (file.hasFileExtension("als")) {
        ableton::Context context;
        context.plugin = plugin;
        context.media = [&file](const juce::String& relative, const juce::String& absolute) { return abletonMedia(file, relative, absolute); };
        if (ableton::open(file, context, project, built.error)) return foreign::build(project);
    } else if (file.hasFileExtension("flp")) {
        flstudio::Context context;
        context.plugin = plugin;
        context.media = [&file](const juce::String& path) { return flStudioMedia(file, path); };
        if (flstudio::open(file, context, project, built.error)) return foreign::build(project);
    } else if (dawproject::open(file, mediaFolder(file), plugin, project, built.error)) return foreign::build(project);
    return built;
}

} // namespace alien::foreign_import
