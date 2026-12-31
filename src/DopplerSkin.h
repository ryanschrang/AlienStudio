#pragma once
// Doppler: the Frequency Shifter's Field Station picture. Grey is where five example tones were, violet where they move to. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::doppler {

inline juce::Colour colour() { return station::lit(juce::Colour(0xffa885ff)); }
inline float offset(double hz) {
    return static_cast<float>((hz < 0.0 ? -1.0 : 1.0) * 44.0 * juce::jlimit(0.0, 1.0, std::log1p(std::abs(hz)) / std::log1p(5000.0)));
}
inline void paint(juce::Graphics& g, double hz) {
    station::write(g, station::capitals(locale::tr(locale::Id::dopplerCaption)), {330.0f, 134.0f, 540.0f, 24.0f}, 17.0f, ui::colours::text, juce::Justification::centred, true);
    const float move = offset(hz);
    for (int i = 0; i < 5; ++i) {
        const float x = 392.0f + 100.0f * static_cast<float>(i), h = 300.0f - 44.0f * static_cast<float>(i);
        g.setColour(ui::colours::textDim.withAlpha(0.45f));
        g.fillRect(x, 500.0f - h, 7.0f, h);
        g.setColour(colour());
        g.fillRect(x + move, 500.0f - h, 7.0f, h);
        if (std::abs(move) > 4.0f) {
            g.setColour(station::lit(ui::colours::warning));
            g.drawArrow({x + 3.0f, 484.0f - h, x + 3.0f + move, 484.0f - h}, 2.4f, 10.0f, 9.0f);
        }
    }
    g.setColour(ui::colours::lineStrong);
    g.fillRect(340.0f, 500.0f, 520.0f, 2.0f);
}

} // namespace alien::stock::doppler
