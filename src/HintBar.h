#pragma once
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The slim status line under the window that shows what the control under the mouse does. The text comes from the
// control's tooltip, so every control that already has one gets a hint with no extra wiring. Message thread only.
namespace alien {

class HintBar : public juce::Component {
public:
    static constexpr int height = 22;
    static constexpr const char* idleText = "Hover over a control for a hint.  Ctrl+K opens the command palette.";

    HintBar() { setOpaque(true); setInterceptsMouseClicks(false, false); }

    // An empty text goes back to the idle text.
    void setHint(const juce::String& text) {
        const auto trimmed = text.trim();
        if (trimmed == hint_) return;
        hint_ = trimmed;
        repaint();
    }

    // What is shown right now.
    juce::String hint() const { return hint_.isEmpty() ? juce::String(idleText) : hint_; }

    // The tooltip of the nearest component (itself or a parent) that has a non-empty one, else empty.
    static juce::String hintFor(juce::Component* c) {
        for (; c != nullptr; c = c->getParentComponent())
            if (auto* client = dynamic_cast<juce::TooltipClient*>(c)) {
                auto text = client->getTooltip().trim();
                if (text.isNotEmpty()) return text;
            }
        return {};
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::raised);
        g.setColour(ui::colours::line);
        g.fillRect(0, 0, getWidth(), 1);
        g.setColour(ui::colours::textDim);
        g.setFont(ui::font(12.5f));
        g.drawText(hint(), getLocalBounds().withTrimmedLeft(10).withTrimmedRight(10).withTrimmedTop(1),
                   juce::Justification::centredLeft, true);
    }

private:
    juce::String hint_;
};

// Feeds a HintBar from the mouse: installed on a root component it watches every descendant.
class HintTracker : private juce::MouseListener {
public:
    HintTracker(HintBar& barToUpdate, juce::Component& rootComponent) : bar(&barToUpdate), root(&rootComponent) {
        root->addMouseListener(this, true);
    }
    ~HintTracker() override { if (root != nullptr) root->removeMouseListener(this); }
    HintTracker(const HintTracker&) = delete;
    HintTracker& operator=(const HintTracker&) = delete;

    // Shows the hint for what the mouse is over (nullptr or no hint: the idle text).
    void update(juce::Component* hovered) { bar->setHint(HintBar::hintFor(hovered)); }

private:
    void mouseEnter(const juce::MouseEvent& e) override { update(e.eventComponent); }
    void mouseMove(const juce::MouseEvent& e) override { update(e.eventComponent); }
    void mouseDown(const juce::MouseEvent& e) override { update(e.eventComponent); }
    void mouseExit(const juce::MouseEvent& e) override {
        // Leaving a child often means entering a sibling (whose enter follows); leaving the root means idle.
        update(e.eventComponent == root ? nullptr : e.eventComponent);
    }

    HintBar* bar;
    juce::Component* root;
};

} // namespace alien
