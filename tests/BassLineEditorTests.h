#pragma once
#include "PianoRollEditor.h"

// INTEL-01 Bass line in the Piano Roll: its panel, one owner edit and Undo step, and the refusal with no Song chords.
static void bassLineEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial; initial.add(42, 1, 2, .4f);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "bass-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Bass line editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::Button*>(child("Apply piano roll processing"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "bass line button exists"); b->triggerClick(); pump(30); };
    tools->setSelectedId(24, juce::sendNotificationSync); click(open);
    auto* steps = dynamic_cast<juce::Slider*>(child("Bass line steps"));
    auto* lowest = dynamic_cast<juce::Slider*>(child("Bass line lowest MIDI pitch"));
    auto* velocity = dynamic_cast<juce::Slider*>(child("Bass line velocity"));
    auto* style = dynamic_cast<juce::ComboBox*>(child("Bass line style"));
    require(steps && lowest && velocity && style && style->getSelectedId() == 1, "the bass line panel opens on Quarter notes");
    auto* fills = dynamic_cast<juce::ToggleButton*>(child("Bass line fills"));
    require(fills && !fills->getToggleState() && style->getNumItems() == 4, "Walking is offered and fills start off");
    for (auto* control : std::array<juce::Component*, 5>{steps, lowest, velocity, style, fills})
        require(control->isVisible() && control->getWidth() > 40 && roll.getLocalBounds().contains(control->getBounds())
            && !control->getBounds().intersects(apply->getBounds()), "bass line controls fit without overlapping Apply");
    steps->setValue(16, juce::sendNotificationSync); lowest->setValue(36, juce::sendNotificationSync); velocity->setValue(100, juce::sendNotificationSync);
    roll.setInsertionStep(0); click(apply);
    require(roll.isProcessingPanelOpen() && changes == 0 && commits == 0 && samePianoRollPattern(roll.getPattern(), initial), "with no Song chords Apply is refused and the panel stays open");
    // C for the first half bar of the loop, G for the next.
    roll.songChordAtCursor = [](std::int64_t cursor, std::int64_t) -> std::optional<alien::timeline::SongChord> {
        const bool first = cursor < 8 * PianoRollPattern::ticksPerStep;
        return alien::timeline::SongChord{1, 0, 16 * PianoRollPattern::ticksPerStep, first ? 0 : 7, ChordType::major};
    };
    roll.setSongChordAvailable(true);
    click(apply);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1 && roll.getPattern().notes.size() == 5, "Apply writes four bass notes as one edit");
    PianoRollPattern expected = initial; const auto roots = roll.songChordRootsByStep();
    require(insertBassLine(expected, 0, {16, 36, 100, BassStyle::quarterNotes}, &roots).changed() && samePianoRollPattern(expected, roll.getPattern()), "the editor's bass line is the generator's for those chords");
    require(samePianoRollPattern(roll.getPattern(), *c.document().clip(0, 0).pattern), "the owner receives the bass line");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo removes the whole bass line");
    c.redo(); require(roll.getPattern().notes.size() == 5, "one Redo brings it back");
    std::cout << "PASS: bass line editor" << std::endl;
}
