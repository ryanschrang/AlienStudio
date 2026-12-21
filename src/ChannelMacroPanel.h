#pragma once
#include "PluginState.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <optional>

// REQ-29: the eight macro knobs of one Channel Rack plugin channel. A knob moves what the macro is mapped to; its name
// opens the macro's menu. The owner gives the channel's state; the panel re-reads it a few times a second, so Undo and
// edits made elsewhere show.
namespace alien {
class ChannelMacroPanel : public juce::Component, private juce::Timer {
public:
    std::function<std::optional<PluginRackState>()> state;   // nothing once the channel has no plugin
    std::function<void(int macro, double value, const juce::String& gesture)> onValue;
    std::function<void(int macro, juce::Component& anchor)> onMenu;
    std::function<void()> onGone;

    ChannelMacroPanel() {
        for (int m = 0; m < rackMacroCount; ++m) {
            auto& k = knobs[static_cast<std::size_t>(m)];
            auto& n = names[static_cast<std::size_t>(m)];
            k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 16);
            k.setRange(0, 100, 0.1); k.setNumDecimalPlacesToDisplay(0); k.setTextValueSuffix(" %");
            k.setTitle("Macro " + juce::String(m + 1));
            k.onDragStart = [this, m] { gesture = "channel-macro-" + juce::String(++gestures) + "-" + juce::String(m); };
            k.onDragEnd = [this] { gesture.clear(); };
            k.onValueChange = [this, m] { if (onValue) onValue(m, knobs[static_cast<std::size_t>(m)].getValue() / 100.0, gesture); };
            n.onClick = [this, m] { if (onMenu) onMenu(m, names[static_cast<std::size_t>(m)]); };
            addAndMakeVisible(k); addAndMakeVisible(n);
        }
        setSize(4 * 96, 2 * 112);
        startTimerHz(10);
    }
    juce::Slider& knob(int m) { return knobs[static_cast<std::size_t>(m)]; }
    juce::TextButton& nameButton(int m) { return names[static_cast<std::size_t>(m)]; }
    void refresh() {
        const auto now = state ? state() : std::nullopt;
        if (!now) { stopTimer(); if (onGone) onGone(); return; }
        for (int m = 0; m < rackMacroCount; ++m) {
            const auto& macro = std::as_const(now->macros)[static_cast<std::size_t>(m)];
            names[static_cast<std::size_t>(m)].setButtonText(macroDisplayName(macro, m));
            auto& k = knobs[static_cast<std::size_t>(m)];
            if (!k.isMouseButtonDown()) k.setValue(macro.value * 100.0, juce::dontSendNotification);
        }
    }
    void resized() override {
        for (int m = 0; m < rackMacroCount; ++m) {
            auto cell = juce::Rectangle<int>((m % 4) * 96, (m / 4) * 112, 96, 112).reduced(4);
            names[static_cast<std::size_t>(m)].setBounds(cell.removeFromBottom(24));
            knobs[static_cast<std::size_t>(m)].setBounds(cell);
        }
    }
private:
    void timerCallback() override { refresh(); }
    std::array<juce::Slider, rackMacroCount> knobs;
    std::array<juce::TextButton, rackMacroCount> names;
    juce::String gesture;
    int gestures{};
};
}
