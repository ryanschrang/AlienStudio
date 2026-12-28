#pragma once
// Three Moons: the Multiband Compressor's Field Station picture. One moon and gauge per band, showing the gain each is holding back. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::threemoons {

inline juce::Colour colour() { return station::lit(juce::Colour(0xffff5d63)); }
inline void paint(juce::Graphics& g, const std::array<float, 3>& held) {
    station::write(g, station::capitals(locale::tr(locale::Id::moonsCaption)), {330.0f, 134.0f, 540.0f, 24.0f}, 17.0f, ui::colours::text, juce::Justification::centred, true);
    const juce::Colour tints[] = {colour(), station::lit(ui::colours::warning), station::lit(ui::colours::accent)};
    const locale::Id names[] = {locale::Id::moonsLow, locale::Id::moonsMid, locale::Id::moonsHigh};
    for (int b = 0; b < 3; ++b) {
        const float cx = 420.0f + 180.0f * static_cast<float>(b), r = 62.0f - 12.0f * static_cast<float>(b);
        g.setColour(tints[b]);
        g.drawEllipse(cx - r, 236.0f - r, r * 2.0f, r * 2.0f, 2.4f);
        g.drawEllipse(cx - r * 0.45f, 236.0f - r * 0.35f, r * 0.42f, r * 0.42f, 1.6f);
        g.drawEllipse(cx + r * 0.1f, 236.0f + r * 0.2f, r * 0.28f, r * 0.28f, 1.6f);
        const auto tube = juce::Rectangle<float>(cx - 17.0f, 324.0f, 34.0f, 160.0f);
        g.setColour(ui::colours::lineStrong);
        g.drawRect(tube, 1.4f);
        g.setColour(tints[b]);
        g.fillRect(tube.reduced(2.0f).withHeight(156.0f * juce::jlimit(0.0f, 1.0f, held[static_cast<std::size_t>(b)] / 18.0f)));
        station::write(g, station::capitals(locale::tr(names[b])), {cx - 70.0f, 494.0f, 140.0f, 22.0f}, 17.0f, ui::colours::text, juce::Justification::centred, true);
        station::write(g, (held[static_cast<std::size_t>(b)] < 0.05f ? juce::String("0.0") : "-" + juce::String(held[static_cast<std::size_t>(b)], 1)) + " dB",
                       {cx - 70.0f, 520.0f, 140.0f, 20.0f}, 14.0f, tints[b], juce::Justification::centred, true);
    }
}

} // namespace alien::stock::threemoons
