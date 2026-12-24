#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace alien::layout {

// Lays an AlertWindow's combo boxes and text boxes out in two columns, row by row in the order they were added, and
// sizes the window to match. JUCE keeps one column and caps the height at the screen, so a long window ends up with
// its buttons on top of its fields. Call after the last addButton; `message` is the window's own message.
inline void twoColumns(juce::AlertWindow& window, const juce::String& message, int width) {
    constexpr int labelHeight = 18, fieldHeight = 22, rowHeight = labelHeight + fieldHeight + 10, margin = 30, gap = 20;

    // Widen first, then set the message again so that JUCE centres it in the new width.
    window.setSize(width, window.getHeight());
    window.setMessage({});
    window.setMessage(message);

    std::vector<juce::Component*> fields, buttons;
    for (auto* child : window.getChildren()) {
        if (dynamic_cast<juce::ComboBox*>(child) != nullptr || dynamic_cast<juce::TextEditor*>(child) != nullptr) fields.push_back(child);
        else if (dynamic_cast<juce::Button*>(child) != nullptr) buttons.push_back(child);
    }
    if (fields.empty() || buttons.empty()) return;

    const int top = fields.front()->getY() - labelHeight;
    const int rows = (static_cast<int>(fields.size()) + 1) / 2;
    const int buttonHeight = buttons.front()->getHeight();
    const int buttonTop = top + rows * rowHeight + 10;
    window.setBounds(window.getBounds().withSizeKeepingCentre(window.getWidth(), buttonTop + buttonHeight + 20));

    const int columnWidth = (window.getWidth() - 2 * margin - gap) / 2;
    for (std::size_t i = 0; i < fields.size(); ++i)
        fields[i]->setBounds(margin + static_cast<int>(i % 2) * (columnWidth + gap),
                             top + static_cast<int>(i / 2) * rowHeight + labelHeight, columnWidth, fieldHeight);

    int buttonsWidth = -16;
    for (const auto* button : buttons) buttonsWidth += button->getWidth() + 16;
    int x = (window.getWidth() - buttonsWidth) / 2;
    for (auto* button : buttons) {
        button->setTopLeftPosition(x, buttonTop);
        x += button->getWidth() + 16;
    }
}

} // namespace alien::layout
