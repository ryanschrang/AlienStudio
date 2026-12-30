#pragma once
// REQ-44: progressions kept as small files on this computer, so one can be used in another project or given to someone.
// A file remembers the key it was saved in; loading moves the chords to the key asked for.
#include "ChordIdeas.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace alien::music {

inline constexpr const char* progressionSuffix = ".alienchords";

// The major key sharing the scale's notes (A minor counts as C), or -1 when there is no major or minor key.
inline int progressionTonic(const ProjectMusicalScale& scale) noexcept {
    if (!scale.defined || !scale.valid()) return -1;
    if (scale.type == ScaleType::major) return scale.rootPitchClass;
    if (scale.type == ScaleType::naturalMinor) return (scale.rootPitchClass + 3) % 12;
    return -1;
}

// Writes the row into `folder` under a name made of its chords. An existing file is never overwritten.
inline juce::File saveProgression(const juce::File& folder, const std::vector<IdeaChord>& chords, const ProjectMusicalScale& scale) {
    if (chords.empty() || !folder.createDirectory()) return {};
    juce::StringArray names;
    juce::Array<juce::var> list;
    for (const auto& c : chords) {
        if (names.size() < 6) names.add(juce::String(chordSymbol(c.root, c.quality)));
        auto* item = new juce::DynamicObject();
        item->setProperty("bar", c.bar);
        item->setProperty("bars", c.bars);
        item->setProperty("root", c.root);
        item->setProperty("quality", static_cast<int>(c.quality));
        if (c.passRoot >= 0) {   // REQ-43
            item->setProperty("passRoot", c.passRoot);
            item->setProperty("passQuality", static_cast<int>(c.passQuality));
        }
        list.add(juce::var(item));
    }
    auto* top = new juce::DynamicObject();
    top->setProperty("format", "alien-progression");
    top->setProperty("version", 1);
    top->setProperty("tonic", progressionTonic(scale));
    top->setProperty("chords", list);
    const auto name = juce::File::createLegalFileName(names.joinIntoString(" - "));
    const auto file = folder.getNonexistentChildFile(name, progressionSuffix);
    return file.replaceWithText(juce::JSON::toString(juce::var(top))) ? file : juce::File();
}

// The row in `file`, moved into the key of `scale`. Nothing for a file that is not a sound progression.
inline std::optional<std::vector<IdeaChord>> loadProgression(const juce::File& file, const ProjectMusicalScale& scale) {
    if (!file.existsAsFile() || file.getSize() > 64 * 1024) return std::nullopt;
    const auto top = juce::JSON::parse(file.loadFileAsString());
    const auto* list = top["chords"].getArray();
    if (top["format"].toString() != "alien-progression" || static_cast<int>(top["version"]) != 1 || list == nullptr
        || list->isEmpty() || list->size() > maxIdeaBars) return std::nullopt;
    const int saved = top.hasProperty("tonic") ? static_cast<int>(top["tonic"]) : -1, now = progressionTonic(scale);
    const int shift = saved >= 0 && saved < 12 && now >= 0 ? (now - saved + 12) % 12 : 0;
    std::vector<IdeaChord> out;
    int next = 1;   // chords come in order and do not overlap
    for (const auto& item : *list) {
        const int bar = item["bar"], bars = item["bars"], root = item["root"], quality = item["quality"];
        if (!item.isObject() || bar < next || bars < 1 || bar > maxIdeaBars || bars > maxIdeaBars || bar + bars - 1 > maxIdeaBars
            || !timeline::validChordRoot(root) || !timeline::validChordQuality(static_cast<ChordType>(quality))) return std::nullopt;
        next = bar + bars;
        out.push_back({bar, bars, (root + shift) % 12, static_cast<ChordType>(quality), false, {}});
        if (item.hasProperty("passRoot")) {
            const int passRoot = item["passRoot"], passQuality = item["passQuality"];
            if (!timeline::validChordRoot(passRoot) || !timeline::validChordQuality(static_cast<ChordType>(passQuality))) return std::nullopt;
            out.back().passRoot = (passRoot + shift) % 12;
            out.back().passQuality = static_cast<ChordType>(passQuality);
        }
    }
    return out;
}

// The saved progressions, by name.
inline juce::Array<juce::File> savedProgressions(const juce::File& folder) {
    auto files = folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + progressionSuffix);
    files.sort();
    return files;
}
}
