#pragma once
#include "StudioWidgets.h"
#include "WindowChrome.h"
#include "WindowLayout.h"
#include <algorithm>
#include <memory>

namespace alien::dj {

// The DJ window: an ordinary themed window that can be moved to any monitor,
// resized and maximised. Closing it deletes it; the owner holds a SafePointer.
class DjWindow final : public juce::DocumentWindow {
public:
    static constexpr layout::Limits limits{760, 560, 7680, 4320};

    DjWindow(std::unique_ptr<juce::Component> panel, juce::Component& owner)
        : juce::DocumentWindow("DJ - Alien Studio", ui::colours::window, juce::DocumentWindow::allButtons) {
        setUsingNativeTitleBar(true);
        ui::applyBrandTitleBar(*this);
        setContentOwned(new Fit(std::move(panel)), false);
        setResizable(true, true);
        centreAroundComponent(&owner, Fit::designWidth, Fit::designHeight);
        // apply() shrinks and moves the window so the whole frame, title bar included, is on screen.
        layout::apply(*this, {getBounds(), layout::areaFor(getBounds()), false}, limits);
        setVisible(true);
        layout::apply(*this, {getBounds(), layout::areaFor(getBounds()), false}, limits);   // again, now the frame size is known
    }
    void visibilityChanged() override { DocumentWindow::visibilityChanged(); ui::applyBrandTitleBar(*this); }
    void closeButtonPressed() override { delete this; }

private:
    // Scales the panel down when the window is smaller than the panel's design
    // size, so nothing is cut off on a small or heavily scaled screen.
    class Fit final : public juce::Component {
    public:
        static constexpr int designWidth = 1200, designHeight = 1000;
        explicit Fit(std::unique_ptr<juce::Component> c) : panel(std::move(c)) {
            addAndMakeVisible(*panel);
            setSize(designWidth, designHeight);
        }
        void resized() override {
            const float scale = std::min({1.0f, static_cast<float>(getWidth()) / designWidth, static_cast<float>(getHeight()) / designHeight});
            if (scale <= 0.0f) return;
            panel->setTransform(juce::AffineTransform::scale(scale));
            panel->setBounds(0, 0, juce::roundToInt(static_cast<float>(getWidth()) / scale), juce::roundToInt(static_cast<float>(getHeight()) / scale));
        }
        void paint(juce::Graphics& g) override { g.fillAll(ui::colours::window); }
    private:
        std::unique_ptr<juce::Component> panel;
    };
    layout::Tracker geometry{*this, limits};
};

}  // namespace alien::dj
