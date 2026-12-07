#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Connect in the Piano Roll: its panel, one owner edit and Undo step, and a refusal that keeps the clip.
static void connectEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 0, 1), second = initial.add(67, 8, 1);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "connect-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Connect editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "connect button exists"); b->triggerClick(); pump(30); };
    roll.setSelection(std::array<std::uint32_t, 2>{first, second});
    tools->setSelectedId(18, juce::sendNotificationSync); click(open);
    auto* rate = dynamic_cast<juce::Slider*>(child("Connect rate ticks"));
    auto* velocity = dynamic_cast<juce::Slider*>(child("Connect velocity percent"));
    auto* scale = dynamic_cast<juce::Button*>(child("Connect follow project scale"));
    require(rate && velocity && scale && rate->getValue() == 240 && velocity->getValue() == 85, "the panel opens on a sixteenth rate at 85%");
    require(scale->isVisible() && !scale->isEnabled(), "Project scale is not offered without one");
    for (auto* control : std::array<juce::Component*, 3>{rate, velocity, scale})
        require(roll.getLocalBounds().contains(control->getBounds()) && !control->getBounds().intersects(apply->getBounds()), "connect controls fit beside Apply");
    rate->setValue(480, juce::sendNotificationSync); click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1 && roll.getPattern().notes.size() == 5, "Apply adds three passing notes as one edit");
    PianoRollPattern expected = initial;
    PianoRollSelection both; both.add(first); both.add(second);
    require(processConnect(expected, both, {2.0, 0.85}).changed() && samePianoRollPattern(expected, roll.getPattern()), "the editor's notes are the function's");
    require(roll.getSelectedIds().size() == 5, "the passing notes join the selection");
    require(samePianoRollPattern(roll.getPattern(), *c.document().clip(0, 0).pattern), "the owner receives the passing notes");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo removes every passing note");
    c.redo(); require(roll.getPattern().notes.size() == 5, "one Redo brings them back");
    c.undo();
    roll.setSelection(std::array<std::uint32_t, 1>{second});
    click(open); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(initial, roll.getPattern()) && commits == 1,
            "a single note has no gap to fill and the panel stays open");
    std::cout << "PASS: connect editor" << std::endl;
}
