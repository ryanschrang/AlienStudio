#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Legato in the Piano Roll: its panel, one owner edit and Undo step, and a refusal that keeps the clip.
static void legatoEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 0, 1), second = initial.add(64, 4, 1), third = initial.add(67, 8, 1);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "legato-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Legato editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "legato button exists"); b->triggerClick(); pump(30); };
    const std::array<std::uint32_t, 3> ids{first, second, third};
    roll.setSelection(ids);
    tools->setSelectedId(14, juce::sendNotificationSync); click(open);
    auto* gap = dynamic_cast<juce::Slider*>(child("Legato gap ticks"));
    require(gap != nullptr && gap->isVisible() && gap->getValue() == 0 && apply->isEnabled(), "the legato panel opens with no gap");
    require(roll.getLocalBounds().contains(gap->getBounds()) && !gap->getBounds().intersects(apply->getBounds()), "the gap control fits beside Apply");
    gap->setValue(60, juce::sendNotificationSync); click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1, "Apply is one edit and closes the panel");
    const auto& edited = roll.getPattern();
    require(edited.find(first)->lengthSteps == 3.75 && edited.find(second)->lengthSteps == 3.75 && edited.find(third)->lengthSteps == 1,
            "notes run on to the next start less a 60-tick gap; the last keeps its length");
    require(samePianoRollPattern(edited, *c.document().clip(0, 0).pattern), "the owner receives the legato notes");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo restores every length");
    c.redo(); require(roll.getPattern().find(first)->lengthSteps == 3.75, "one Redo applies it again");
    const auto before = roll.getPattern();
    roll.setSelection(std::array<std::uint32_t, 1>{third});
    click(open); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(before, roll.getPattern()) && commits == 1,
            "a single selected note has nothing to run on to, so nothing changes and the panel stays open");
    std::cout << "PASS: legato editor" << std::endl;
}
