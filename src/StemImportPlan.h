#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

// PARITY-35 part 1: which stem files a separation wrote, and the track each one goes on. The four WAV names are the
// ones StemFileExport.h writes, in the same order as its Stem enum, so tracks come out Drums, Bass, Other, Vocals.
namespace alien::stem_import {
struct Entry { juce::String trackName; juce::File file; };

// The four entries for a stem folder, or none unless all four files are there: a partly written folder is never
// half imported.
inline std::vector<Entry> plan(const juce::File& directory) {
    static constexpr std::array<const char*, 4> names{"Drums", "Bass", "Other", "Vocals"};
    std::vector<Entry> entries;
    if (!directory.isDirectory()) return entries;
    for (const auto* name : names) {
        const auto file = directory.getChildFile(juce::String(name) + ".wav");
        if (!file.existsAsFile()) return {};
        entries.push_back({name, file});
    }
    return entries;
}
} // namespace alien::stem_import
