#pragma once
// INST-08: the person's own presets of one stock effect or instrument. A preset is the effect's sound parameters (the
// automatable ones, as plain values) in a small JSON file under %APPDATA%\Alien Studio\Effect Presets\<effect>\, beside
// the other things they save, so an app update leaves it alone. Loading one keeps whatever is not a parameter (a loaded
// response, a learned noise profile), like a factory preset, and the project stores only the effect's state.
//
// Message thread only (it reads and writes files). A bad or oversize file is left out of the list.
#include "StockPresets.h"
#include "../MidiFxPresets.h"   // fileStem: a preset name as a Windows file name

namespace alien::user_presets {
inline constexpr const char* format = "alien-effect-preset";
inline constexpr const char* extension = ".effectpreset";
inline constexpr int version = 1;
inline constexpr juce::int64 maxBytes = 64 * 1024;
inline constexpr int maxPresets = 256;

inline juce::File defaultRoot() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("Effect Presets");
}

struct Value {
    juce::String parameter;
    double value{};
};
struct Preset {
    juce::String name;
    juce::File file;
    std::vector<Value> values;
};

// The sound parameters of `effect` as they stand.
inline std::vector<Value> capture(const juce::AudioProcessor& effect) {
    std::vector<Value> values;
    for (auto* p : effect.getParameters())
        if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->isAutomatable())
            values.push_back({ranged->getParameterID(), stock::plainValue(*ranged)});
    return values;
}

// The normalised value a saved preset gives one parameter; one it does not name goes back to its default.
inline float wanted(const std::vector<Value>& values, const juce::RangedAudioParameter& parameter) {
    for (const auto& value : values)
        if (value.parameter == parameter.getParameterID()) return parameter.convertTo0to1(static_cast<float>(value.value));
    return parameter.getDefaultValue();
}

inline void set(juce::AudioProcessor& effect, const std::vector<Value>& values) {
    for (auto* p : effect.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->isAutomatable())
            ranged->setValueNotifyingHost(wanted(values, *ranged));
}

inline bool matches(const juce::AudioProcessor& effect, const std::vector<Value>& values) {
    for (auto* p : effect.getParameters())
        if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->isAutomatable())
            if (std::abs(ranged->getValue() - wanted(values, *ranged)) > 1.0e-4f) return false;
    return true;
}

// The state `before` becomes with a saved preset loaded. Empty on success, otherwise why not.
inline juce::String prepare(const PluginState& before, const juce::String& effect, const std::vector<Value>& values,
                            juce::String& state, const stock_presets::Maker& make = stock_presets::makeDevice) {
    return stock_presets::prepareWith(before, effect, [&](juce::AudioProcessor& device) { set(device, values); }, state, make);
}

inline juce::String serialise(const juce::String& effect, const std::vector<Value>& values) {
    auto* numbers = new juce::DynamicObject();
    for (const auto& value : values) numbers->setProperty(juce::Identifier(value.parameter), value.value);
    auto* object = new juce::DynamicObject();
    object->setProperty("format", juce::String(format));
    object->setProperty("version", version);
    object->setProperty("effect", effect);
    object->setProperty("values", juce::var(numbers));
    return juce::JSON::toString(juce::var(object));
}

inline bool parse(const juce::String& text, const juce::String& effect, std::vector<Value>& out) {
    const auto parsed = juce::JSON::parse(text);
    if (!parsed.isObject() || parsed["format"].toString() != format || !parsed["version"].isInt()
        || static_cast<int>(parsed["version"]) != version || parsed["effect"].toString() != effect) return false;
    const auto* numbers = parsed["values"].getDynamicObject();
    if (numbers == nullptr || numbers->getProperties().size() == 0) return false;
    std::vector<Value> values;
    for (const auto& entry : numbers->getProperties()) {
        const auto& v = entry.value;
        if (!(v.isInt() || v.isInt64() || v.isDouble()) || !std::isfinite(static_cast<double>(v))) return false;
        values.push_back({entry.name.toString(), static_cast<double>(v)});
    }
    out = std::move(values);
    return true;
}

// The presets saved for `effect`, by name (at most maxPresets). `root` is the folder that holds one folder per effect.
inline std::vector<Preset> list(const juce::File& root, const juce::String& effect) {
    std::vector<Preset> presets;
    const auto folder = root.getChildFile(effect);
    if (!folder.isDirectory()) return presets;
    for (const auto& entry : juce::RangedDirectoryIterator(folder, false, juce::String("*") + extension, juce::File::findFiles)) {
        if (static_cast<int>(presets.size()) >= maxPresets) break;
        const auto file = entry.getFile();
        std::vector<Value> values;
        if (file.getSize() <= maxBytes && parse(file.loadFileAsString(), effect, values))
            presets.push_back({file.getFileNameWithoutExtension(), file, std::move(values)});
    }
    std::sort(presets.begin(), presets.end(), [](const Preset& a, const Preset& b) { return a.name.compareIgnoreCase(b.name) < 0; });
    return presets;
}

// Saves `values` as `name`, replacing a preset of that name. The file is written whole or not at all. Empty on success.
inline juce::String save(const juce::File& root, const juce::String& effect, const juce::String& name,
                         const std::vector<Value>& values) {
    const auto stem = midifx_presets::fileStem(name);
    if (stem.isEmpty()) return locale::tr(locale::Id::fxpBadName);
    if (values.empty()) return locale::tr(locale::Id::fxpNothingToSave);
    const auto folder = root.getChildFile(effect);
    if (!folder.createDirectory().wasOk()) return locale::tr(locale::Id::fxpWriteFailed);
    const auto file = folder.getChildFile(stem + extension);
    juce::TemporaryFile temporary(file);
    if (!temporary.getFile().replaceWithText(serialise(effect, values), false, false, "\n")
        || !temporary.overwriteTargetFileWithTemporary()) return locale::tr(locale::Id::fxpWriteFailed);
    return {};
}

// To the Recycle Bin, so a wrong click can be taken back.
inline bool remove(const Preset& preset) { return preset.file.existsAsFile() && preset.file.moveToTrash(); }
} // namespace alien::user_presets
