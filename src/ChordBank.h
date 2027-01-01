#pragma once
// REQ-44: a chord bank is seven chords of the person's own for the chord pads, kept as a small file on this computer so
// it can be used in another project or given to someone. A file remembers the key it was saved in; the pads show it
// moved into the key chosen for them. Nothing here is saved in a project.
#include "LiveChords.h"
#include "ProgressionLibrary.h"
#include <juce_core/juce_core.h>
#include <array>
#include <optional>

namespace alien::music {

inline constexpr const char* chordBankSuffix = ".alienbank";
inline constexpr int bankPads = 7;

struct ChordBank {
    std::array<FixedChord, bankPads> chords{};
    int tonic{-1};   // progressionTonic of the key the roots are written in; -1 for none
    bool operator==(const ChordBank&) const = default;
};

// The bank with its roots moved into the key of `scale`.
inline ChordBank bankInKey(ChordBank bank, const ProjectMusicalScale& scale) noexcept {
    const int now = progressionTonic(scale);
    if (bank.tonic < 0 || now < 0) return bank;
    for (auto& c : bank.chords) c.root = (c.root + now - bank.tonic + 12) % 12;
    bank.tonic = now;
    return bank;
}

// The seven chords of the key, as a bank to start changing.
inline ChordBank bankOfKey(const ProjectMusicalScale& scale, bool sevenths) noexcept {
    ChordBank bank;
    bank.tonic = progressionTonic(chordScale(scale));
    for (int i = 0; i < bankPads; ++i) {
        const int root = padNote(scale, i) % 12;
        bank.chords[static_cast<std::size_t>(i)] = {root, diatonicChordType(scale, root, sevenths)};
    }
    return bank;
}

inline juce::File defaultChordBankFolder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio").getChildFile("ChordBanks");
}

// Writes the bank into `folder` under a name made of its chords. An existing file is never overwritten.
inline juce::File saveChordBank(const juce::File& folder, const ChordBank& bank) {
    if (!folder.createDirectory()) return {};
    juce::StringArray names;
    juce::Array<juce::var> list;
    for (const auto& c : bank.chords) {
        if (names.size() < 6) names.add(juce::String(chordSymbol(c.root, c.quality)));
        auto* item = new juce::DynamicObject();
        item->setProperty("root", c.root);
        item->setProperty("quality", static_cast<int>(c.quality));
        list.add(juce::var(item));
    }
    auto* top = new juce::DynamicObject();
    top->setProperty("format", "alien-chord-bank");
    top->setProperty("version", 1);
    top->setProperty("tonic", bank.tonic);
    top->setProperty("chords", list);
    const auto name = juce::File::createLegalFileName(names.joinIntoString(" - "));
    const auto file = folder.getNonexistentChildFile(name, chordBankSuffix);
    return file.replaceWithText(juce::JSON::toString(juce::var(top))) ? file : juce::File();
}

// Nothing for a file that is not a sound chord bank.
inline std::optional<ChordBank> loadChordBank(const juce::File& file) {
    if (!file.existsAsFile() || file.getSize() > 64 * 1024) return std::nullopt;
    const auto top = juce::JSON::parse(file.loadFileAsString());
    const auto* list = top["chords"].getArray();
    if (top["format"].toString() != "alien-chord-bank" || static_cast<int>(top["version"]) != 1 || list == nullptr
        || list->size() != bankPads) return std::nullopt;
    ChordBank bank;
    const int saved = top.hasProperty("tonic") ? static_cast<int>(top["tonic"]) : -1;
    bank.tonic = saved >= 0 && saved < 12 ? saved : -1;
    for (int i = 0; i < bankPads; ++i) {
        const auto& item = (*list)[i];
        if (!item.isObject() || !item["root"].isInt() || !item["quality"].isInt()) return std::nullopt;
        const int root = item["root"], quality = item["quality"];
        if (!timeline::validChordRoot(root) || !timeline::validChordQuality(static_cast<ChordType>(quality))) return std::nullopt;
        bank.chords[static_cast<std::size_t>(i)] = {root, static_cast<ChordType>(quality)};
    }
    return bank;
}

inline juce::Array<juce::File> savedChordBanks(const juce::File& folder) {
    if (!folder.isDirectory()) return {};
    auto files = folder.findChildFiles(juce::File::findFiles, false, juce::String("*") + chordBankSuffix);
    files.sort();
    return files;
}
}
