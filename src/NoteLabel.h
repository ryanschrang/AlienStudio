#pragma once
#include "StudioTheme.h"
#include <optional>

// The name written on a MIDI note block, and the colour under it.
namespace alien {

struct NoteLabel {
    juce::String text;
    juce::Rectangle<float> area;
    float fontHeight = 10.0f;
    bool inside = true;   // on the block; otherwise just to its right
    juce::Justification justification { juce::Justification::centred };
};

// Where a block's name goes: on it (smaller if need be), else beside it, else without the octave on it or beside it.
// freeRight is where the next block of the row starts, or the view ends. Nothing when even a letter has no room.
inline std::optional<NoteLabel> layoutNoteLabel(juce::Rectangle<float> block, float freeRight, const juce::String& name) {
    const float largest = juce::jlimit(6.5f, 10.0f, block.getHeight() + 3.0f);
    const float smallest = juce::jmin(7.0f, largest);
    const auto width = [](const juce::String& text, float height) {
        return juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions(height)), text);
    };
    const auto tall = [&](float height) { return block.withSizeKeepingCentre(block.getWidth(), juce::jmax(block.getHeight(), height + 2.0f)); };
    const auto onBlock = [&](const juce::String& text, float height) -> std::optional<NoteLabel> {
        const float needed = width(text, height);
        if (needed + 8.0f <= block.getWidth())
            return NoteLabel{text, tall(height).reduced(4.0f, 0.0f), height, true, juce::Justification::centredLeft};
        if (needed + 0.5f <= block.getWidth()) return NoteLabel{text, tall(height), height, true, juce::Justification::centred};
        return std::nullopt;
    };
    const auto beside = [&](const juce::String& text, float height) -> std::optional<NoteLabel> {
        const float needed = width(text, height) + 1.0f;
        if (block.getRight() + 2.0f + needed > freeRight) return std::nullopt;
        return NoteLabel{text, tall(height).withX(block.getRight() + 2.0f).withWidth(needed), height, false, juce::Justification::centredLeft};
    };
    for (float height = largest; height >= smallest; height -= 1.0f)
        if (auto label = onBlock(name, height)) return label;
    if (auto label = beside(name, juce::jmin(9.0f, largest))) return label;
    const auto letter = name.trimCharactersAtEnd("-0123456789");
    if (auto label = onBlock(letter, smallest)) return label;
    return beside(letter, smallest);
}

// Text that reads on a block of this colour.
inline juce::Colour noteInk(juce::Colour block) {
    return block.getPerceivedBrightness() > 0.5f ? juce::Colour(0xff0b0d10) : juce::Colour(0xffffffff);
}

inline void drawNoteLabel(juce::Graphics& g, const NoteLabel& label, juce::Colour ink) {
    g.setColour(ink);
    g.setFont(juce::FontOptions(label.fontHeight));
    g.drawText(label.text, label.area, label.justification, false);
}

}
