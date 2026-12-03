#pragma once
#include "PianoRollEditor.h"

// MIDI-05 Pitch mirror in the Piano Roll: it runs at once as one owner edit and Undo step; one pitch changes nothing.
static void pitchMirrorEditorTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine); PianoRollEditor roll; roll.setSize(960, 500);
    PianoRollPattern initial;
    const auto first = initial.add(60, 0, 4), second = initial.add(64, 4, 4), third = initial.add(67, 8, 8);
    alien::test::setNotes(c, 0, 0, initial, "Fixture notes"); roll.setPattern(initial);
    bool loading = false; int changes = 0, commits = 0, gesture = 0;
    roll.onChange = [&] { if (!loading) { ++changes; alien::command::CommandEngine(c).execute(alien::test::notes(0, 0, roll.getPattern()), "mirror-" + juce::String(gesture)); } };
    roll.onEditCommitted = [&] { ++commits; ++gesture; };
    c.onDocumentRestored = [&] { loading = true; roll.setPattern(*c.document().clip(0, 0).pattern); loading = false; };
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : roll.getChildren()) if (component->getName() == name) return component;
        require(false, "Pitch mirror editor control exists"); return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(child("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::Button*>(child("Open piano roll processing settings"));
    const auto click = [](juce::Button* b) { require(b != nullptr, "pitch mirror button exists"); b->triggerClick(); pump(30); };
    const std::array<std::uint32_t, 3> ids{first, second, third};
    roll.setSelection(ids);
    tools->setSelectedId(21, juce::sendNotificationSync);
    require(tools->getText() == "Pitch mirror", "Pitch mirror is in the tool list");
    click(open);
    require(!roll.isProcessingPanelOpen() && changes == 1 && commits == 1, "Pitch mirror runs at once as one edit, with no panel");
    const auto& edited = roll.getPattern();
    require(edited.find(first)->pitch == 67 && edited.find(second)->pitch == 63 && edited.find(third)->pitch == 60
            && edited.find(second)->startStep == 4, "the pitches flip and timing is kept");
    require(samePianoRollPattern(edited, *c.document().clip(0, 0).pattern), "the owner receives the mirrored notes");
    c.undo(); require(samePianoRollPattern(roll.getPattern(), initial), "one Undo restores every pitch");
    c.redo(); require(roll.getPattern().find(first)->pitch == 67, "one Redo applies it again");
    const auto before = roll.getPattern();
    const std::array<std::uint32_t, 1> lone{second};
    roll.setSelection(lone); click(open);
    require(samePianoRollPattern(before, roll.getPattern()) && commits == 1, "one note alone changes nothing");
    std::cout << "PASS: pitch mirror editor" << std::endl;
}
