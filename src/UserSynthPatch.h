#pragma once
#include "UserSynthPatchControls.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace alien::user_synth {
inline constexpr const char* levelsKey = "addLevels";
inline void writeLevels(juce::DynamicObject& object, const Patch& patch) {
    if (!usesLevels(patch)) return;
    juce::Array<juce::var> levels;
    for (const auto level : patch.addLevels) levels.add(static_cast<double>(level));
    object.setProperty(levelsKey, levels);
}
// INST-04: the operators of an operator FM patch.
inline constexpr const char* operatorsKey = "fmOperators";
inline void writeOperators(juce::DynamicObject& object, const Patch& patch) {
    if (patch.waveform != Waveform::operators) return;
    juce::Array<juce::var> operators;
    for (const auto& op : patch.fmOps) {
        juce::Array<juce::var> row;
        for (const auto& control : operatorControls) row.add(op.*control.field);
        operators.add(row);
    }
    object.setProperty(operatorsKey, operators);
}
// False when "fmOperators" is present but is not six rows of seven numbers in range (an absent one is fine).
inline bool readOperators(const juce::var& value, Patch& patch) {
    if (!value.hasProperty(operatorsKey)) return true;
    const auto* operators = value.getProperty(operatorsKey, {}).getArray();
    if (!operators || operators->size() != fm::operators) return false;
    for (std::size_t i = 0; i < patch.fmOps.size(); ++i) {
        const auto* row = (*operators)[static_cast<int>(i)].getArray();
        if (!row || row->size() != static_cast<int>(operatorControls.size())) return false;
        for (std::size_t k = 0; k < operatorControls.size(); ++k) {
            const auto& entry = (*row)[static_cast<int>(k)];
            if (!entry.isDouble() && !entry.isInt()) return false;
            patch.fmOps[i].*operatorControls[k].field = static_cast<double>(entry);
        }
    }
    return validOperators(patch);
}

// False when "addLevels" is present but is not eight numbers from 0 to 1 (an absent one is fine).
inline bool readLevels(const juce::var& value, Patch& patch) {
    if (!value.hasProperty(levelsKey)) return true;
    const auto* levels = value.getProperty(levelsKey, {}).getArray();
    if (!levels || levels->size() != static_cast<int>(patch.addLevels.size())) return false;
    for (std::size_t i = 0; i < patch.addLevels.size(); ++i) {
        const auto& entry = (*levels)[static_cast<int>(i)];
        if (!entry.isDouble() && !entry.isInt()) return false;
        patch.addLevels[i] = static_cast<float>(static_cast<double>(entry));
    }
    return validLevels(patch);
}

// INST-05: the whole-number choices (the struck material) are saved under their keys, only for patches they apply to.
inline void writeInts(juce::DynamicObject& object, const Patch& patch) {
    for (const auto& control : intControls)
        if (control.appliesTo(patch) && written(control.key, patch)) object.setProperty(control.key, patch.*control.field);
}
// False when a choice is present but is not a whole number in its range (an absent one is fine).
inline bool readInts(const juce::var& value, Patch& patch) {
    for (const auto& control : intControls) {
        if (!value.hasProperty(control.key)) continue;
        const auto entry = value.getProperty(control.key, {});
        if (!entry.isInt() || static_cast<int>(entry) < control.min || static_cast<int>(entry) > control.max) return false;
        patch.*control.field = static_cast<int>(entry);
    }
    return true;
}

// INST-03 part 2: a wavetable patch's user table is saved as "wtFrames", one to eight frames of 64 harmonic levels (0..1),
// only when the patch uses one. A file without it plays the built-in table.
inline constexpr const char* tableKey = "wtFrames";
inline bool usesTable(const Patch& patch) noexcept {
    return patch.waveform == Waveform::wavetable && wavetable::userTables().get(patch.wtUser) != nullptr;
}
inline void writeTable(juce::DynamicObject& object, const Patch& patch) {
    if (!usesTable(patch)) return;
    const auto* table = wavetable::userTables().get(patch.wtUser);
    juce::Array<juce::var> frames;
    for (int f = 0; f < table->frames; ++f) {
        juce::Array<juce::var> levels;
        for (int h = 0; h < wavetable::userHarmonics; ++h)
            levels.add(static_cast<double>(table->harmonics[static_cast<std::size_t>(f * wavetable::userHarmonics + h)]));
        frames.add(levels);
    }
    object.setProperty(tableKey, frames);
}
// False when "wtFrames" is present but is not one to eight arrays of 64 numbers from 0 to 1 (an absent one is fine). If the
// process has no room for one more table the patch keeps the built-in one.
inline bool readTable(const juce::var& value, Patch& patch) {
    if (!value.hasProperty(tableKey)) return true;
    const auto* frames = value.getProperty(tableKey, {}).getArray();
    if (!frames || frames->isEmpty() || frames->size() > wavetable::userMaxFrames) return false;
    wavetable::Harmonics harmonics{};
    for (int f = 0; f < frames->size(); ++f) {
        const auto* levels = (*frames)[f].getArray();
        if (!levels || levels->size() != wavetable::userHarmonics) return false;
        for (int h = 0; h < wavetable::userHarmonics; ++h) {
            const auto& entry = (*levels)[h];
            if (!entry.isDouble() && !entry.isInt()) return false;
            const auto level = static_cast<double>(entry);
            if (!std::isfinite(level) || level < 0.0 || level > 1.0) return false;
            harmonics[static_cast<std::size_t>(f * wavetable::userHarmonics + h)] = static_cast<float>(level);
        }
    }
    if (patch.waveform != Waveform::wavetable) return true;   // another waveform has no use for a table
    patch.wtUser = wavetable::userTables().add(harmonics, frames->size());
    return true;
}

struct Preset {
    juce::String name;
    int base{};
    Patch patch{presets[0]};
    juce::String tags{};   // INST-08: the user's own search words, saved with the patch
};
inline constexpr int maxNameLength = 64, maxTagsLength = 128;

inline bool valid(const Preset& preset) noexcept {
    if (preset.name.isEmpty() || preset.name.length() > maxNameLength || preset.tags.length() > maxTagsLength || preset.base < 0 || preset.base >= presetCount || !validLevels(preset.patch) || !validOperators(preset.patch) || !validInts(preset.patch)) return false;
    if (preset.patch.wtUser != 0 && wavetable::userTables().get(preset.patch.wtUser) == nullptr) return false;
    for (const auto& control : controls) {
        const auto value = preset.patch.*control.field;
        if (!std::isfinite(value) || value < control.min || value > control.max) return false;
    }
    return true;
}

inline constexpr int maxPresets = 256;
inline std::optional<std::vector<Preset>> load(const juce::File& file) {
    if (!file.existsAsFile()) return std::vector<Preset>{};
    if (file.getSize() > 8 * 1024 * 1024) return std::nullopt;
    const auto data = juce::JSON::parse(file);
    const auto* entries = data.getArray();
    if (!entries || entries->size() > maxPresets) return std::nullopt;
    std::vector<Preset> result;
    for (const auto& entry : *entries) {
        if (!entry.isObject()) return std::nullopt;
        const auto base = entry.getProperty("base", {});
        const auto name = entry.getProperty("name", {});
        if (!base.isInt() || !name.isString()) return std::nullopt;
        const int index = static_cast<int>(base);
        if (index < 0 || index >= presetCount) return std::nullopt;
        Preset preset{name.toString(), index, presets[static_cast<std::size_t>(index)]};
        if (const auto tags = entry.getProperty("tags", {}); tags.isString()) preset.tags = tags.toString().substring(0, maxTagsLength);
        for (std::size_t i = 0; i < controls.size(); ++i) {
            const auto& control = controls[i];
            if (i >= requiredControlCount && !entry.hasProperty(control.key)) continue;
            const auto value = entry.getProperty(control.key, {});
            if (!value.isDouble() && !value.isInt()) return std::nullopt;
            preset.patch.*control.field = static_cast<double>(value);
        }
        if (!readLevels(entry, preset.patch) || !readOperators(entry, preset.patch) || !readInts(entry, preset.patch) || !readTable(entry, preset.patch) || !valid(preset)) return std::nullopt;
        result.push_back(std::move(preset));
    }
    return result;
}

inline bool save(const juce::File& file, const std::vector<Preset>& entries) {
    if (entries.size() > maxPresets || !file.getParentDirectory().createDirectory().wasOk()) return false;
    juce::Array<juce::var> data;
    for (const auto& preset : entries) {
        if (!valid(preset)) return false;
        juce::var value(new juce::DynamicObject());
        auto* object = value.getDynamicObject();
        object->setProperty("name", preset.name);
        if (preset.tags.isNotEmpty()) object->setProperty("tags", preset.tags);
        object->setProperty("base", preset.base);
        for (const auto& control : controls) if (written(control.key, preset.patch)) object->setProperty(control.key, preset.patch.*control.field);
        writeLevels(*object, preset.patch);
        writeOperators(*object, preset.patch);
        writeInts(*object, preset.patch);
        writeTable(*object, preset.patch);
        data.add(value);
    }
    juce::TemporaryFile temp(file);
    return temp.getFile().replaceWithText(juce::JSON::toString(juce::var(data)))
        && temp.overwriteTargetFileWithTemporary();
}

// Project / command JSON for a live custom patch (format 119). Writes `base` and every editable control.
inline juce::var toVar(int base, const Patch& patch) {
    juce::var value(new juce::DynamicObject());
    auto* object = value.getDynamicObject();
    object->setProperty("base", base);
    for (const auto& control : controls) if (written(control.key, patch)) object->setProperty(control.key, patch.*control.field);
    writeLevels(*object, patch);
    writeOperators(*object, patch);
    writeInts(*object, patch);
    writeTable(*object, patch);
    return value;
}

// Reads `base` plus editable controls. Missing optional controls inherit the factory base. Returns nullopt on bad input.
inline std::optional<Preset> fromVar(const juce::var& value) {
    if (!value.isObject()) return std::nullopt;
    const auto base = value.getProperty("base", {});
    if (!base.isInt()) return std::nullopt;
    const int index = static_cast<int>(base);
    if (index < 0 || index >= presetCount) return std::nullopt;
    Preset preset{{}, index, presets[static_cast<std::size_t>(index)]};
    for (std::size_t i = 0; i < controls.size(); ++i) {
        const auto& control = controls[i];
        if (i >= requiredControlCount && !value.hasProperty(control.key)) continue;
        const auto field = value.getProperty(control.key, {});
        if (!field.isDouble() && !field.isInt()) return std::nullopt;
        preset.patch.*control.field = static_cast<double>(field);
    }
    if (!readLevels(value, preset.patch) || !readOperators(value, preset.patch) || !readInts(value, preset.patch) || !readTable(value, preset.patch) || !validLive(preset.base, preset.patch)) return std::nullopt;
    return preset;
}

// Message thread publishes; audio thread reads the latest patch without locks or allocation.
struct LivePatchSlot {
    void clear() noexcept { active.store(false, std::memory_order_release); }
    void publish(Patch patch) noexcept {
        buffers[back] = patch;
        back = middle.exchange(back | dirty, std::memory_order_acq_rel) & indexMask;
        active.store(true, std::memory_order_release);
    }
    // Refresh the front slot when a newer publish is waiting, then return whether a custom patch is live.
    bool consume(Patch& out) noexcept {
        if ((middle.load(std::memory_order_acquire) & dirty) != 0)
            front = middle.exchange(front, std::memory_order_acq_rel) & indexMask;
        if (!active.load(std::memory_order_acquire)) return false;
        out = buffers[front];
        return true;
    }
private:
    static constexpr unsigned dirty = 4, indexMask = 3;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<Patch, 3> buffers{};
    std::atomic<unsigned> middle{1};
    unsigned front{}, back{2};
    std::atomic<bool> active{false};
};
} // namespace alien::user_synth
