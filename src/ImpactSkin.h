#pragma once
// Impact: the Transient Shaper's Field Station picture. An example drum hit (grey) and how Attack and Sustain reshape it. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::impact {

inline juce::Colour colour() { return station::lit(juce::Colour(0xffff5d63)); }
inline void paint(juce::Graphics& g, double attackDb, double sustainDb) {
    station::write(g, station::capitals(locale::tr(locale::Id::impactCaption)), {330.0f, 134.0f, 540.0f, 24.0f}, 17.0f, ui::colours::text, juce::Justification::centred, true);
    const auto hit = [&](bool shaped) {
        juce::Path p;
        p.startNewSubPath(350.0f, 510.0f);
        for (int i = 1; i <= 250; ++i) {
            const double t = i / 250.0;
            const double onset = std::exp(-std::pow((t - 0.11) / 0.055, 2.0)), tail = t < 0.11 ? 0.0 : std::exp(-(t - 0.11) * 4.0) * (1.0 - onset);
            double a = 0.62 * onset, b = 0.34 * tail;
            if (shaped) { a *= juce::Decibels::decibelsToGain(attackDb); b *= juce::Decibels::decibelsToGain(sustainDb); }
            p.lineTo(350.0f + 2.0f * static_cast<float>(i), 510.0f - 320.0f * static_cast<float>(juce::jmin(1.08, a + b)));
        }
        return p;
    };
    g.setColour(ui::colours::textDim.withAlpha(0.6f));
    g.strokePath(hit(false), juce::PathStrokeType(1.6f));
    g.setColour(colour());
    g.strokePath(hit(true), juce::PathStrokeType(3.4f));
}

} // namespace alien::stock::impact
