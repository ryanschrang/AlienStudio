#pragma once
// Wide Array: the Stereo Imager's Field Station picture. The dish opens with Width. No sound is drawn. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::widearray {

inline juce::Colour colour() { return station::lit(ui::colours::accent); }
inline void paint(juce::Graphics& g, double width) {
    const float open = juce::MathConstants<float>::halfPi * static_cast<float>(juce::jlimit(0.0, 2.0, width) * 0.5);
    for (int i = 1; i <= 4; ++i) {
        const float r = 70.0f * static_cast<float>(i);
        juce::Path arc;
        arc.addCentredArc(600.0f, 480.0f, r, r, 0.0f, -open, open, true);
        g.setColour(colour().withAlpha(1.0f - 0.18f * static_cast<float>(i - 1)));
        g.strokePath(arc, juce::PathStrokeType(2.6f));
    }
    g.setColour(colour());
    for (const float side : {-1.0f, 1.0f}) g.drawLine(600.0f, 480.0f, 600.0f + side * 290.0f * std::sin(open), 480.0f - 290.0f * std::cos(open), 1.6f);
    g.fillEllipse(590.0f, 470.0f, 20.0f, 20.0f);
    station::write(g, "L", {330.0f, 496.0f, 60.0f, 24.0f}, 18.0f, ui::colours::text, juce::Justification::centred, true);
    station::write(g, "R", {810.0f, 496.0f, 60.0f, 24.0f}, 18.0f, ui::colours::text, juce::Justification::centred, true);
    const auto words = width < 0.005 ? locale::Id::arrayMono : width < 0.995 ? locale::Id::arrayNarrower : width > 1.005 ? locale::Id::arrayWider : locale::Id::arraySame;
    station::write(g, station::capitals(locale::tr(words)), {330.0f, 134.0f, 540.0f, 24.0f}, 17.0f, ui::colours::text, juce::Justification::centred, true);
}

} // namespace alien::stock::widearray
