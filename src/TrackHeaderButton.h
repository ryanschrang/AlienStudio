#pragma once
// The M or S button on a Song view track header. It looks like the Mixer's (StudioTheme's mute and solo
// colours) but draws its own letter: a themed TextButton this small would shorten it to "...".
#include "StudioTheme.h"
#include "UiLocale.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien {

class TrackHeaderButton final : public juce::Button {
public:
    explicit TrackHeaderButton(bool isSolo) : juce::Button(isSolo ? "S" : "M"), solo(isSolo) {
        setWantsKeyboardFocus(false);   // Space stays play/stop after a click
        setMouseClickGrabsKeyboardFocus(false);
        setToggleable(true);   // a screen reader says whether it is on; a click does not flip it by itself
    }
    std::function<void()> onPress;
    std::function<void(const juce::MouseEvent&)> onMenu;   // a right-click belongs to the header under the button
    juce::String getTooltip() override { return locale::tr(solo ? locale::Id::mixSolo : locale::Id::mixMute); }
    // Puts the button at `full`, cut to `visible` (both in the parent): a half-scrolled row shows half a button.
    bool place(juce::Rectangle<int> full, juce::Rectangle<int> visible) {
        const auto cut = full.getIntersection(visible);
        if (cut.isEmpty()) return false;
        face = full - cut.getPosition();
        setBounds(cut);
        repaint();
        return true;
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { if (onMenu) onMenu(e); return; }
        if (onPress) onPress();
        juce::Button::mouseDown(e);
    }

private:
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        namespace col = ui::colours;
        const bool on = getToggleState();
        auto fill = on ? (solo ? col::solo : col::mute) : col::control;
        if (down) fill = fill.brighter(0.14f);
        else if (over) fill = fill.brighter(0.07f);
        const auto box = face.toFloat().reduced(0.5f);
        g.setColour(fill); g.fillRoundedRectangle(box, 3.5f);
        g.setColour(on ? fill.darker(0.2f) : col::lineStrong); g.drawRoundedRectangle(box, 3.5f, 1.0f);
        g.setColour(on ? col::accentInk : col::text);
        g.setFont(ui::font(ui::type::caption, true));
        g.drawText(getButtonText(), face, juce::Justification::centred, false);
    }
    const bool solo;
    juce::Rectangle<int> face;   // the whole button, in its own coordinates
};

} // namespace alien
