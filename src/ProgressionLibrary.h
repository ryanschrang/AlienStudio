#pragma once
// REQ-44: progressions kept as small files on this computer, so one can be used in another project or given to someone.
// A file remembers the key it was saved in; loading moves the chords to the key asked for.
#include "ChordIdeas.h"
#include "Timeline.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace alien::music {

inline constexpr const char* progressionSuffix = ".alienchords";

inline juce::File defaultProgressionFolder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio").getChildFile("Progressions");
}

// The chord track between two Song ticks as a progression's rows. A progression holds whole bars, each with one chord
// and at most a second taking its later half, and no inversion, voicing or slash bass; `simplified` is set when the
// track had something that could not be kept. `cut` is set when chords past the longest progression were left out.
struct TrackProgression {
    std::vector<IdeaChord> chords;
    bool simplified{}, cut{};
};
inline TrackProgression progressionFromTrack(const std::vector<timeline::SongChord>& track, const timeline::MeterMap& meters,
                                             std::int64_t from, std::int64_t to) {
    TrackProgression out;
    std::vector<timeline::SongChord> chords;
    for (const auto& c : track) if (c.start >= from && c.start < to) chords.push_back(c);
    if (chords.empty()) return out;
    const auto first = meters.barAt(static_cast<double>(chords.front().start)).index;
    const auto last = meters.barAt(static_cast<double>(chords.back().end - 1)).index;
    out.cut = last - first + 1 > maxIdeaBars;
    std::uint32_t lastId = 0;   // the chord the last row holds on its own, so the next bar can extend it
    for (int row = 0; row < maxIdeaBars && first + row <= last; ++row) {
        const auto start = meters.tickOfBar(first + row), end = meters.tickOfBar(first + row + 1);
        std::vector<const timeline::SongChord*> here;
        for (const auto& c : chords) if (c.start < end && c.end > start) here.push_back(&c);
        if (here.empty()) { lastId = 0; continue; }
        const auto& main = *here.front();
        const auto* second = here.size() > 1 ? here[1] : nullptr;
        const auto half = start + (end - start) / 2;
        if (here.size() > 2 || main.start > start || main.shape != ChordShape{}
            || (second != nullptr ? second->start != half || main.end != half || second->end < end || second->shape != ChordShape{}
                                  : main.end < end))
            out.simplified = true;
        if (!out.chords.empty() && lastId == main.id && out.chords.back().bar + out.chords.back().bars == row + 1) ++out.chords.back().bars;
        else out.chords.push_back({row + 1, 1, main.root, main.quality, false, {}});
        if (second != nullptr) {
            out.chords.back().passRoot = second->root;
            out.chords.back().passQuality = second->quality;
        }
        lastId = second != nullptr ? 0 : main.id;
    }
    return out;
}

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
