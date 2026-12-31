#pragma once
// The Chamber: the Convolution Reverb's Field Station picture. Arcs for the room, and under them the shape of the tail:
// the loaded impulse response's own when there is one. Original vector artwork.
#include "DrawnFace.h"
#include "UiLocale.h"

namespace alien::stock::chamber {

inline constexpr int bars = 120;
inline juce::Colour violet() { return station::lit(juce::Colour(0xffa885ff)); }
// The height of each bar of the tail, 0..1: from the response's peaks, or a plain decaying burst for the built-in chamber.
inline std::array<float, bars> tail(const std::vector<float>& response) {
    std::array<float, bars> shape{};
    if (response.empty()) {
        juce::Random random(17);
        for (int i = 0; i < bars; ++i) shape[static_cast<std::size_t>(i)] = std::exp(-static_cast<float>(i) / 34.0f) * (0.45f + 0.55f * random.nextFloat());
        return shape;
    }
    const std::size_t per = std::max<std::size_t>(1, response.size() / bars);
    float top = 0.0f;
    for (std::size_t n = 0; n < response.size(); ++n) {
        const float level = std::isfinite(response[n]) ? std::abs(response[n]) : 0.0f;
        auto& bar = shape[std::min<std::size_t>(bars - 1, n / per)];
        bar = std::max(bar, level);
        top = std::max(top, level);
    }
    if (top > 0.0f) for (auto& bar : shape) bar /= top;
    return shape;
}

inline void paint(juce::Graphics& g, const std::array<float, bars>& shape, double tone, double mix, bool own) {
    const float bright = juce::jlimit(0.0f, 1.0f, static_cast<float>((tone - 500.0) / 15500.0));
    for (int i = 0; i < 8; ++i) {
        const float r = 66.0f + 27.0f * static_cast<float>(i);
        juce::Path arc;
        arc.addCentredArc(600.0f, 382.0f, r, r, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.setColour(violet().withAlpha((0.2f + 0.8f * static_cast<float>(mix)) * (1.0f - static_cast<float>(i) * (0.1f - 0.05f * bright))));
        g.strokePath(arc, juce::PathStrokeType(3.0f));
    }
    g.setColour(station::lit(ui::colours::accent).withAlpha(0.85f));
    for (int i = 0; i < bars; ++i) {
        const float h = 1.0f + 62.0f * shape[static_cast<std::size_t>(i)];
        g.fillRect(340.0f + 4.35f * static_cast<float>(i), 478.0f - h, 2.4f, 2.0f * h);
    }
    station::write(g, station::capitals(locale::tr(own ? locale::Id::chamberOwn : locale::Id::chamberBuiltIn)), {330.0f, 546.0f, 540.0f, 22.0f}, 16.0f,
                   ui::colours::text, juce::Justification::centred);
}

} // namespace alien::stock::chamber
