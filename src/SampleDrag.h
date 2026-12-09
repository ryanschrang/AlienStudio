#pragma once
#include "AudioImportFormats.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::sampledrag {
inline juce::var encode(const juce::File& file) {
    if (!audio_import::isSupportedFile(file)) return {};
    return "alien-local-sample\n" + file.getFullPathName();
}
inline juce::File decode(const juce::var& value) {
    if (!value.isString()) return {};
    const auto text = value.toString();
    const juce::String prefix("alien-local-sample\n");
    if (!text.startsWith(prefix)) return {};
    const auto path = text.substring(prefix.length());
    if (path.containsAnyOf("\r\n") || !juce::File::isAbsolutePath(path)) return {};
    const juce::File file(path);
    return audio_import::isSupportedFile(file) ? file : juce::File{};
}
} // namespace alien::sampledrag
