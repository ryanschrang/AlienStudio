#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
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

// PARITY-35 part 2: where the four stem tracks start. A Song clip that plays the separated file from its first sample,
// unstretched and at its own pitch, is "aligned": stems placed at its start line up with it sample for sample, so it
// can be muted in their place. A trimmed, warped or transposed clip is not aligned, because the stems are the whole
// file at its own speed and pitch.
struct SourceClip {
    std::uint32_t id{};
    std::int64_t start{};
    bool muted{}, aligned{};
};
struct Placement {
    std::int64_t tick{};
    std::vector<std::uint32_t> mute;   // the original clip the stems replace, or nothing
    bool remove{};                     // PARITY-35 part 3: `mute` names clips to delete instead of mute
};
// The earliest aligned clip that is still heard: the stems go under it and it is muted. None when no clip qualifies.
inline std::optional<Placement> underOriginal(const std::vector<SourceClip>& clips) {
    const SourceClip* best = nullptr;
    for (const auto& clip : clips)
        if (clip.aligned && !clip.muted && (best == nullptr || clip.start < best->start || (clip.start == best->start && clip.id < best->id)))
            best = &clip;
    if (best == nullptr) return std::nullopt;
    return Placement{best->start, {best->id}};
}
// PARITY-35 part 3: the same line-up, but the original clip is taken off the Song (one Undo step puts it back) instead
// of left muted.
inline std::optional<Placement> replaceOriginal(const std::vector<SourceClip>& clips) {
    auto placement = underOriginal(clips);
    if (placement) placement->remove = true;
    return placement;
}
// The stems at the Song cursor (clamped to the Song's start), with nothing muted.
inline Placement atTick(std::int64_t cursor) { return Placement{std::max<std::int64_t>(0, cursor), {}}; }
} // namespace alien::stem_import
