#pragma once
// PARITY-09: MIDI FX chain presets. A preset is a whole chain (its devices, order, on/off and numbers) kept as a
// small JSON file in the person's own folder, so a chain made on one track can be put on another or reused in
// another project; a few factory chains ship in the program. Loading a preset replaces the track's chain, and the
// devices get fresh ids, so a lane that followed an old device never ends up on a different one.
//
// Message thread only (it reads and writes files). A bad or oversize file is refused and leaves the chain alone.
#include "MidiFxJson.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <vector>

namespace alien::midifx_presets {
inline constexpr const char* format = "alien-midi-fx-preset";
inline constexpr int version = 1;
inline constexpr juce::int64 maxBytes = 64 * 1024;
inline constexpr int maxNameLength = 64;
inline constexpr int maxPresets = 512;

inline juce::File defaultFolder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("MIDI FX Presets");
}

// A preset name as a file name: trimmed, characters Windows does not allow in one become "_". Empty when the name is
// unusable (blank, too long, or a reserved device name).
inline juce::String fileStem(const juce::String& name) {
    auto stem = name.trim();
    if (stem.isEmpty() || stem.length() > maxNameLength) return {};
    for (const auto c : juce::String("\\/:*?\"<>|")) stem = stem.replaceCharacter(c, '_');
    while (stem.endsWithChar('.') || stem.endsWithChar(' ')) stem = stem.dropLastCharacters(1);
    if (stem.isEmpty() || stem.startsWithChar('.')) return {};
    const auto upper = stem.toUpperCase();
    for (const char* reserved : {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "LPT1", "LPT2", "LPT3"})
        if (upper == reserved) return {};
    return stem;
}

struct Preset {
    juce::String name;
    juce::File file;   // none for a factory preset
    int factory{-1};   // the factory preset's number, or -1 for a file
    bool isFactory() const noexcept { return factory >= 0; }
};

// The chain with every device given an id that no device of `current` has, in order. A lane of the track's old chain
// is dropped with its device, so it cannot meet a new device that happens to share its number.
inline midifx::ChainSettings withFreshIds(midifx::ChainSettings chain, const midifx::ChainSettings& current) {
    std::uint16_t next = 1;
    for (int i = 0; i < chain.count; ++i) {
        while (current.indexOfId(next) >= 0) ++next;
        chain.devices[static_cast<std::size_t>(i)].id = next++;
    }
    return chain;
}

inline midifx::ChainSettings build(std::initializer_list<midifx::Device> devices) {
    midifx::ChainSettings chain;
    for (const auto& d : devices) chain.add(d);
    return chain;
}
inline midifx::Device device(midifx::Kind kind, std::initializer_list<float> numbers = {}) {
    auto d = midifx::Device::make(kind);
    int i = 0;
    for (const float v : numbers) d.param[static_cast<std::size_t>(i++)] = v;
    return d;
}

struct FactoryPreset { const char* name; midifx::ChainSettings chain; };
// Chain ids here are only placeholders; withFreshIds gives the real ones.
inline const std::vector<FactoryPreset>& factoryPresets() {
    using midifx::Kind;
    static const std::vector<FactoryPreset> presets{
        {"Major triad", build({device(Kind::chord, {0, 0})})},
        {"Minor 7th stabs", build({device(Kind::chord, {7, 0}), device(Kind::noteLength, {1, 0})})},
        {"Octave doubler", build({device(Kind::chord, {10, 0})})},
        {"Up arpeggio, 1/16", build({device(Kind::arpeggiator, {4, 0, 1})})},
        {"Chord arpeggio, 2 octaves", build({device(Kind::chord, {0, 0}), device(Kind::arpeggiator, {4, 0, 2})})},
        {"Keep in C minor", build({device(Kind::scale, {0, 1})})},
        {"Staccato", build({device(Kind::noteLength, {1, 0})})},
        {"Loose and human", build({device(Kind::random, {30, 1, 12}), device(Kind::velocity, {40, 110, 0})})},
    };
    return presets;
}

// A preset file: {"format", "version", "devices": [...]}.
inline juce::String serialise(const midifx::ChainSettings& chain) {
    auto* object = new juce::DynamicObject();
    object->setProperty("format", juce::String(format));
    object->setProperty("version", version);
    object->setProperty("devices", midiFxToVar(chain));
    return juce::JSON::toString(juce::var(object));
}

inline bool parse(const juce::String& text, midifx::ChainSettings& out, juce::String& error) {
    const auto parsed = juce::JSON::parse(text);
    if (!parsed.isObject() || parsed["format"].toString() != format || !parsed["version"].isInt() || static_cast<int>(parsed["version"]) != version) {
        error = "That is not a MIDI effects preset."; return false;
    }
    midifx::ChainSettings chain;
    if (!midiFxFromVar(parsed["devices"], chain)) { error = "That preset's effects are not valid."; return false; }
    if (chain.empty()) { error = "That preset has no effects."; return false; }
    out = chain;
    return true;
}

// The presets saved in `folder`, by name (at most maxPresets).
inline std::vector<Preset> list(const juce::File& folder) {
    std::vector<Preset> presets;
    if (!folder.isDirectory()) return presets;
    for (const auto& entry : juce::RangedDirectoryIterator(folder, false, "*.midifxpreset", juce::File::findFiles)) {
        if (static_cast<int>(presets.size()) >= maxPresets) break;
        presets.push_back({entry.getFile().getFileNameWithoutExtension(), entry.getFile(), -1});
    }
    std::sort(presets.begin(), presets.end(), [](const Preset& a, const Preset& b) { return a.name.compareIgnoreCase(b.name) < 0; });
    return presets;
}

// Saves `chain` as `name` in `folder`, replacing a preset of that name. The file is written whole or not at all.
inline bool save(const juce::File& folder, const juce::String& name, const midifx::ChainSettings& chain, juce::String& error) {
    const auto stem = fileStem(name);
    if (stem.isEmpty()) { error = "Give the preset a name of up to " + juce::String(maxNameLength) + " characters."; return false; }
    if (chain.empty() || !chain.valid()) { error = "Add a MIDI effect before saving a preset."; return false; }
    if (!folder.createDirectory().wasOk()) { error = "The preset folder could not be created."; return false; }
    const auto file = folder.getChildFile(stem + ".midifxpreset");
    juce::TemporaryFile temporary(file);
    if (!temporary.getFile().replaceWithText(serialise(chain), false, false, "\n") || !temporary.overwriteTargetFileWithTemporary()) {
        error = "The preset could not be written."; return false;
    }
    return true;
}

inline bool load(const juce::File& file, midifx::ChainSettings& out, juce::String& error) {
    if (!file.existsAsFile() || file.getSize() > maxBytes) { error = "That preset file is missing or too large."; return false; }
    return parse(file.loadFileAsString(), out, error);
}

inline bool remove(const juce::File& file) { return file.existsAsFile() && file.moveToTrash(); }
} // namespace alien::midifx_presets
