#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Stretch in the Piano Roll: its panel, one owner edit and Undo step, and a refusal that keeps the clip.
static void stretchEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 0, 4), second = initial.add(64, 4, 4), third = initial.add(67, 8, 10);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "stretch-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Stretch editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "stretch button exists"); b->triggerClick(); pump(30); };
    const std::array<std::uint32_t, 3> ids{first, second, third};
    roll.setSelection(ids);
    tools->setSelectedId(23, juce::sendNotificationSync); click(open);
    auto* amount = dynamic_cast<juce::Slider*>(child("Stretch amount percent"));
    require(amount != nullptr && amount->isVisible() && amount->getValue() == 200 && amount->getMinimum() == 25
            && amount->getMaximum() == 400 && apply->isEnabled(), "the Stretch panel opens at 200% within 25..400");
    require(roll.getLocalBounds().contains(amount->getBounds()) && !amount->getBounds().intersects(apply->getBounds()), "the amount control fits beside Apply");
    // At 400% the last note would end at 72 steps, past the 64-step clip: nothing changes and the panel stays open.
    amount->setValue(400, juce::sendNotificationSync); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(roll.getPattern(), initial) && changes == 0 && commits == 0,
            "a stretch past the clip end changes nothing and keeps the panel open");
    amount->setValue(50, juce::sendNotificationSync); click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1, "Apply is one edit and closes the panel");
    const auto& edited = roll.getPattern();
    require(edited.find(first)->startStep == 0 && edited.find(first)->lengthSteps == 2 && edited.find(second)->startStep == 2
            && edited.find(third)->startStep == 4 && edited.find(third)->lengthSteps == 5, "50% plays the notes at double time");
    require(samePianoRollPattern(edited, *c.document().clip(0, 0).pattern), "the owner receives the stretched notes");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo restores every note");
    c.redo(); require(roll.getPattern().find(second)->startStep == 2, "one Redo applies it again");
    std::cout << "PASS: stretch editor" << std::endl;
}
