#pragma once
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The slim status line under the window that shows what the control under the mouse does. A tooltip is the
// explanation. A slider or combo also contributes its live reading (dB, Hz, ticks, or the control's own text),
// and a shortcut is pulled out of the tooltip or a "shortcut" property. Message thread only.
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

    // Name, live reading, shortcut and explanation for the control under the pointer. A control that has only a
    // tooltip returns that tooltip, so existing hint text stays the same until there is a value or a shortcut.
    static juce::String liveHint(juce::Component* c) {
        if (c == nullptr) return {};
        const auto explanationRaw = hintFor(c);
        const auto shortcut = shortcutOf(c, explanationRaw);
        const auto value = liveValue(c);
        if (value.isEmpty() && shortcut.isEmpty()) return explanationRaw;
        return compose(controlName(c), value, shortcut, withoutShortcut(explanationRaw, shortcut));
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
    static bool word(const juce::String& hay, const char* token) {
        const juce::String needle(token);
        for (int from = 0;;) {
            const int at = hay.indexOf(from, needle);
            if (at < 0) return false;
            const bool left = at == 0 || !juce::CharacterFunctions::isLetterOrDigit(hay[at - 1]);
            const int end = at + needle.length();
            const bool right = end >= hay.length() || !juce::CharacterFunctions::isLetterOrDigit(hay[end]);
            if (left && right) return true;
            from = at + 1;
        }
    }

    static juce::String shortcutToken(const juce::String& text) {
        const char* marks[] = {"Ctrl+", "Cmd+", "Alt+", "Shift+"};
        int best = -1;
        for (const char* mark : marks) {
            const int at = text.indexOfIgnoreCase(mark);
            if (at >= 0 && (best < 0 || at < best)) best = at;
        }
        if (best < 0) return {};
        const auto rest = text.substring(best);
        int cut = 0;
        while (cut < rest.length()) {
            const auto ch = rest[cut];
            if (ch == ')' || ch == ']' || juce::CharacterFunctions::isWhitespace(ch)) break;
            ++cut;
        }
        const auto key = rest.substring(0, cut);
        const int plus = key.lastIndexOfChar('+');
        return plus >= 0 && plus < key.length() - 1 ? key : juce::String{};
    }

    static juce::String shortcutOf(juce::Component* c, const juce::String& explanation) {
        for (auto* p = c; p != nullptr; p = p->getParentComponent()) {
            const auto stored = p->getProperties()["shortcut"].toString().trim();
            if (stored.isNotEmpty()) return stored;
        }
        return shortcutToken(explanation);
    }

    static juce::String withoutShortcut(juce::String text, const juce::String& shortcut) {
        if (shortcut.isEmpty()) return text.trim();
        text = text.replace("(" + shortcut + ")", {});
        text = text.replace(shortcut, {});
        while (text.contains("  ")) text = text.replace("  ", " ");
        return text.trim().trimCharactersAtEnd("-—()").trim();
    }

    static juce::String controlName(juce::Component* c) {
        juce::Slider* slider = nullptr;
        juce::ComboBox* combo = nullptr;
        juce::Button* button = nullptr;
        juce::String fallback;
        for (auto* p = c; p != nullptr; p = p->getParentComponent()) {
            if (slider == nullptr) slider = dynamic_cast<juce::Slider*>(p);
            if (combo == nullptr) combo = dynamic_cast<juce::ComboBox*>(p);
            if (button == nullptr) button = dynamic_cast<juce::Button*>(p);
            if (fallback.isEmpty()) fallback = p->getName().isNotEmpty() ? p->getName() : p->getTitle();
        }
        if (slider != nullptr) {
            if (slider->getName().isNotEmpty()) return slider->getName();
            if (slider->getTitle().isNotEmpty()) return slider->getTitle();
        }
        if (combo != nullptr && combo->getName().isNotEmpty()) return combo->getName();
        if (button != nullptr) {
            if (button->getButtonText().isNotEmpty()) return button->getButtonText();
            if (button->getName().isNotEmpty()) return button->getName();
        }
        return fallback;
    }

    static juce::String withUnit(juce::String text, const juce::String& context) {
        const auto lower = text.toLowerCase();
        if (lower.contains("db") || lower.contains("hz") || lower.contains("tick")) return text;
        const auto hay = context.toLowerCase();
        if (hay.contains("db") || word(hay, "gain") || word(hay, "volume") || word(hay, "level"))
            return text + " dB";
        if (hay.contains("hz") || hay.contains("freq") || word(hay, "cutoff"))
            return text + " Hz";
        if (word(hay, "tick") || word(hay, "ticks"))
            return text + " ticks";
        return text;
    }

    static juce::String sliderReading(juce::Slider& slider) {
        auto text = slider.getTextFromValue(slider.getValue()).trim();
        if (text.isEmpty()) text = juce::String(slider.getValue(), 2);
        return withUnit(text, slider.getName() + " " + slider.getTitle() + " " + slider.getTooltip());
    }

    static juce::String liveValue(juce::Component* c) {
        for (auto* p = c; p != nullptr; p = p->getParentComponent()) {
            if (auto* slider = dynamic_cast<juce::Slider*>(p)) return sliderReading(*slider);
            if (auto* combo = dynamic_cast<juce::ComboBox*>(p)) return combo->getText().trim();
        }
        return {};
    }

    static juce::String compose(juce::String name, const juce::String& value, const juce::String& shortcut, juce::String explanation) {
        if (name == explanation) name.clear();
        juce::StringArray head;
        if (name.isNotEmpty()) head.add(name);
        if (value.isNotEmpty()) head.add(value);
        if (shortcut.isNotEmpty()) head.add(shortcut);
        auto line = head.joinIntoString("   ");
        if (explanation.isNotEmpty()) {
            if (line.isEmpty()) return explanation;
            line << "  —  " << explanation;
        }
        return line;
    }

    juce::String hint_;
};

// Repaints the hint while the pointer stays still, so a knob that is moving still updates the reading.
class HintRefresh final : public juce::Timer {
public:
    std::function<void()> onTick;
    void timerCallback() override { if (onTick) onTick(); }
};

// Feeds a HintBar from the mouse: installed on a root component it watches every descendant.
class HintTracker : private juce::MouseListener {
public:
    HintTracker(HintBar& barToUpdate, juce::Component& rootComponent) : bar(&barToUpdate), root(&rootComponent) {
        ticker.onTick = [this] { publish(); };
        root->addMouseListener(this, true);
    }
    ~HintTracker() override {
        ticker.stopTimer();
        if (root != nullptr) root->removeMouseListener(this);
    }
    HintTracker(const HintTracker&) = delete;
    HintTracker& operator=(const HintTracker&) = delete;

    // Shows the hint for what the mouse is over (nullptr or no hint: the idle text).
    void update(juce::Component* hovered) {
        current = hovered;
        publish();
        if (current != nullptr) ticker.startTimerHz(12);
        else ticker.stopTimer();
    }

    // Re-reads the hovered control. A stationary pointer still picks up a moving slider.
    void refresh() { publish(); }

private:
    void publish() { bar->setHint(current != nullptr ? HintBar::liveHint(current.getComponent()) : juce::String{}); }
    void mouseEnter(const juce::MouseEvent& e) override { update(e.eventComponent); }
    void mouseMove(const juce::MouseEvent& e) override { update(e.eventComponent); }
    void mouseDown(const juce::MouseEvent& e) override { update(e.eventComponent); }
    void mouseDrag(const juce::MouseEvent& e) override { update(e.eventComponent); }
    void mouseExit(const juce::MouseEvent& e) override {
        // Leaving a child often means entering a sibling (whose enter follows); leaving the root means idle.
        update(e.eventComponent == root ? nullptr : e.eventComponent);
    }

    HintBar* bar;
    juce::Component* root;
    juce::Component::SafePointer<juce::Component> current;
    HintRefresh ticker;
};

} // namespace alien
