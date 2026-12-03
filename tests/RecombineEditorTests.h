#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Recombine in the Piano Roll: its panel, one owner edit and Undo step, and a refusal that keeps the clip.
static void recombineEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto a = initial.add(60, 0, 1), b = initial.add(62, 4, 1), d = initial.add(65, 8, 1);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "recombine-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Recombine editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* button) { require(button != nullptr, "recombine button exists"); button->triggerClick(); pump(30); };
    roll.setSelection(std::array<std::uint32_t, 3>{a, b, d});
    tools->setSelectedId(16, juce::sendNotificationSync); click(open);
    auto* mode = dynamic_cast<juce::ComboBox*>(child("Recombine mode"));
    auto* rotate = dynamic_cast<juce::Slider*>(child("Recombine rotate notes"));
    auto* seed = dynamic_cast<juce::Slider*>(child("Recombine random seed"));
    require(mode && rotate && seed && mode->getSelectedId() == 1 && seed->isVisible() && !rotate->isVisible(),
            "the panel opens on Shuffle pitches with the seed shown");
    for (auto* control : std::array<juce::Component*, 2>{mode, seed})
        require(control->isVisible() && roll.getLocalBounds().contains(control->getBounds())
                && !control->getBounds().intersects(apply->getBounds()), "recombine controls fit beside Apply");
    mode->setSelectedId(2, juce::sendNotificationSync);
    require(rotate->isVisible() && !seed->isVisible(), "Rotate shows its count instead of the seed");
    rotate->setValue(1, juce::sendNotificationSync); click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1, "Apply is one edit and closes the panel");
    const auto& edited = roll.getPattern();
    require(edited.find(a)->pitch == 65 && edited.find(b)->pitch == 60 && edited.find(d)->pitch == 62
            && edited.find(b)->startStep == 4, "rotating moves each pitch to the next note and keeps timing");
    require(samePianoRollPattern(edited, *c.document().clip(0, 0).pattern), "the owner receives the recombined notes");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo restores every pitch");
    c.redo(); require(roll.getPattern().find(a)->pitch == 65, "one Redo applies it again");
    const auto before = roll.getPattern();
    roll.setSelection(std::array<std::uint32_t, 1>{a});
    click(open); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(before, roll.getPattern()) && commits == 1,
            "a single selected note has nothing to trade, so nothing changes and the panel stays open");
    std::cout << "PASS: recombine editor" << std::endl;
}
