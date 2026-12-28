#pragma once
// Mothership PA: the Cabinet/Amp's Field Station picture. The speakers drawn are the chosen cabinet's, and they glow
// with the drive. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::mothershippa {

inline juce::Colour amber() { return station::lit(ui::colours::warning); }
inline int speakers(int cab) { return cab == 0 ? 1 : cab == 2 ? 4 : 2; }   // 1x12, 2x12, 4x12, open back

inline void paint(juce::Graphics& g, int cab, double drive, const juce::String& caption) {
    station::write(g, station::capitals(caption), {330.0f, 140.0f, 540.0f, 24.0f}, 18.0f, ui::colours::text, juce::Justification::centred);
    const juce::Rectangle<float> box(392.0f, 186.0f, 416.0f, 356.0f);
    g.setColour(station::mixed(station::screen(), amber(), 0.08f));
    g.fillRoundedRectangle(box, 14.0f);
    g.setColour(ui::colours::lineStrong);
    g.drawRoundedRectangle(box, 14.0f, 2.0f);
    const int count = speakers(cab);
    const float heat = 0.25f + 0.75f * juce::jlimit(0.0f, 1.0f, static_cast<float>(drive / 40.0));
    for (int i = 0; i < count; ++i) {
        const float x = count == 1 ? 600.0f : (i % 2 == 0 ? 498.0f : 702.0f);
        const float y = count == 4 ? (i < 2 ? 276.0f : 452.0f) : 364.0f;
        const float r = count == 1 ? 120.0f : 82.0f;
        for (int k = 6; k >= 1; --k) {
            const float rr = r * static_cast<float>(k) / 6.0f;
            g.setColour(amber().withAlpha(heat * (1.0f - 0.12f * static_cast<float>(k))));
            g.drawEllipse(x - rr, y - rr, rr * 2.0f, rr * 2.0f, 2.0f);
        }
        g.setColour(amber().withAlpha(0.4f + 0.6f * heat));
        g.fillEllipse(x - r * 0.17f, y - r * 0.17f, r * 0.34f, r * 0.34f);
    }
    if (cab == 3) {   // open back: the slot you can see through
        g.setColour(ui::colours::window);
        g.fillRoundedRectangle(430.0f, 476.0f, 340.0f, 42.0f, 8.0f);
        g.setColour(ui::colours::lineStrong);
        g.drawRoundedRectangle(430.0f, 476.0f, 340.0f, 42.0f, 8.0f, 1.5f);
    }
}

} // namespace alien::stock::mothershippa
