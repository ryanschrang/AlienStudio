#pragma once
// REQ-34: the circle of fifths for one key. Major chords sit round the outside and their relative minors inside; the
// chords that belong to the key are lit, the home chord brightest. A click names a chord.
#include "ChordIdeas.h"
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>

namespace alien {

class CircleOfFifths final : public juce::Component {
public:
    std::function<void(int root, ChordType quality)> onChord;

    explicit CircleOfFifths(const ProjectMusicalScale& scale) : key(music::suggestKey(scale, {})) { setSize(300, 300); }

    // The pitch class at place `index` (0 at the top, clockwise), outside (major) or inside (its relative minor).
    static int rootAt(int index, bool minor) noexcept { return (index * 7 + (minor ? 9 : 0)) % 12; }
    bool inKey(int index, bool minor) const noexcept {
        return (music::chordClasses(rootAt(index, minor), minor ? ChordType::minor : ChordType::major) & ~key.classes()) == 0;
    }
    bool isHome(int index, bool minor) const noexcept { return minor == key.minor && rootAt(index, minor) == key.tonic; }
    // Which chord is at `point`: false outside the two rings.
    bool chordAt(juce::Point<float> point, int& index, bool& minor) const noexcept {
        const auto centre = getLocalBounds().toFloat().getCentre();
        const float outer = static_cast<float>(juce::jmin(getWidth(), getHeight())) * 0.5f - 4.0f;
        const float distance = point.getDistanceFrom(centre);
        if (distance > outer || distance < outer * 0.34f) return false;
        minor = distance < outer * 0.67f;
        const float angle = std::atan2(point.x - centre.x, centre.y - point.y);
        index = (static_cast<int>(std::floor(angle / (juce::MathConstants<float>::twoPi / 12.0f) + 0.5f)) + 12) % 12;
        return true;
    }

    void paint(juce::Graphics& g) override {
        using namespace ui::colours;
        g.fillAll(surface);
        const auto centre = getLocalBounds().toFloat().getCentre();
        const float outer = static_cast<float>(juce::jmin(getWidth(), getHeight())) * 0.5f - 4.0f;
        const float slice = juce::MathConstants<float>::twoPi / 12.0f;
        for (const bool minor : {false, true})
            for (int i = 0; i < 12; ++i) {
                const float big = minor ? outer * 0.67f : outer, small = minor ? outer * 0.34f : outer * 0.67f;
                juce::Path wedge;
                wedge.addPieSegment(juce::Rectangle<float>(big * 2, big * 2).withCentre(centre), (i - 0.5f) * slice, (i + 0.5f) * slice, small / big);
                const bool lit = inKey(i, minor);
                g.setColour(isHome(i, minor) ? accent : lit ? accent.withAlpha(0.35f) : control);
                g.fillPath(wedge);
                g.setColour(lineStrong);
                g.strokePath(wedge, juce::PathStrokeType(1.0f));
                const float middle = (big + small) * 0.5f;
                const auto at = centre.translated(std::sin(i * slice) * middle, -std::cos(i * slice) * middle);
                g.setColour(isHome(i, minor) ? accentInk : lit ? ui::colours::text : textDim);
                g.setFont(ui::font(ui::type::caption, lit));
                g.drawText(juce::String(music::chordSymbol(rootAt(i, minor), minor ? ChordType::minor : ChordType::major)),
                           juce::Rectangle<float>(34.0f, 16.0f).withCentre(at), juce::Justification::centred, false);
            }
    }
    void mouseDown(const juce::MouseEvent& event) override {
        int index = 0; bool minor = false;
        if (chordAt(event.position, index, minor) && onChord) onChord(rootAt(index, minor), minor ? ChordType::minor : ChordType::major);
    }

private:
    music::SuggestKey key;
};

} // namespace alien
