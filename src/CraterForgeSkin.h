#pragma once
// Crater Forge: the Drum Bus's Field Station picture. A meteor over a crater whose rings spread with the low boost;
// it drops as the compressor holds the hit back. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::craterforge {

inline juce::Colour red() { return station::lit(juce::Colour(0xffff5d63)); }
inline int rings(double boomDb) { return 3 + juce::roundToInt(juce::jlimit(0.0, 1.0, (boomDb + 12.0) / 24.0) * 6.0); }

inline void paint(juce::Graphics& g, double boomHz, double boomDb, double drive, float heldDb) {
    const float fall = 90.0f * juce::jlimit(0.0f, 1.0f, heldDb / 12.0f);
    const float size = 56.0f + 40.0f * static_cast<float>(juce::jlimit(0.0, 1.0, drive / 24.0));
    g.setColour(station::lit(ui::colours::warning).withAlpha(0.7f));
    for (int i = -1; i <= 1; ++i) g.fillRect(598.0f + 18.0f * static_cast<float>(i), 134.0f + fall, 4.0f, 74.0f - std::abs(static_cast<float>(i)) * 16.0f);
    g.setColour(red());
    g.fillEllipse(juce::Rectangle<float>(size, size).withCentre({600.0f, 252.0f + fall}));
    const int count = rings(boomDb);
    for (int i = 0; i < count; ++i) {
        const float w = 70.0f + 54.0f * static_cast<float>(i);
        g.setColour(red().withAlpha(1.0f - 0.09f * static_cast<float>(i)));
        g.drawEllipse(juce::Rectangle<float>(w, w * 0.28f).withCentre({600.0f, 420.0f}), 2.4f);
    }
    station::write(g, "BOOM  " + juce::String(juce::roundToInt(boomHz)) + " Hz", {330.0f, 494.0f, 540.0f, 24.0f}, 18.0f, ui::colours::text, juce::Justification::centred, true);
    station::write(g, station::capitals(locale::tr(locale::Id::forgeRings)) + (heldDb < 0.05f ? juce::String("  0.0") : "  -" + juce::String(heldDb, 1)) + " dB", {330.0f, 524.0f, 540.0f, 24.0f}, 16.0f, red(),
                   juce::Justification::centred, true);
}

} // namespace alien::stock::craterforge
