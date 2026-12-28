#pragma once
// Meteor Shower: the Grain Delay's Field Station picture. Longer streaks are bigger grains, more streaks are more
// density, and they climb or fall with the pitch. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::meteorshower {

inline juce::Colour violet() { return station::lit(juce::Colour(0xffc49be8)); }
inline int streaks(double density) { return 12 + juce::roundToInt(juce::jlimit(0.0, 1.0, density) * 88.0); }

inline void paint(juce::Graphics& g, double sizeMs, double pitch, double density, double mix, const juce::String& caption) {
    juce::Random random(41);
    const float length = 8.0f + 0.5f * static_cast<float>(sizeMs), slope = -static_cast<float>(pitch) / 12.0f * 0.55f + 0.45f;
    for (int i = 0; i < streaks(density); ++i) {
        const juce::Point<float> head(340.0f + random.nextFloat() * 530.0f, 160.0f + random.nextFloat() * 340.0f);
        const auto colour = i % 3 == 0 ? station::lit(ui::colours::accent) : i % 3 == 1 ? violet() : ui::colours::text;
        const float alpha = (0.25f + 0.75f * random.nextFloat()) * (0.35f + 0.65f * static_cast<float>(mix));
        g.setGradientFill(juce::ColourGradient(colour.withAlpha(alpha), head, colour.withAlpha(0.0f), head - juce::Point<float>(length, length * slope), false));
        g.drawLine({head - juce::Point<float>(length, length * slope), head}, 2.0f);
        g.setColour(colour.withAlpha(alpha));
        g.fillEllipse(juce::Rectangle<float>(4.5f, 4.5f).withCentre(head));
    }
    juce::Path ground;
    ground.startNewSubPath(318.0f, 560.0f);
    ground.quadraticTo(600.0f, 480.0f, 882.0f, 560.0f);
    g.setColour(violet());
    g.strokePath(ground, juce::PathStrokeType(2.5f));
    station::write(g, station::capitals(caption), {330.0f, 134.0f, 540.0f, 22.0f}, 16.0f, ui::colours::text, juce::Justification::centred);
}

} // namespace alien::stock::meteorshower
