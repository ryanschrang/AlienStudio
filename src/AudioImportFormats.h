#pragma once

#include "M4aAudioFormat.h"
#include <juce_core/juce_core.h>

namespace alien::audio_import {

// Audio import formats backed by JUCE's built-in readers (AudioFormatManager::registerBasicFormats).
// Intentionally depends only on juce_core so GUI/drag helpers stay lightweight.
inline constexpr const char* extensions = "wav;mp3;flac;aiff;aif;ogg;m4a;aac";
inline constexpr const char* wildcard = "*.wav;*.mp3;*.flac;*.aiff;*.aif;*.ogg;*.m4a;*.aac";
inline constexpr const char* formatList = "WAV, MP3, FLAC, AIFF, OGG, M4A or AAC";
inline constexpr const char* shortFormatList = "WAV / MP3 / FLAC / AIFF / OGG / M4A / AAC";

inline bool isSupportedExtension(const juce::String& extension) {
    auto lower = extension.toLowerCase();
    if (lower.startsWithChar('.')) lower = lower.substring(1);
    return lower == "wav" || lower == "mp3" || lower == "flac"
        || lower == "aiff" || lower == "aif" || lower == "ogg" || lower == "m4a" || lower == "aac";
}

inline bool isSupportedFile(const juce::File& file) {
    return file != juce::File{} && file.hasFileExtension(extensions);
}

inline juce::String chooseAudioFileMessage() {
    return juce::String("Choose a ") + formatList + " audio file.";
}

inline juce::String chooseSampleMessage() {
    return juce::String("Choose a ") + formatList + " sample.";
}

inline juce::String chooseSourceMessage() {
    return juce::String("Choose a ") + formatList + " source.";
}

inline juce::String chooseImpulseMessage() {
    return juce::String("Choose a ") + formatList + " impulse response.";
}

inline juce::String decodeFailureMessage(const juce::File& file) {
    auto ext = file.getFileExtension().toLowerCase();
    if (ext.startsWithChar('.')) ext = ext.substring(1);
    if (ext == "mp3")
        return "This build could not decode the MP3 file. On Windows, check that the system MP3 codec is available.";
    if (ext == "flac")
        return "The FLAC file is damaged or uses an unsupported encoding.";
    if (ext == "aiff" || ext == "aif")
        return "The AIFF file is damaged or uses an unsupported encoding.";
    if (ext == "ogg")
        return "The OGG file is damaged or uses an unsupported encoding.";
    if (ext == "m4a" || ext == "aac")
        return "This build could not decode the M4A/AAC file. On Windows, check that the system AAC codec (Media Foundation) is installed; N editions need the Media Feature Pack.";
    return "The WAV file is damaged or uses an unsupported encoding.";
}

// Single registration hook for audio readers (future platform codecs, e.g. Windows Media Foundation M4A/AAC, plug in here).
template <typename FormatManager>
inline void registerFormats(FormatManager& formats) {
    formats.registerBasicFormats();
    registerM4a(formats);
}

} // namespace alien::audio_import
