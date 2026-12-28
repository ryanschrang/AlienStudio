#pragma once
// Jet Wake: the Flanger's Field Station picture. The trails spread with Depth and change colour when Feedback is below zero. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::jetwake {

inline juce::Colour colour() { return station::lit(ui::colours::accent); }
inline void paint(juce::Graphics& g, double depth, double feedback) {
    station::write(g, station::capitals(locale::tr(locale::Id::wakeCaption)), {330.0f, 134.0f, 540.0f, 24.0f}, 17.0f, ui::colours::text, juce::Justification::centred, true);
    const auto tint = feedback < 0.0 ? station::lit(juce::Colour(0xffa885ff)) : colour();
    for (int i = 0; i < 7; ++i) {
        const float spread = (static_cast<float>(i) - 3.0f) * (8.0f + 34.0f * static_cast<float>(depth));
        juce::Path trail;
        trail.startNewSubPath(340.0f, 340.0f + spread);
        trail.cubicTo(500.0f, 420.0f + spread, 620.0f, 260.0f + spread * 0.4f, 820.0f, 340.0f);
        g.setColour(tint.withAlpha(0.3f + 0.6f * static_cast<float>(std::abs(feedback))));
        g.strokePath(trail, juce::PathStrokeType(2.4f));
    }
    juce::Path craft;
    craft.addTriangle(812.0f, 312.0f, 862.0f, 340.0f, 812.0f, 368.0f);
    g.setColour(ui::colours::text);
    g.fillPath(craft);
}

} // namespace alien::stock::jetwake
