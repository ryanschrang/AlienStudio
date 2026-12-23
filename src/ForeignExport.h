#pragma once

// REQ-30: writes the session as another DAW's project. Worker thread. The caller reads what only a loaded plugin
// knows (its class ID and preset) on the message thread first; see PluginHost::exportIdentity.

#include "DawProjectExport.h"
#include "PluginStateConvert.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>

namespace alien::foreign_export {

inline constexpr const char* wildcard = "*.dawproject";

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
    return dawproject::write(data, file, context, notes, error);
}

} // namespace alien::foreign_export
