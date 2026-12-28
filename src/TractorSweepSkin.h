#pragma once
// Tractor Sweep: the Auto Filter's Field Station picture. The filter's shape at the cutoff, and faintly at the ends of its sweep. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::tractorsweep {

inline juce::Colour colour() { return station::lit(ui::colours::accent); }
inline float x(double hz) { return 340.0f + 520.0f * static_cast<float>(juce::jlimit(0.0, 1.0, std::log(hz / 20.0) / std::log(1000.0))); }
// The filter's gain at `hz` as drawn: a two-pole shape, applied twice for the steeper slope.
inline double gain(int mode, int slope, double cutoff, double q, double hz) {
    const double r = hz / cutoff, denominator = std::sqrt((1.0 - r * r) * (1.0 - r * r) + (r / q) * (r / q));
    const double top = mode == 0 ? 1.0 : mode == 1 ? r * r : mode == 2 ? r / q : std::abs(1.0 - r * r);
    const double once = top / std::max(denominator, 1.0e-9);
    return slope == 1 ? once * once : once;
}
inline void curve(juce::Graphics& g, int mode, int slope, double cutoff, double q, float alpha) {
    juce::Path line;
    for (int i = 0; i <= 200; ++i) {
        const double hz = 20.0 * std::pow(1000.0, i / 200.0);
        const float db = juce::Decibels::gainToDecibels(static_cast<float>(gain(mode, slope, cutoff, q, hz)), -60.0f);
        const float y = juce::jlimit(200.0f, 540.0f, 300.0f - 5.0f * db);
        if (i == 0) line.startNewSubPath(x(hz), y); else line.lineTo(x(hz), y);
    }
    g.setColour(colour().withAlpha(alpha));
    g.strokePath(line, juce::PathStrokeType(2.8f));
}
inline void paint(juce::Graphics& g, int mode, int slope, double cutoff, double q, double octaves) {
    for (const double side : {-1.0, 1.0}) curve(g, mode, slope, cutoff * std::pow(2.0, side * octaves), q, 0.28f);
    curve(g, mode, slope, cutoff, q, 1.0f);
    const float at = x(cutoff);
    juce::Path beam;
    beam.addQuadrilateral(at - 16.0f, 150.0f, at + 16.0f, 150.0f, at + 52.0f, 250.0f, at - 52.0f, 250.0f);
    g.setColour(station::lit(ui::colours::warning).withAlpha(0.16f));
    g.fillPath(beam);
    g.setColour(station::lit(ui::colours::warning));
    g.fillEllipse(at - 38.0f, 130.0f, 76.0f, 22.0f);
}

} // namespace alien::stock::tractorsweep
