#pragma once
// Reactor Core: the Overdrive's Field Station picture. The core grows with Drive, and the wave shows its lopsided clipping. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::reactorcore {

inline juce::Colour colour() { return station::lit(ui::colours::warning); }
inline void paint(juce::Graphics& g, double driveDb) {
    station::write(g, station::capitals(locale::tr(locale::Id::reactorCaption)), {330.0f, 534.0f, 540.0f, 24.0f}, 17.0f, ui::colours::text, juce::Justification::centred, true);
    const float heat = static_cast<float>(juce::jlimit(0.0, 1.0, driveDb / 40.0));
    for (int i = 7; i >= 1; --i) {
        const float r = 28.0f + (10.0f + 14.0f * heat) * static_cast<float>(i);
        g.setColour(colour().withAlpha(0.08f + 0.05f * static_cast<float>(8 - i)));
        g.drawEllipse(600.0f - r, 340.0f - r, r * 2.0f, r * 2.0f, 3.0f);
    }
    g.setColour(colour());
    g.fillEllipse(570.0f, 310.0f, 60.0f, 60.0f);
    const double gain = juce::Decibels::decibelsToGain(driveDb);
    juce::Path wave;
    for (int i = 0; i <= 260; ++i) {
        const double x = gain * std::sin(i / 260.0 * juce::MathConstants<double>::twoPi * 3.0);
        const double y = x >= 0 ? std::tanh(x) : std::tanh(1.4 * x) / 1.4;
        const float px = 340.0f + 2.0f * static_cast<float>(i), py = 340.0f - 90.0f * static_cast<float>(y);
        if (i == 0) wave.startNewSubPath(px, py); else wave.lineTo(px, py);
    }
    g.setColour(ui::colours::text);
    g.strokePath(wave, juce::PathStrokeType(2.2f));
}

} // namespace alien::stock::reactorcore
