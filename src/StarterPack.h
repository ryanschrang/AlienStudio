#pragma once
// The Starter Pack: one-shots, loops and MIDI clips that ship next to the executable, in a
// "Starter Pack" folder copied there by the build. Every file comes from an openly licensed
// source; content/Starter Pack/manifest.csv says which, and tools/build_starter_pack.py
// rebuilds the folder from pinned downloads. Message thread only: it lists files on disk.
#include <juce_core/juce_core.h>
#include <algorithm>
#include <vector>

namespace alien::starterPack {

inline juce::File folder() {
   #if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("../Resources/Starter Pack");
   #else
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getSiblingFile("Starter Pack");
   #endif
}

// One sample: its category (its folder under Drums or Sounds, such as "Kicks" or "Loops") and its file.
struct DrumSample {
    juce::String category;
    juce::File file;
};

// The pack's samples: the drum one-shots (the folders under Drums), then the bass, synth, effect
// and loop sounds (the folders under Sounds), each by category then name, in a stable order. Empty
// when the pack is missing (a development build that has not copied it, or a user who deleted it).
inline std::vector<DrumSample> drumSamples(const juce::File& root = folder()) {
    std::vector<DrumSample> samples;
    for (const auto* top : {"Drums", "Sounds"}) {
        const auto drums = root.getChildFile(top);
        if (!drums.isDirectory()) continue;
        auto categories = drums.findChildFiles(juce::File::findDirectories, false);
        std::sort(categories.begin(), categories.end(), [](const auto& a, const auto& b) { return a.getFileName().compareNatural(b.getFileName()) < 0; });
        for (const auto& category : categories) {
            auto files = category.findChildFiles(juce::File::findFiles, false, "*.wav");
            std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.getFileName().compareNatural(b.getFileName()) < 0; });
            for (const auto& file : files) samples.push_back({category.getFileName(), file});
        }
    }
    return samples;
}

// One MIDI clip: its category (its folder under MIDI, such as "Chord Progressions/Major" or "Drum Grooves")
// and its file.
struct MidiClip {
    juce::String category;
    juce::File file;
    bool isDrumGroove() const { return category.startsWith("Drum Grooves"); }
};

// The pack's MIDI clips, by category then name, in a stable order. Empty when the pack is missing.
inline std::vector<MidiClip> midiClips(const juce::File& root = folder()) {
    std::vector<MidiClip> clips;
    const auto midi = root.getChildFile("MIDI");
    if (!midi.isDirectory()) return clips;
    for (const auto& entry : juce::RangedDirectoryIterator(midi, true, "*.mid", juce::File::findFiles))
        clips.push_back({entry.getFile().getParentDirectory().getRelativePathFrom(midi).replaceCharacter('\\', '/'), entry.getFile()});
    std::sort(clips.begin(), clips.end(), [](const auto& a, const auto& b) {
        if (const int order = a.category.compareNatural(b.category); order != 0) return order < 0;
        return a.file.getFileName().compareNatural(b.file.getFileName()) < 0;
    });
    return clips;
}

} // namespace alien::starterPack
