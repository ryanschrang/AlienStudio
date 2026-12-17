#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

// REQ-13: the box a track's or a marker's note is written in. Return starts a new line; OK keeps the text.
namespace alien {

inline void showNoteBox(juce::Component& parent, const juce::String& title, const juce::String& current,
                        int maxCharacters, std::function<void(const juce::String&)> done) {
    auto editor = std::make_shared<juce::TextEditor>("note");
    editor->setMultiLine(true);
    editor->setReturnKeyStartsNewLine(true);
    editor->setInputRestrictions(maxCharacters);
    editor->setText(current, false);
    editor->setSize(380, 160);
    auto* window = new juce::AlertWindow(title, "", juce::MessageBoxIconType::NoIcon, &parent);
    window->addCustomComponent(editor.get());
    window->addButton("OK", 1);
    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<juce::Component> safe(&parent);
    // The callback owns the editor, which the window only shows.
    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, editor, done = std::move(done)](int result) {
        if (safe != nullptr && result == 1) done(editor->getText().trim());
    }), true);
}

} // namespace alien
