#pragma once
#include "PianoRollEditor.h"

// INTEL-01 "Suggest a pattern" in the Piano Roll: the menu lists what fits the clip, choosing one opens that tool with
// its settings, and nothing is written until Apply.
static void patternSuggestEditorTests() {
    using namespace alien;
    PianoRollEditor roll; roll.setSize(960, 500);
    roll.setPattern({});
    roll.songChordAtCursor = [](std::int64_t, std::int64_t) -> std::optional<timeline::SongChord> {
        return timeline::SongChord{1, 0, 16 * PianoRollPattern::ticksPerStep, 0, ChordType::major};
    };
    roll.setSongChordAvailable(true);
    int changes = 0; roll.onChange = [&] { ++changes; };
    juce::PopupMenu menu; std::function<void(int)> done;
    roll.suggestMenuLauncher = [&](juce::PopupMenu m, std::function<void(int)> chosen) { menu = std::move(m); done = std::move(chosen); };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "pattern suggestion control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    const auto pick = [&](const juce::String& prefix) {
        done = {};
        tools->setSelectedId(25, juce::sendNotificationSync);
        auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
        if (!done) { open->triggerClick(); pump(30); }
        require(static_cast<bool>(done), "choosing Suggest a pattern opens the list");
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (it.getItem().text.startsWith(prefix)) { done(it.getItem().itemID); return; }
        require(false, "the expected suggestion is listed");
    };
    pick("Bass line: root and fifth");
    auto* style = dynamic_cast<juce::ComboBox*>(child("Bass line style"));
    require(roll.isProcessingPanelOpen() && tools->getSelectedId() == 24 && style->getSelectedId() == 2, "the bass tool opens on that style");
    require(changes == 0 && roll.getPattern().notes.size() == 0, "nothing is written before Apply");
    pick("Play the Song chords");
    require(tools->getSelectedId() == 11, "the chord suggestion opens the progression tool");
    pick("Euclidean rhythm: 5 over 16");
    auto* hits = dynamic_cast<juce::Slider*>(child("Euclidean hits"));
    require(tools->getSelectedId() == 12 && juce::roundToInt(hits->getValue()) == 5, "a rhythm opens with its hits");
    require(changes == 0, "choosing only sets up tools");
    std::cout << "PASS: pattern suggestions in the editor" << std::endl;
}
