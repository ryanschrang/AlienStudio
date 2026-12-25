#pragma once
// What a custom-painted editor tells a screen reader (UISCALE-03).
//
// The timeline, the piano roll, the channel rack grid and the step note grid paint everything themselves, so
// without this a screen reader finds an element with no name and nothing to say. An editor mixes in
// AccessibleCanvas, names itself once with describeCanvas(), returns makeCanvasHandler() from
// createAccessibilityHandler(), and answers accessibleSummary() with one short line built from state it
// already holds ("Drums, bar 5, 3 clips selected"). That line is the element's value, which is what Narrator
// reads after the name.
//
// The editor calls summaryMayHaveChanged() where its selection, cursor or focused row changes. The screen
// reader is told only when the line really differs, so a moving playhead says nothing: a position that changes
// by itself belongs in accessibleTransientDetail(), which is read with the value on request but never announced.
//
// This is a mixin, not a Component: the editors keep the base classes they have.
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <memory>

namespace alien::ui {

// "5" for a whole number, "5.5" or "5.25" otherwise: a count or a step as it is spoken.
inline juce::String spokenNumber(double value) {
    if (!std::isfinite(value)) return "0";
    const double rounded = std::round(value * 100.0) / 100.0;
    if (rounded == std::floor(rounded)) return juce::String(static_cast<juce::int64>(rounded));
    auto text = juce::String(rounded, 2);
    while (text.endsWithChar('0')) text = text.dropLastCharacters(1);
    return text;
}

// "1 clip", "3 clips", "no clips": a count with its noun.
inline juce::String spokenCount(int count, const juce::String& singular, const juce::String& plural) {
    if (count <= 0) return "no " + plural;
    return juce::String(count) + " " + (count == 1 ? singular : plural);
}

class AccessibleCanvas {
public:
    virtual ~AccessibleCanvas() = default;

    // One short line about what is selected or focused now. A change to it is announced.
    virtual juce::String accessibleSummary() const = 0;
    // State that changes by itself, such as the playhead. Read with the value, never announced.
    virtual juce::String accessibleTransientDetail() const { return {}; }

    // The value a screen reader reads: the summary, then the transient detail when there is one.
    juce::String accessibleValue() const {
        const auto summary = accessibleSummary().trim();
        const auto detail = accessibleTransientDetail().trim();
        if (detail.isEmpty()) return summary;
        if (summary.isEmpty()) return detail;
        return summary + ". " + detail;
    }

    juce::AccessibilityRole canvasRole() const noexcept { return role; }
    // How many times a changed summary was announced; the tests read it.
    int summaryAnnouncements() const noexcept { return announcements; }

protected:
    // Names the editor. `help` is kept as it is when empty, so an editor that already has help text keeps it.
    void describeCanvas(juce::Component& self, const juce::String& title, const juce::String& help = {},
                        juce::AccessibilityRole canvasRoleToUse = juce::AccessibilityRole::group) {
        role = canvasRoleToUse;
        self.setTitle(title);
        if (help.isNotEmpty()) self.setHelpText(help);
    }

    // The handler to return from createAccessibilityHandler().
    std::unique_ptr<juce::AccessibilityHandler> makeCanvasHandler(juce::Component& self) {
        return std::make_unique<juce::AccessibilityHandler>(self, role, juce::AccessibilityActions{},
            juce::AccessibilityHandler::Interfaces{std::make_unique<Value>(*this)});
    }

    // Call where selection, cursor or focus may have changed. Cheap when nothing did.
    void summaryMayHaveChanged(juce::Component& self) {
        auto summary = accessibleSummary().trim();
        if (summary == lastSummary) return;
        lastSummary = std::move(summary);
        ++announcements;
        // No window means no screen reader can be looking at it (and JUCE makes no handler then).
        if (auto* handler = self.getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    }

private:
    class Value final : public juce::AccessibilityTextValueInterface {
    public:
        explicit Value(const AccessibleCanvas& owner) : canvas(owner) {}
        bool isReadOnly() const override { return true; }
        juce::String getCurrentValueAsString() const override { return canvas.accessibleValue(); }
        void setValueAsString(const juce::String&) override {}
    private:
        const AccessibleCanvas& canvas;
    };

    juce::AccessibilityRole role{juce::AccessibilityRole::group};
    juce::String lastSummary;
    int announcements{};
};

} // namespace alien::ui
