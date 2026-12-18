#pragma once
// PARITY-29 groove files: a groove from the Groove Pool saved to, and loaded from, a small versioned JSON file (.agr).
//
// {"format":"alien-groove","version":1,"name":"...","cells":[{"timing":0,"velocity":0.0}, ... 16 cells ...]}
//
// Loading trusts nothing: a file is refused, with a reason, unless it is under the size limit, is the right format and
// version, has a short single-line name and exactly sixteen cells whose timing is a whole number of ticks within half a
// step either way and whose velocity change is a finite number from -1 to 1. Message-thread code only.
#include "PianoRollGroove.h"
#include <juce_core/juce_core.h>
#include <cmath>

namespace alien::groove {

inline constexpr int grooveFileVersion = 1;
inline constexpr int grooveFileMaxBytes = 16 * 1024;
inline constexpr int grooveNameMaxChars = 64;
inline const char* const grooveFileExtension = ".agr";

inline juce::String grooveToText(const juce::String& name, const Template& groove) {
    auto* root = new juce::DynamicObject();
    juce::var result(root);
    root->setProperty("format", "alien-groove");
    root->setProperty("version", grooveFileVersion);
    root->setProperty("name", name.substring(0, grooveNameMaxChars));
    juce::Array<juce::var> cells;
    for (const auto& cell : groove.grid) {
        auto* object = new juce::DynamicObject();
        object->setProperty("timing", cell.timingTicks);
        object->setProperty("velocity", cell.velocityDelta);
        cells.add(juce::var(object));
    }
    root->setProperty("cells", cells);
    return juce::JSON::toString(result);
}

// True and fills `name` and `groove` for a valid file; otherwise false, with `error` saying why (both left untouched).
inline bool grooveFromText(const juce::String& text, juce::String& name, Template& groove, juce::String& error) {
    if (text.getNumBytesAsUTF8() > static_cast<std::size_t>(grooveFileMaxBytes)) { error = "The file is too large to be a groove."; return false; }
    juce::var parsed;
    if (!juce::JSON::parse(text, parsed).wasOk() || parsed.getDynamicObject() == nullptr) { error = "The file is not a groove file."; return false; }
    const auto& root = *parsed.getDynamicObject();
    if (root.getProperty("format").toString() != "alien-groove" || !root.getProperty("format").isString()) { error = "The file is not a groove file."; return false; }
    const auto version = root.getProperty("version");
    if (!(version.isInt() || version.isInt64()) || static_cast<int>(version) != grooveFileVersion) { error = "The groove file's version is not supported."; return false; }
    const auto nameVar = root.getProperty("name");
    const auto loadedName = nameVar.toString().trim();
    if (!nameVar.isString() || loadedName.isEmpty() || loadedName.length() > grooveNameMaxChars || loadedName.containsAnyOf("\r\n\t")) {
        error = "The groove's name is missing, too long, or not on one line."; return false;
    }
    const auto* cells = root.getProperty("cells").getArray();
    if (cells == nullptr || cells->size() != Template::cells) { error = "A groove needs exactly 16 cells."; return false; }
    Template loaded;
    for (int i = 0; i < Template::cells; ++i) {
        const auto* object = (*cells)[i].getDynamicObject();
        if (object == nullptr) { error = "Cell " + juce::String(i + 1) + " is not a cell."; return false; }
        const auto timing = object->getProperty("timing");
        const auto velocity = object->getProperty("velocity");
        const bool timingOk = (timing.isInt() || timing.isInt64())
                              && std::abs(static_cast<juce::int64>(timing)) <= PianoRollPattern::ticksPerStep / 2;
        const bool velocityOk = (velocity.isInt() || velocity.isInt64() || velocity.isDouble())
                                && std::isfinite(static_cast<double>(velocity)) && static_cast<double>(velocity) >= -1.0 && static_cast<double>(velocity) <= 1.0;
        if (!timingOk || !velocityOk) { error = "Cell " + juce::String(i + 1) + " has a timing or velocity outside its range."; return false; }
        loaded.grid[static_cast<std::size_t>(i)] = {static_cast<int>(static_cast<juce::int64>(timing)), static_cast<double>(velocity)};
    }
    name = loadedName; groove = loaded; error.clear();
    return true;
}

inline bool saveGrooveFile(const juce::File& file, const juce::String& name, const Template& groove, juce::String& error) {
    if (file == juce::File{}) { error = "No file was chosen."; return false; }
    if (!file.replaceWithText(grooveToText(name, groove), false, false, "\n")) { error = "The groove could not be written to that file."; return false; }
    error.clear();
    return true;
}

inline bool loadGrooveFile(const juce::File& file, juce::String& name, Template& groove, juce::String& error) {
    if (!file.existsAsFile()) { error = "That file does not exist."; return false; }
    if (file.getSize() > grooveFileMaxBytes) { error = "The file is too large to be a groove."; return false; }
    return grooveFromText(file.loadFileAsString(), name, groove, error);
}

} // namespace alien::groove
