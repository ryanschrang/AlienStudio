#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Shape melody in the Piano Roll: its panel, one owner edit and Undo step, and refusals that keep the clip.
static void shapeMelodyEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial; initial.add(42, 1, 2, .4f);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "shape-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Shape melody editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "shape melody button exists"); b->triggerClick(); pump(30); };
    tools->setSelectedId(17, juce::sendNotificationSync); click(open);
    require(apply->isEnabled(), "Apply works without a selection");
    auto* steps = dynamic_cast<juce::Slider*>(child("Shape melody steps"));
    auto* every = dynamic_cast<juce::Slider*>(child("Shape melody cells per note"));
    auto* lowest = dynamic_cast<juce::Slider*>(child("Shape melody lowest MIDI pitch"));
    auto* contour = dynamic_cast<juce::ComboBox*>(child("Shape melody contour"));
    auto* pitches = dynamic_cast<juce::ComboBox*>(child("Seed melody pitches"));
    require(steps && every && lowest && contour && pitches && contour->getSelectedId() == 3 && pitches->getSelectedId() == 1,
            "the panel opens on Arch with Any pitch");
    for (auto* control : std::array<juce::Component*, 5>{steps, every, lowest, contour, pitches})
        require(control->isVisible() && roll.getLocalBounds().contains(control->getBounds())
                && !control->getBounds().intersects(apply->getBounds()), "shape melody controls fit beside Apply");
    require(!contour->getBounds().intersects(pitches->getBounds()), "the contour and pitch choices do not overlap");
    steps->setValue(8, juce::sendNotificationSync); every->setValue(2, juce::sendNotificationSync);
    lowest->setValue(60, juce::sendNotificationSync); contour->setSelectedId(1, juce::sendNotificationSync);
    roll.setInsertionStep(4); click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1 && roll.getPattern().notes.size() == 5, "Apply writes four notes as one edit");
    PianoRollPattern expected = initial;
    require(insertShapeMelody(expected, 4, {8, 2, 60, ShapeContour::rise}).changed() && samePianoRollPattern(expected, roll.getPattern()),
            "the editor's melody is the generator's");
    require(samePianoRollPattern(roll.getPattern(), *c.document().clip(0, 0).pattern), "the owner receives the melody");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo removes the whole melody");
    c.redo(); require(roll.getPattern().notes.size() == 5, "one Redo brings it back");
    const auto before = roll.getPattern();
    click(open); roll.setInsertionStep(60); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(before, roll.getPattern()) && commits == 1,
            "a melody past the loop is refused and the panel stays open");
    tools->setSelectedId(13, juce::sendNotificationSync);
    require(!contour->isVisible() && pitches->isVisible(), "switching to Seed melody hides the contour and keeps the pitch choice");
    std::cout << "PASS: shape melody editor" << std::endl;
}
