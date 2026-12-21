#pragma once
// T2-02: reading an .sf2 for a Channel Rack channel. A SoundFont is not audio: it becomes a clip with no PCM of its
// own that carries the parsed file (SessionAudioClip::soundFont), and the rack plays its first preset. Only the rack
// reads SoundFonts; Session clips and the other audio pickers still refuse them.
#include "AudioClipImport.h"
#include "Sf2.h"

namespace alien {

inline bool isSoundFontFile(const juce::File& file) { return file.hasFileExtension("sf2"); }
inline juce::String soundFontWildcard() { return juce::String(audio_import::wildcard) + ";*.sf2"; }

// Called only from an import worker.
inline AudioClipImportResult decodeSoundFont(const juce::File& file) {
    if (!file.existsAsFile()) return {{}, "The selected SoundFont no longer exists."};
    const auto size = file.getSize();
    if (size <= 0 || static_cast<std::uint64_t>(size) > SessionAudioClip::maxDecodedBytes) return {{}, "SoundFonts larger than 128 MiB are not supported."};
    juce::MemoryBlock bytes;
    if (!file.loadFileAsData(bytes) || bytes.getSize() != static_cast<std::size_t>(size)) return {{}, "The SoundFont could not be read."};
    std::string why;
    auto parsed = sf2::parse(static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize(), &why);
    if (!parsed) return {{}, juce::String(why)};
    if (parsed->presets.empty()) return {{}, "The SoundFont has no presets."};
    auto clip = std::make_shared<SessionAudioClip>();
    clip->soundFont = std::make_shared<const sf2::File>(std::move(*parsed));
    clip->soundFontPreset = 0;
    clip->sampleRate = 44100.0; clip->channels = 1;
    return {std::move(clip), {}};
}

// What the Channel Rack decodes: a SoundFont, or any audio the rest of the app takes.
inline AudioClipImportResult decodeRackAudioClip(const juce::File& file) {
    return isSoundFontFile(file) ? decodeSoundFont(file) : decodeSessionAudioClip(file);
}

}  // namespace alien
