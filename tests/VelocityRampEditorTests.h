#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Velocity ramp in the Piano Roll: its panel, one owner edit and Undo step, and a refusal that keeps the clip.
static void velocityRampEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 0, 4), second = initial.add(64, 4, 4), third = initial.add(67, 8, 8);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "ramp-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Velocity ramp editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "velocity ramp button exists"); b->triggerClick(); pump(30); };
    const std::array<std::uint32_t, 3> ids{first, second, third};
    const auto level = [](const PianoRollPattern& p, std::uint32_t id) { return static_cast<int>(std::lround(p.find(id)->velocity * 127.0f)); };
    roll.setSelection(ids);
    tools->setSelectedId(20, juce::sendNotificationSync); click(open);
    auto* from = dynamic_cast<juce::Slider*>(child("Velocity ramp from"));
    auto* to = dynamic_cast<juce::Slider*>(child("Velocity ramp to"));
    require(from != nullptr && to != nullptr && from->isVisible() && to->isVisible() && from->getValue() == 40 && to->getValue() == 120
            && from->getMinimum() == 1 && to->getMaximum() == 127 && apply->isEnabled(), "the ramp panel opens at 40 to 120 within 1..127");
    require(roll.getLocalBounds().contains(to->getBounds()) && !to->getBounds().intersects(apply->getBounds())
            && !from->getBounds().intersects(to->getBounds()), "the From and To controls fit beside Apply");
    click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1, "Apply is one edit and closes the panel");
    const auto& edited = roll.getPattern();
    require(level(edited, first) == 40 && level(edited, second) == 80 && level(edited, third) == 120
            && edited.find(second)->startStep == 4, "velocities rise from 40 to 120 and timing is kept");
    require(samePianoRollPattern(edited, *c.document().clip(0, 0).pattern), "the owner receives the new velocities");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo restores every velocity");
    c.redo(); require(level(roll.getPattern(), second) == 80, "one Redo applies it again");
    const auto before = roll.getPattern();
    const std::array<std::uint32_t, 1> lone{second};
    roll.setSelection(lone); click(open); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(before, roll.getPattern()) && commits == 1,
            "one note alone changes nothing and the panel stays open");
    std::cout << "PASS: velocity ramp editor" << std::endl;
}
