#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Flam in the Piano Roll: its panel, one owner edit and Undo step, and a refusal that keeps the clip.
static void flamEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 4, 1, 1.0f), second = initial.add(64, 8, 1, 1.0f);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "flam-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Flam editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "flam button exists"); b->triggerClick(); pump(30); };
    roll.setSelection(std::array<std::uint32_t, 2>{first, second});
    tools->setSelectedId(15, juce::sendNotificationSync); click(open);
    auto* before = dynamic_cast<juce::Slider*>(child("Flam before ticks"));
    auto* velocity = dynamic_cast<juce::Slider*>(child("Flam velocity percent"));
    auto* pitch = dynamic_cast<juce::Slider*>(child("Flam pitch semitones"));
    require(before && velocity && pitch && before->getValue() == 30 && velocity->getValue() == 60 && pitch->getValue() == 0,
            "the flam panel opens on 30 ticks, 60% and the same pitch");
    for (auto* control : std::array<juce::Component*, 3>{before, velocity, pitch})
        require(control->isVisible() && roll.getLocalBounds().contains(control->getBounds())
                && !control->getBounds().intersects(apply->getBounds()), "flam controls fit beside Apply");
    before->setValue(60, juce::sendNotificationSync); pitch->setValue(-1, juce::sendNotificationSync); click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1 && roll.getPattern().notes.size() == 4, "Apply adds two grace notes as one edit");
    PianoRollPattern expected = initial;
    PianoRollSelection both; both.add(first); both.add(second);
    require(processFlam(expected, both, {0.25, 0.6, -1}).changed() && samePianoRollPattern(expected, roll.getPattern()),
            "the editor's grace notes are the processing function's");
    require(samePianoRollPattern(roll.getPattern(), *c.document().clip(0, 0).pattern), "the owner receives the grace notes");
    require(roll.getSelectedIds().size() == 2, "the original notes stay selected");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo removes every grace note");
    c.redo(); require(roll.getPattern().notes.size() == 4, "one Redo brings them back");
    PianoRollPattern atStart; const auto zero = atStart.add(60, 0, 1);
    alien::test::setNotes(c, 0, 0, atStart, "Start note"); roll.setPattern(atStart);
    roll.setSelection(std::array<std::uint32_t, 1>{zero});
    const int before_commits = commits;
    click(open); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(atStart, roll.getPattern()) && commits == before_commits,
            "a note at the clip start gets no grace note and the panel stays open");
    std::cout << "PASS: flam editor" << std::endl;
}
