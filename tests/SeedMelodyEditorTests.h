#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Seed melody in the Piano Roll: its panel, one owner edit and Undo step, and refusals that keep the clip.
static void seedMelodyEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial; initial.add(42, 1, 2, .4f);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "seed-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    const auto context = [&] { roll.setProjectScaleContext(c.document().musicalScale, c.document().identityScope); };
    c.onMusicalScaleChanged = context;
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; context(); };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Seed melody editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "seed melody button exists"); b->triggerClick(); pump(30); };
    tools->setSelectedId(13, juce::sendNotificationSync); click(open);
    auto* steps = dynamic_cast<juce::Slider*>(child("Seed melody steps"));
    auto* density = dynamic_cast<juce::Slider*>(child("Seed melody density percent"));
    auto* lowest = dynamic_cast<juce::Slider*>(child("Seed melody lowest MIDI pitch"));
    auto* seed = dynamic_cast<juce::Slider*>(child("Seed melody random seed"));
    auto* pitches = dynamic_cast<juce::ComboBox*>(child("Seed melody pitches"));
    require(steps && density && lowest && seed && pitches && pitches->getSelectedId() == 1, "the seed melody panel opens on Any pitch");
    require(!pitches->isItemEnabled(2) && !pitches->isItemEnabled(3), "without a project scale or Song chords only Any pitch is offered");
    for (auto* control : std::array<juce::Component*, 5>{steps, density, lowest, seed, pitches})
        require(control->isVisible() && control->getWidth() > 40 && roll.getLocalBounds().contains(control->getBounds())
            && !control->getBounds().intersects(apply->getBounds()), "seed melody controls fit without overlapping Apply");
    steps->setValue(8, juce::sendNotificationSync); density->setValue(100, juce::sendNotificationSync);
    lowest->setValue(60, juce::sendNotificationSync); seed->setValue(42, juce::sendNotificationSync);
    roll.setInsertionStep(4); click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1 && roll.getPattern().notes.size() == 9, "Apply writes eight notes as one edit");
    require(samePianoRollPattern(roll.getPattern(), *c.document().clip(0, 0).pattern), "the owner receives the generated notes");
    PianoRollPattern expected = initial;
    require(insertSeedMelody(expected, 4, {8, 100, 60, 42}).changed() && samePianoRollPattern(expected, roll.getPattern()), "the editor's melody is the generator's for that seed");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo removes the whole melody");
    c.redo(); require(roll.getPattern().notes.size() == 9, "one Redo brings it back");
    c.undo();
    const auto before = roll.getPattern();
    click(open); roll.setInsertionStep(60); click(apply);
    require(roll.isProcessingPanelOpen() && samePianoRollPattern(before, roll.getPattern()) && commits == 1, "a melody past the loop is refused and the panel stays open");
    require(alien::command::setProjectScale(c, 2, ScaleType::dorian, c.document().identityScope), "a project scale can be defined with the panel open");
    click(dynamic_cast<juce::Button*>(child("Cancel piano roll processing")));
    click(open);
    require(pitches->isItemEnabled(2), "with a project scale, Project scale is offered");
    pitches->setSelectedId(2, juce::sendNotificationSync); roll.setInsertionStep(0); click(apply);
    const auto classes = seedMelodyScaleClasses(c.document().musicalScale);
    require(commits == 2 && roll.getPattern().notes.size() == 9, "the scale melody is written");
    for (std::size_t i = 1; i < roll.getPattern().notes.size(); ++i)
        require(((classes >> (roll.getPattern().notes[i].pitch % 12)) & 1u) != 0, "every generated pitch is in the project scale");
    std::cout << "PASS: seed melody editor" << std::endl;
}
