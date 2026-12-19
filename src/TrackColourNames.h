#pragma once
#include <juce_core/juce_core.h>

// REQ-12: a track colour chosen from the words in the track's name.
namespace alien::colour_names {

// The colour (0 to 7, as ui::trackColour numbers them) for a name, or -1 when no word in it is known.
// Whole words only, so "Bassoon" is not a bass. The first row of the table with a match wins: "Bass drum" is a drum.
inline int colourFor(const juce::String& name) {
    struct Row { const char* words; int colour; };
    static constexpr Row table[] = {
        {"kick kicks kik", 6},
        {"snare snares clap claps", 2},
        {"hat hats hihat hihats cymbal cymbals", 2},
        {"drum drums perc percussion beat beats", 6},
        {"bass sub", 4},
        {"vocal vocals vox voice choir", 3},
        {"guitar guitars gtr", 5},
        {"keys keyboard piano organ", 0},
        {"synth synths lead arp", 1},
        {"pad pads strings", 1},
        {"fx sfx effect effects riser", 7},
    };
    // Words are runs of letters, so "Kick2" and "Hi-hat" are read as "kick" and "hi", "hat".
    juce::String letters;
    const auto lower = name.toLowerCase();
    for (auto p = lower.getCharPointer(); !p.isEmpty();) {
        const auto c = p.getAndAdvance();
        letters += juce::CharacterFunctions::isLetter(c) ? juce::String::charToString(c) : juce::String(" ");
    }
    const auto words = juce::StringArray::fromTokens(letters, " ", {});
    for (const auto& row : table)
        for (const auto& word : words)
            if (word.isNotEmpty() && juce::StringArray::fromTokens(row.words, " ", {}).contains(word))
                return row.colour;
    return -1;
}

// "Colour a track when renaming it" is on while this file exists. No file given (tests): nothing is kept.
inline bool loadColourOnRename(const juce::File& file) { return file != juce::File() && file.existsAsFile(); }
inline void saveColourOnRename(const juce::File& file, bool on) {
    if (file == juce::File()) return;
    if (on) { file.getParentDirectory().createDirectory(); file.create(); }
    else file.deleteFile();
}

} // namespace alien::colour_names
