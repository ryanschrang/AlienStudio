#pragma once
#include "PianoRollEditor.h"

// MIDI-06 in the Piano Roll: Double offers Scale steps once a project scale is defined; Pitch mirror follows the scale the Piano Roll follows.
static void inKeyEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 0, 4), second = initial.add(64, 4, 4), third = initial.add(67, 8, 4);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "key-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "In-key editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "in-key button exists"); b->triggerClick(); pump(30); };
    const std::array<std::uint32_t, 3> ids{first, second, third};
    roll.setSelection(ids);
    tools->setSelectedId(22, juce::sendNotificationSync); click(open);
    auto* steps = dynamic_cast<juce::Button*>(child("Double follow project scale"));
    auto* interval = dynamic_cast<juce::Slider*>(child("Double interval semitones"));
    require(steps != nullptr && interval != nullptr && steps->isVisible() && !steps->isEnabled(), "Scale steps is not offered without a project scale");
    roll.setProjectScaleContext({true, 0, ScaleType::major}, c.document().identityScope);
    click(open);
    require(steps->isEnabled() && roll.getLocalBounds().contains(steps->getBounds()) && !steps->getBounds().intersects(apply->getBounds()),
            "Scale steps is offered once a project scale is defined, beside Apply");
    steps->setToggleState(true, juce::dontSendNotification); interval->setValue(2, juce::sendNotificationSync); click(apply);
    require(!roll.isProcessingPanelOpen() && commits == 1 && roll.getPattern().notes.size() == 6, "Apply adds the in-key thirds as one edit");
    PianoRollPattern expected = initial; PianoRollSelection three; for (const auto id : ids) three.add(id);
    processDouble(expected, three, {2, 0.8}, {true, 0, ScaleType::major});
    require(samePianoRollPattern(expected, roll.getPattern()), "the editor's thirds are the function's: E, G and B");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo removes the thirds");
    // Pitch mirror counts scale steps while the Piano Roll follows the project scale, and semitones otherwise.
    auto* follow = dynamic_cast<juce::Button*>(child("Follow project scale"));
    follow->setToggleState(true, juce::dontSendNotification); follow->onClick();
    roll.setSelection(ids); tools->setSelectedId(21, juce::sendNotificationSync); click(open);
    require(roll.getPattern().find(first)->pitch == 67 && roll.getPattern().find(second)->pitch == 64 && roll.getPattern().find(third)->pitch == 60,
            "following C major, C E G mirrors to G E C");
    c.undo();
    follow->setToggleState(false, juce::dontSendNotification); follow->onClick();
    roll.setSelection(ids); tools->setSelectedId(21, juce::sendNotificationSync); click(open);
    require(roll.getPattern().find(second)->pitch == 63, "not following, the E mirrors to an E flat by semitones");
    std::cout << "PASS: in-key double and mirror editor" << std::endl;
}
