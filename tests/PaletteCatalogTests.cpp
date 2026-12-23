#include "PaletteCatalog.h"
#include <cstdlib>
#include <iostream>
#include <string>

using namespace alien::palette;

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

int main() {
    const auto presets = factoryPresetEntries();
    require(static_cast<int>(presets.size()) == alien::presetCount, "every factory preset is a palette row");
    int kick = -1;
    for (int i = 0; i < alien::presetCount; ++i)
        if (std::string(alien::presetNames[static_cast<std::size_t>(i)]) == "Drum Kick") kick = i;
    require(kick >= 0, "Drum Kick is a factory preset");
    require(isFactoryPresetId(presets[static_cast<std::size_t>(kick)].id), "a preset id is in the preset range");
    require(factoryPresetIndex(presets[static_cast<std::size_t>(kick)].id) == kick, "a preset id decodes to its index");
    require(pluginPaletteIndex(presets[static_cast<std::size_t>(kick)].id) < 0, "a preset id is not a plugin id");

    const auto kickHits = rank(presets, "kick");
    require(!kickHits.empty() && presets[static_cast<std::size_t>(kickHits.front().index)].label == "Drum Kick",
            "typing kick ranks Drum Kick first among presets");
    require(rank(presets, "preset kick").size() == 3, "the Preset group word narrows the search to the three kick presets");

    const auto catalog = alien::PluginBrowser::entriesFor({});
    const auto plugins = pluginPaletteEntries(catalog);
    require(!plugins.empty(), "stock devices are palette rows even before a scan");

    // PARITY-38: an ARA-capable plug-in says so in its browser row, and a search for "ara" finds it.
    juce::KnownPluginList araList;
    juce::PluginDescription ara;
    ara.name = "Note Surgeon"; ara.pluginFormatName = "VST3"; ara.fileOrIdentifier = "surgeon.vst3"; ara.hasARAExtension = true;
    araList.addType(ara);
    const auto araRows = alien::PluginBrowser::entriesFor(araList);
    const auto araFound = alien::PluginBrowser::matching(araRows, "ara surgeon", alien::PluginBrowser::Kind::all);
    require(araFound.size() == 1 && araRows[static_cast<std::size_t>(araFound.front())].format == "VST3 ARA", "an ARA plug-in's row is marked ARA");
    bool foundReverb = false;
    for (const auto& row : plugins)
        if (row.label == "Alien Reverb" && row.group.contains("Effect") && row.enabled) foundReverb = true;
    require(foundReverb, "Alien Reverb is an enabled effect row");
    const auto reverb = rank(plugins, "reverb");
    require(!reverb.empty() && plugins[static_cast<std::size_t>(reverb.front().index)].label == "Alien Reverb",
            "typing reverb ranks Alien Reverb");
    require(!rank(plugins, "plugin reverb").empty(), "a Plugin group word plus the name matches");

    alien::PluginBrowser::Entry blocked;
    blocked.name = "Broken Delay";
    blocked.maker = "Example";
    blocked.instrument = false;
    blocked.blocked = true;
    const auto held = pluginPaletteEntries({blocked});
    require(held.size() == 1 && !held[0].enabled, "a blocked plugin is listed and disabled");
    require(held[0].id == pluginPaletteIdBase && pluginPaletteIndex(held[0].id) == 0, "the first plugin id is the base");
    require(!isFactoryPresetId(held[0].id), "a plugin id is not a preset id");

    std::cout << "PaletteCatalogTests passed\n";
    return 0;
}
