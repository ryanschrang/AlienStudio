#pragma once
// Whisper Trap: the De-Esser's Field Station picture. The band above Frequency drops by the gain being held back. No sound is drawn. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::whispertrap {

inline juce::Colour colour() { return station::lit(ui::colours::accent); }
inline void paint(juce::Graphics& g, double frequency, float held) {
    const float split = 340.0f + 520.0f * static_cast<float>(juce::jlimit(0.0, 1.0, std::log(frequency / 20.0) / std::log(1000.0)));
    const float drop = 300.0f + 9.0f * juce::jlimit(0.0f, 18.0f, held);
    g.setColour(colour().withAlpha(0.22f));
    g.fillRect(340.0f, 300.0f, split - 340.0f, 200.0f);
    g.setColour(station::lit(juce::Colour(0xffff5d63)).withAlpha(0.3f));
    g.fillRect(split, drop, 860.0f - split, 500.0f - drop);
    g.setColour(colour());
    g.fillRect(340.0f, 298.0f, split - 340.0f, 4.0f);
    g.setColour(station::lit(juce::Colour(0xffff5d63)));
    g.fillRect(split, drop - 2.0f, 860.0f - split, 4.0f);
    juce::Path net;
    net.addCentredArc((split + 860.0f) * 0.5f, 270.0f, (860.0f - split) * 0.5f, 60.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    g.strokePath(net, juce::PathStrokeType(3.0f));
    g.setColour(station::lit(ui::colours::warning));
    g.fillRect(split - 1.0f, 180.0f, 2.0f, 320.0f);
    station::write(g, juce::String(frequency / 1000.0, 1) + " kHz", {split - 70.0f, 150.0f, 140.0f, 22.0f}, 16.0f, station::lit(ui::colours::warning), juce::Justification::centred, true);
    station::write(g, station::capitals(locale::tr(locale::Id::whisperHeld)) + (held < 0.05f ? juce::String("  0.0") : "  -" + juce::String(held, 1)) + " dB",
                   {330.0f, 524.0f, 540.0f, 24.0f}, 16.0f, ui::colours::text, juce::Justification::centred, true);
}

} // namespace alien::stock::whispertrap
