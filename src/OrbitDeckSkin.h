#pragma once
// Orbit Deck: the Looper's Field Station face. One card per lane, each with an orbit the loop travels round.
// Original vector artwork.
#include "FieldStation.h"
#include "LooperDsp.h"
#include "UiLocale.h"

namespace alien::stock::orbitdeck {

inline juce::Colour lane(int i) {
    const juce::Colour colours[] = {ui::colours::accent, ui::colours::warning, juce::Colour(0xffa885ff), juce::Colour(0xffff5d63)};
    return station::lit(colours[static_cast<std::size_t>(i) % 4]);
}
inline juce::Rectangle<float> card(int i) { return {24.0f + 290.0f * static_cast<float>(i), 100.0f, 282.0f, 504.0f}; }
inline juce::Rectangle<float> orbit(int i) { return {card(i).getCentreX() - 92.0f, 108.0f, 184.0f, 184.0f}; }
inline juce::Rectangle<float> status(int i) { return {card(i).getX() + 8.0f, 290.0f, 266.0f, 24.0f}; }

inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    station::paintBody(g, effectName, "Orbit Deck", lane(0));
    for (int i = 0; i < 4; ++i) station::paintPlate(g, station::cut(card(i), 14.0f));
}

struct Lane { float progress{}; bool filled{}, writing{}, muted{}; juce::String words; };
inline void paintLane(juce::Graphics& g, int i, const Lane& s) {
    const auto area = orbit(i).reduced(14.0f);
    const auto colour = lane(i).withMultipliedAlpha(s.muted ? 0.35f : 1.0f);
    g.setColour(colour.withAlpha(0.25f));
    g.drawEllipse(area, 6.0f);
    g.drawEllipse(area.reduced(24.0f), 1.5f);
    g.drawEllipse(area.reduced(44.0f), 1.5f);
    if (s.filled) {
        juce::Path arc;
        arc.addCentredArc(area.getCentreX(), area.getCentreY(), area.getWidth() * 0.5f, area.getHeight() * 0.5f, 0.0f, 0.0f,
                          juce::MathConstants<float>::twoPi * juce::jlimit(0.0f, 1.0f, s.progress), true);
        g.setColour(s.writing ? station::lit(juce::Colour(0xffe8776b)) : colour);
        g.strokePath(arc, juce::PathStrokeType(7.0f));
    }
    station::write(g, juce::String(i + 1), area, 36.0f, colour, juce::Justification::centred, true, 0.0f);
    station::write(g, s.words, status(i), 14.0f, s.writing ? station::lit(juce::Colour(0xffe8776b)) : ui::colours::textDim, juce::Justification::centred);
}

} // namespace alien::stock::orbitdeck
