#pragma once
// Tree Line: the Soft Clipper's Field Station picture. A full-scale wave before (grey) and after the clipper's own curve. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::treeline {

inline juce::Colour colour() { return station::lit(ui::colours::warning); }
inline void paint(juce::Graphics& g, double driveDb, double ceilingDb) {
    const double gain = juce::Decibels::decibelsToGain(driveDb), ceiling = juce::Decibels::decibelsToGain(ceilingDb);
    const auto wave = [&](bool clipped) {
        juce::Path p;
        for (int i = 0; i <= 260; ++i) {
            const double in = std::sin(i / 260.0 * juce::MathConstants<double>::twoPi * 2.0);
            const double out = clipped ? ceiling * std::tanh(in * gain / ceiling) : in;
            const float px = 340.0f + 2.0f * static_cast<float>(i), py = 340.0f - 170.0f * static_cast<float>(out);
            if (i == 0) p.startNewSubPath(px, py); else p.lineTo(px, py);
        }
        return p;
    };
    g.setColour(ui::colours::textDim.withAlpha(0.5f));
    g.strokePath(wave(false), juce::PathStrokeType(1.4f));
    g.setColour(colour());
    g.strokePath(wave(true), juce::PathStrokeType(3.6f));
    g.setColour(station::lit(juce::Colour(0xffff5d63)));
    for (const float side : {-1.0f, 1.0f}) {
        const float y = 340.0f + side * 170.0f * static_cast<float>(ceiling);
        for (float x = 340.0f; x < 856.0f; x += 20.0f) g.fillRect(x, y, 12.0f, 2.0f);
    }
}

} // namespace alien::stock::treeline
