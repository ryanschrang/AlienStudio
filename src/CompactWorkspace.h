#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "StudioTheme.h"
#include <algorithm>
#include <functional>

namespace alien {

// Hosts two full-size work areas and exposes one window-level shortcut for
// changing views. Ordinary Tab remains available for accessible traversal.
class CompactWorkspace final : public juce::Component,
                               private juce::KeyListener,
                               private juce::ComponentListener {
public:
    CompactWorkspace(juce::Component& editorContent, juce::Component& deviceContent, juce::Component* fxContent = nullptr)
        : editor(editorContent), devices(deviceContent), fxDock(fxContent) {
        setFocusContainerType(juce::Component::FocusContainerType::keyboardFocusContainer);
        addAndMakeVisible(editor);
        addChildComponent(devices);
        addAndMakeVisible(toggle);
        toggle.setName("Workspace view switch");
        toggle.setTooltip("Switch between the editor and devices (Shift+Tab)");
        toggle.getProperties().set("style", "ghost");
        toggle.onClick = [this] { showDevices(editor.isVisible()); };
        if (fxDock != nullptr) {
            addChildComponent(*fxDock);
            addAndMakeVisible(fxToggle);
            fxToggle.setName("FX dock switch");
            fxToggle.setButtonText("Show FX");
            fxToggle.setTooltip("Show the selected track's effects below the editor");
            fxToggle.getProperties().set("style", "ghost");
            fxToggle.onClick = [this] { showFxDock(!isFxDockVisible()); };
        }
        addComponentListener(this);
        updateToggle();
    }

    ~CompactWorkspace() override {
        removeComponentListener(this);
        if (eventSource != nullptr) eventSource->removeKeyListener(this);
    }

    bool isDeviceView() const noexcept { return devices.isVisible(); }
    bool isFxDockVisible() const noexcept { return fxDock != nullptr && fxDock->isVisible(); }
    void showFxDock(bool shouldShow) {
        if (fxDock == nullptr || shouldShow == isFxDockVisible()) return;
        if (!shouldShow && fxDock->hasKeyboardFocus(true)) fxToggle.grabKeyboardFocus();
        fxDock->setVisible(shouldShow);
        fxToggle.setButtonText(shouldShow ? "Hide FX" : "Show FX");
        fxToggle.setToggleState(shouldShow, juce::dontSendNotification);
        resized();
        repaint();
        if (onFxDockChanged) onFxDockChanged(shouldShow);
    }

    // Title and subtitle drawn in the header while the editor is showing.
    void setEditorTitle(const juce::String& newTitle, const juce::String& newSubtitle = {}) {
        if (editorTitle == newTitle && editorSubtitle == newSubtitle) return;
        editorTitle = newTitle;
        editorSubtitle = newSubtitle;
        repaint(0, 0, getWidth(), headerHeight);
    }

    void showDevices(bool shouldShow) {
        if (shouldShow == isDeviceView()) return;
        if (auto* focused = juce::Component::getCurrentlyFocusedComponent();
            focused != nullptr && ((shouldShow && (focused == &editor || editor.isParentOf(focused)))
                                   || (!shouldShow && (focused == &devices || devices.isParentOf(focused)))))
            toggle.grabKeyboardFocus();
        editor.setVisible(!shouldShow);
        devices.setVisible(shouldShow);
        updateToggle();
        resized();
        if (onViewChanged) onViewChanged(shouldShow);
    }

    void resized() override {
        auto area = getLocalBounds();
        auto header = area.removeFromTop(headerHeight);
        toggle.setBounds(header.removeFromRight(toggleWidth).reduced(4, 5));
        if (fxDock != nullptr) {
            fxToggle.setBounds(header.removeFromRight(fxToggleWidth).reduced(3, 5));
            if (isFxDockVisible())
                fxDock->setBounds(area.removeFromBottom(std::clamp(area.getHeight() - ui::breakpoint::editorMinHeightAboveFxDock, 0, ui::breakpoint::fxDockMaxHeight)));
        }
        editor.setBounds(area);
        devices.setBounds(area);
    }

    void paint(juce::Graphics& g) override {
        auto header = juce::Rectangle<int>(0, 0, getWidth(), headerHeight);
        // Theme colours, so the header follows the chosen theme instead of staying dark.
        g.setColour(ui::colours::surface);
        g.fillRect(header);
        g.setColour(ui::colours::line);
        g.fillRect(header.removeFromBottom(1));
        const auto title = isDeviceView() ? juce::String("Devices") : editorTitle;
        const auto subtitle = isDeviceView() ? juce::String("Live synth and MIDI input") : editorSubtitle;
        auto f = ui::font(ui::type::body, true);
        g.setFont(f);
        g.setColour(ui::colours::text);
        const int titleWidth = static_cast<int>(juce::GlyphArrangement::getStringWidth(f, title)) + 2;
        g.drawText(title, 14, 0, titleWidth, headerHeight, juce::Justification::centredLeft);
        g.setFont(ui::font(ui::type::label));
        g.setColour(ui::colours::textDim);
        g.drawText(subtitle, 14 + titleWidth + 12, 0, juce::jmax(0, getWidth() - titleWidth - (titleReserve + toggleWidth + (fxDock != nullptr ? fxToggleWidth : 0))), headerHeight,
                   juce::Justification::centredLeft, true);
    }

    std::function<void(bool)> onViewChanged, onFxDockChanged;

    // The header strip above the editor; the view below it gets the rest of the workspace.
    static constexpr int headerHeight = 36;

private:
    void componentParentHierarchyChanged(juce::Component&) override { attachToWindow(); }

    void attachToWindow() {
        auto* window = getTopLevelComponent();
        if (window == eventSource.getComponent()) return;
        if (eventSource != nullptr) eventSource->removeKeyListener(this);
        eventSource = window;
        window->addKeyListener(this);
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        const auto modifiers = key.getModifiers();
        if (key.getKeyCode() != juce::KeyPress::tabKey || !modifiers.isShiftDown()
            || modifiers.isCtrlDown() || modifiers.isAltDown() || modifiers.isCommandDown())
            return false;
        showDevices(!isDeviceView());
        return true;
    }

    void updateToggle() {
        toggle.setButtonText(isDeviceView() ? "Show editor" : "Show devices");
        toggle.setToggleState(isDeviceView(), juce::dontSendNotification);
        toggle.setTitle(isDeviceView() ? "Current view: devices" : "Current view: editor");
        repaint();
    }

    // Header buttons, and the header width kept clear of the subtitle besides them (margins and gaps).
    static constexpr int toggleWidth = 132, fxToggleWidth = 94, titleReserve = 48;
    juce::String editorTitle{"Pattern editor"}, editorSubtitle;
    juce::Component& editor;
    juce::Component& devices;
    juce::Component* fxDock{};
    juce::TextButton toggle, fxToggle;
    juce::Component::SafePointer<juce::Component> eventSource;
};

} // namespace alien
