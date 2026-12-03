#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Time warp in the Piano Roll: its panel, one owner edit and Undo step, and a refusal that keeps the clip.
static void timeWarpEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 0, 4), second = initial.add(64, 4, 4), third = initial.add(67, 8, 8);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "warp-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Time warp editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "time warp button exists"); b->triggerClick(); pump(30); };
    const std::array<std::uint32_t, 3> ids{first, second, third};
    roll.setSelection(ids);
    tools->setSelectedId(19, juce::sendNotificationSync); click(open);
    auto* amount = dynamic_cast<juce::Slider*>(child("Time warp amount percent"));
    require(amount != nullptr && amount->isVisible() && amount->getValue() == 50 && amount->getMinimum() == -100
            && amount->getMaximum() == 100 && apply->isEnabled(), "the time warp panel opens at 50% within -100..100");
    require(roll.getLocalBounds().contains(amount->getBounds()) && !amount->getBounds().intersects(apply->getBounds()), "the amount control fits beside Apply");
    click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1, "Apply is one edit and closes the panel");
    const auto& edited = roll.getPattern();
    require(edited.find(first)->startStep == 0 && edited.find(first)->lengthSteps == 1 && edited.find(second)->startStep == 1
            && edited.find(third)->startStep == 4 && edited.find(third)->lengthSteps == 12, "the notes bunch at the start and spread out; the last end stays");
    require(samePianoRollPattern(edited, *c.document().clip(0, 0).pattern), "the owner receives the warped notes");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo restores every note");
    c.redo(); require(roll.getPattern().find(second)->startStep == 1, "one Redo applies it again");
    const auto before = roll.getPattern();
    click(open); amount->setValue(0, juce::sendNotificationSync); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(before, roll.getPattern()) && commits == 1,
            "amount zero changes nothing and the panel stays open");
    std::cout << "PASS: time warp editor" << std::endl;
}
