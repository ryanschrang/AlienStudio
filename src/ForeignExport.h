#pragma once

// REQ-30, EXPORT-ALS, EXPORT-FLP: writes the session as another DAW's project, in the format the file's extension names. Worker thread. The caller reads what only a loaded plugin
// knows (its class ID and preset) on the message thread first; see PluginHost::exportIdentity.

#include "AbletonExport.h"
#include "DawProjectExport.h"
#include "FlStudioExport.h"
#include "PluginStateConvert.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>

namespace alien::foreign_export {

inline constexpr const char* wildcard = "*.dawproject;*.als;*.flp";

// The file an export goes to: the name as chosen when it has a format's extension, else as a DAWproject.
inline juce::File target(const juce::File& chosen) {
    return chosen.hasFileExtension("als;flp;dawproject") ? chosen : chosen.withFileExtension("dawproject");
}

struct PluginIdentity {
    juce::String format;   // "VST3" or "CLAP"
    juce::String id;       // VST3 class ID in hex, or the CLAP plugin id
    juce::MemoryBlock preset;
};
using PluginIdentities = std::map<std::uint64_t, PluginIdentity>;   // by PluginState::instanceId

inline bool write(const SessionProjectData& data, const juce::File& file, const PluginIdentities& plugins,
                  juce::StringArray& notes, juce::String& error) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    dawproject::ExportContext context;
    context.audio = [&formats](const juce::String& path, dawproject::AudioInfo& info) {
        const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(juce::File(path)));
        if (reader == nullptr || reader->sampleRate <= 0) return false;
        info = {static_cast<int>(reader->numChannels), juce::roundToInt(reader->sampleRate),
                static_cast<double>(reader->lengthInSamples) / reader->sampleRate};
        return true;
    };
    context.plugin = [&plugins](const PluginState& state, bool, dawproject::PluginRef& ref) {
        const auto found = plugins.find(state.instanceId);
        const auto xml = juce::parseXML(state.descriptionXml);
        if (found == plugins.end() || xml == nullptr) return false;
        ref.format = found->second.format;
        ref.id = found->second.id;
        ref.name = xml->getStringAttribute("name");
        ref.vendor = xml->getStringAttribute("manufacturer");
        ref.state = found->second.preset;
        return true;
    };
    if (file.hasFileExtension("als")) return ableton::write(data, file, context, notes, error);
    if (file.hasFileExtension("flp")) return flstudio::write(data, file, context, notes, error);
    return dawproject::write(data, file, context, notes, error);
}

} // namespace alien::foreign_export
