#pragma once
#include "CommandPaletteSearch.h"
#include "PluginBrowser.h"
#include "presets/PresetNames.h"
#include "SynthEngine.h"
#include <vector>

// Extra command-palette rows: factory presets and the plugin browser's catalog (stock devices and scanned
// plugins). Ids sit above the menu command range. Message thread only.
namespace alien::palette {

inline constexpr int factoryPresetIdBase = 40000;
inline constexpr int pluginPaletteIdBase = 50000;

inline bool isFactoryPresetId(int id) noexcept {
    return id >= factoryPresetIdBase && id < factoryPresetIdBase + presetCount;
}
inline int factoryPresetIndex(int id) noexcept { return id - factoryPresetIdBase; }

inline int pluginPaletteIndex(int id) noexcept {
    return id >= pluginPaletteIdBase ? id - pluginPaletteIdBase : -1;
}

inline std::vector<Entry> factoryPresetEntries() {
    std::vector<Entry> out;
    out.reserve(static_cast<std::size_t>(presetCount));
    for (int i = 0; i < presetCount; ++i) {
        Entry e;
        e.id = factoryPresetIdBase + i;
        e.label = preset_names::synthName(i);
        e.group = "Preset";
        e.enabled = true;
        out.push_back(std::move(e));
    }
    return out;
}

inline std::vector<Entry> pluginPaletteEntries(const std::vector<PluginBrowser::Entry>& rows) {
    std::vector<Entry> out;
    out.reserve(rows.size());
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const auto& row = rows[static_cast<std::size_t>(i)];
        Entry e;
        e.id = pluginPaletteIdBase + i;
        e.label = row.name;
        e.group = juce::String(row.instrument ? "Plugin > Instrument" : "Plugin > Effect");
        if (row.maker.isNotEmpty()) e.group << " > " << row.maker;
        e.enabled = !row.blocked;
        out.push_back(std::move(e));
    }
    return out;
}

} // namespace alien::palette
