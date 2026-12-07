#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Double in the Piano Roll: its panel, one owner edit and Undo step, and a refusal that keeps the clip.
static void doubleEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 0, 4), second = initial.add(64, 4, 4), third = initial.add(67, 8, 8);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "double-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Double editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "double button exists"); b->triggerClick(); pump(30); };
    const std::array<std::uint32_t, 3> ids{first, second, third};
    roll.setSelection(ids);
    tools->setSelectedId(22, juce::sendNotificationSync); click(open);
    auto* interval = dynamic_cast<juce::Slider*>(child("Double interval semitones"));
    auto* level = dynamic_cast<juce::Slider*>(child("Double velocity percent"));
    require(interval != nullptr && level != nullptr && interval->isVisible() && level->isVisible() && interval->getValue() == 12
            && level->getValue() == 80 && interval->getMinimum() == -24 && interval->getMaximum() == 24 && apply->isEnabled(),
            "the Double panel opens at an octave up and 80%");
    require(roll.getLocalBounds().contains(level->getBounds()) && !level->getBounds().intersects(apply->getBounds())
            && !interval->getBounds().intersects(level->getBounds()), "the Double controls fit beside Apply");
    click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1, "Apply is one edit and closes the panel");
    const auto& edited = roll.getPattern();
    require(edited.notes.size() == 6 && roll.getSelectedIds().size() == 3, "three copies are added and the originals stay selected");
    int octaves = 0;
    for (std::size_t i = 0; i < edited.notes.size(); ++i)
        if (edited.notes[i].pitch == 72 || edited.notes[i].pitch == 76 || edited.notes[i].pitch == 79) ++octaves;
    require(octaves == 3, "the copies are an octave up");
    require(samePianoRollPattern(edited, *c.document().clip(0, 0).pattern), "the owner receives the copies");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo removes every copy");
    c.redo(); require(roll.getPattern().notes.size() == 6, "one Redo adds them again");
    const auto before = roll.getPattern();
    roll.setSelection(ids); click(open); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(before, roll.getPattern()) && commits == 1,
            "doubling onto existing copies changes nothing and the panel stays open");
    std::cout << "PASS: double editor" << std::endl;
}
