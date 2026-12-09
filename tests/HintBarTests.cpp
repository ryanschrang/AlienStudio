// The hint bar: what it shows, which tooltip a component resolves to, the mouse tracker, and what it paints.
// Headless: no window or audio device.
#include "HintBar.h"
#include <cstdlib>
#include <iostream>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

using namespace alien;

static juce::MouseEvent mouse(juce::Component& c, juce::Point<int> p) {
    const auto now = juce::Time::getCurrentTime();
    const auto pf = p.toFloat();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pf, juce::ModifierKeys(), 1.0f, 0.0f,
                            0.0f, 0.0f, 0.0f, &c, &c, now, pf, now, 1, false);
}

// A parent that carries a tooltip of its own, with children that do and do not.
struct TipPanel : juce::Component, juce::SettableTooltipClient {};

static int nonBackground(const juce::Image& img, juce::Colour bg) {
    int n = 0;
    for (int y = 2; y < img.getHeight(); ++y)
        for (int x = 0; x < img.getWidth(); ++x)
            if (img.getPixelAt(x, y) != bg) ++n;
    return n;
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;

    // Idle text, setHint, empty goes back.
    {
        HintBar bar;
        require(bar.hint() == HintBar::idleText, "idle text by default");
        bar.setHint("Plays the song");
        require(bar.hint() == "Plays the song", "setHint shows the text");
        bar.setHint("");
        require(bar.hint() == HintBar::idleText, "empty hint returns to idle");
        bar.setHint("   ");
        require(bar.hint() == HintBar::idleText, "blank hint returns to idle");
    }

    // hintFor.
    {
        juce::TextButton button("Play");
        button.setTooltip("Start playback");
        require(HintBar::hintFor(&button) == "Start playback", "button tooltip");
        require(HintBar::hintFor(nullptr).isEmpty(), "nullptr gives no hint");

        TipPanel parent; parent.setTooltip("Panel hint");
        juce::Component plain, inner;
        parent.addAndMakeVisible(plain); plain.addAndMakeVisible(inner);
        require(HintBar::hintFor(&inner) == "Panel hint", "child falls back to a tooltip-bearing ancestor");
        juce::TextButton tipped("Stop"); tipped.setTooltip("Own hint");
        parent.addAndMakeVisible(tipped);
        require(HintBar::hintFor(&tipped) == "Own hint", "nearest tooltip wins");

        juce::Component bare, bareChild;
        bare.addAndMakeVisible(bareChild);
        require(HintBar::hintFor(&bareChild).isEmpty(), "no tooltip anywhere gives empty");
        juce::TextButton empty("x"); empty.setTooltip("");
        parent.addAndMakeVisible(empty);
        require(HintBar::hintFor(&empty) == "Panel hint", "an empty tooltip is skipped");
    }

    // Tracker.
    {
        HintBar bar;
        juce::Component root; root.setSize(200, 100);
        juce::TextButton a("A"), b("B");
        a.setTooltip("Hint A");
        root.addAndMakeVisible(a); root.addAndMakeVisible(b);
        a.setBounds(0, 0, 50, 20); b.setBounds(60, 0, 50, 20);
        {
            HintTracker tracker(bar, root);
            tracker.update(&a);
            require(bar.hint() == "Hint A", "update shows the hovered hint");
            tracker.update(&b);
            require(bar.hint() == HintBar::idleText, "hovering a hintless control shows idle");
            tracker.update(&a);
            tracker.update(nullptr);
            require(bar.hint() == HintBar::idleText, "nullptr shows idle");
        }
        // The tracker is gone: destroying it detached it from the root (JUCE would call a dangling listener
        // on the next mouse event; tearing the components down below exercises that list).
        bar.setHint("kept");
        require(bar.hint() == "kept", "bar is untouched after the tracker is destroyed");
        root.removeAllChildren();
    }

    // Painting.
    {
        HintBar bar; bar.setSize(400, 24);
        const auto bg = ui::colours::raised;
        auto img = bar.createComponentSnapshot(bar.getLocalBounds(), true, 1.0f);
        require(nonBackground(img, bg) > 20, "idle text paints pixels");
        require(img.getPixelAt(100, 0) == ui::colours::line, "top line is drawn");

        bar.setHint(juce::String::repeatedString("very long hint ", 80));
        auto longImg = bar.createComponentSnapshot(bar.getLocalBounds(), true, 1.0f);
        require(nonBackground(longImg, bg) > 20, "long text still paints");
        // The right padding stays clear: text is clipped with an ellipsis, not run to the edge.
        bool rightClear = true;
        for (int y = 2; y < 24; ++y) for (int x = 392; x < 400; ++x) if (longImg.getPixelAt(x, y) != bg) rightClear = false;
        require(rightClear, "long text is clipped inside the padding");
    }

    std::cout << "HintBarTests passed\n";
    return 0;
}
