#pragma once
// Phase Rings: the Phaser's Field Station picture. One ring per stage, and the notches as they sit at this Depth. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::phaserings {

inline juce::Colour colour() { return station::lit(juce::Colour(0xffa885ff)); }
inline void paint(juce::Graphics& g, double depth, double feedback, double mix) {
    station::write(g, station::capitals(locale::tr(locale::Id::ringsCaption)), {330.0f, 134.0f, 540.0f, 24.0f}, 17.0f, ui::colours::text, juce::Justification::centred, true);
    for (int i = 0; i < 6; ++i) {
        g.setColour(colour().withAlpha(0.4f + 0.12f * static_cast<float>(i)));
        g.drawEllipse(350.0f + 76.0f * static_cast<float>(i), 190.0f, 118.0f, 176.0f, 2.0f + 3.0f * static_cast<float>(feedback));
    }
    const float notch = 10.0f + 80.0f * static_cast<float>(juce::jlimit(0.0, 1.0, mix) * 2.0 > 1.0 ? 1.0 : mix * 2.0);
    const float wide = 120.0f + 30.0f * static_cast<float>(depth);
    juce::Path line;
    line.startNewSubPath(340.0f, 430.0f);
    for (float x = 340.0f; x <= 860.0f; x += 3.0f) {
        float dip = 0.0f;
        for (int n = -1; n <= 1; ++n) dip = std::max(dip, std::exp(-std::pow((x - 600.0f - wide * static_cast<float>(n)) / 16.0f, 2.0f)));
        line.lineTo(x, 430.0f + notch * dip);
    }
    g.setColour(station::lit(ui::colours::accent));
    g.strokePath(line, juce::PathStrokeType(2.6f));
}

} // namespace alien::stock::phaserings
