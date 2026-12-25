#pragma once
// Shared dialog pieces, so every prompt has the same buttons, keys and wording. New dialogs use these instead of
// repeating the AlertWindow wiring; older ones move over as they are touched.
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace alien::ui {

inline constexpr int dialogAccepted = 1, dialogCancelled = 0;

// The standard pair: the accept button answers Return, Cancel answers Escape.
inline void addAcceptCancel(juce::AlertWindow& window, const juce::String& acceptLabel = "OK") {
    window.addButton(acceptLabel, dialogAccepted, juce::KeyPress(juce::KeyPress::returnKey));
    window.addButton("Cancel", dialogCancelled, juce::KeyPress(juce::KeyPress::escapeKey));
}

// The name of the one text field promptText shows.
inline constexpr const char* promptField = "text";

// Asks for one line of text. onAccept gets what was typed when the user accepts; Cancel and Escape call nothing.
// maxChars above zero limits the length. The window deletes itself when it closes.
inline void promptText(const juce::String& title, const juce::String& message, const juce::String& initialText,
                       juce::Component* parent, std::function<void(const juce::String&)> onAccept, int maxChars = 0) {
    auto* window = new juce::AlertWindow(title, message, juce::MessageBoxIconType::NoIcon, parent);
    window->addTextEditor(promptField, initialText);
    if (maxChars > 0) window->getTextEditor(promptField)->setInputRestrictions(maxChars);
    addAcceptCancel(*window);
    window->enterModalState(true, juce::ModalCallbackFunction::create([window, accept = std::move(onAccept)](int result) {
        if (result == dialogAccepted && accept) accept(window->getTextEditorContents(promptField));
    }), true);
}

} // namespace alien::ui
