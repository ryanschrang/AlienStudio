#pragma once

#include "M4aAudioFormat.h"
#include "RexAudioFormat.h"
#include <juce_core/juce_core.h>

namespace alien::audio_import {

// Audio import formats backed by JUCE's built-in readers (AudioFormatManager::registerBasicFormats).
// Intentionally depends only on juce_core so GUI/drag helpers stay lightweight.
// REX/REX2 (PARITY-03): see RexImport.h / docs/AUDIO_REX.md — proprietary compressed RX2 is refused at decode.
inline constexpr const char* extensions = "wav;mp3;flac;aiff;aif;ogg;m4a;aac;rex;rx2";
inline constexpr const char* wildcard = "*.wav;*.mp3;*.flac;*.aiff;*.aif;*.ogg;*.m4a;*.aac;*.rex;*.rx2";
inline constexpr const char* formatList = "WAV, MP3, FLAC, AIFF, OGG, M4A, AAC, REX or REX2";
inline constexpr const char* shortFormatList = "WAV / MP3 / FLAC / AIFF / OGG / M4A / AAC / REX / REX2";

inline bool isSupportedExtension(const juce::String& extension) {
    auto lower = extension.toLowerCase();
    if (lower.startsWithChar('.')) lower = lower.substring(1);
    return lower == "wav" || lower == "mp3" || lower == "flac"
        || lower == "aiff" || lower == "aif" || lower == "ogg" || lower == "m4a" || lower == "aac"
        || lower == "rex" || lower == "rx2";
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
    if (ext == "rex")
        return "The REX file is damaged or is not a 16-bit AIFF-based REX1 loop.";
    if (ext == "rx2")
        return rex::proprietaryRx2Message();
    return "The WAV file is damaged or uses an unsupported encoding.";
}

// Single registration hook for audio readers (future platform codecs, e.g. Windows Media Foundation M4A/AAC, plug in here).
template <typename FormatManager>
inline void registerFormats(FormatManager& formats) {
    formats.registerBasicFormats();
    registerM4a(formats);
    registerRex(formats);
}

} // namespace alien::audio_import
