#pragma once
// Radio Sweep: Denoise's Field Station picture. The bars are the learned noise itself, low to high; how tall they are
// drawn follows Reduction and Amount. Original vector artwork.
#include "DrawnFace.h"
#include "LiveDenoise.h"
#include "UiLocale.h"

namespace alien::stock::radiosweep {

inline constexpr int bars = 90;
inline juce::Colour teal() { return station::lit(juce::Colour(0xff7fd0c0)); }
// The learned noise in `bars` bands spaced evenly by octaves, each 0..1 on a 60 dB scale below the loudest.
inline std::array<float, bars> floor(const dsp::LiveDenoiser::Profile& profile) {
    std::array<float, bars> out{};
    const auto& side = profile.magnitudes[0];
    const auto bins = static_cast<double>(side.size());
    float top = 0.0f;
    for (const float v : side) top = std::max(top, v);
    if (top <= 0.0f) return out;
    for (int i = 0; i < bars; ++i) {
        const auto from = static_cast<std::size_t>(std::pow(bins - 1.0, static_cast<double>(i) / bars));
        const auto to = std::min(side.size(), std::max(from + 1, static_cast<std::size_t>(std::pow(bins - 1.0, static_cast<double>(i + 1) / bars))));
        float peak = 0.0f;
        for (auto n = from; n < to; ++n) peak = std::max(peak, side[n]);
        out[static_cast<std::size_t>(i)] = juce::jlimit(0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels(peak / top, -60.0f) / 60.0f);
    }
    return out;
}

inline void paint(juce::Graphics& g, const std::array<float, bars>& noise, bool known, bool learning, double amount, double reduction, const juce::String& caption) {
    station::write(g, station::capitals(caption), {330.0f, 140.0f, 540.0f, 24.0f}, 16.0f, ui::colours::text, juce::Justification::centred);
    const float taken = static_cast<float>(juce::jlimit(0.0, 1.0, amount) * juce::jlimit(0.0, 1.0, reduction / 40.0));
    for (int i = 0; i < bars; ++i) {
        const float x = 336.0f + 5.9f * static_cast<float>(i);
        const float h = known ? 6.0f + 300.0f * noise[static_cast<std::size_t>(i)] : 6.0f;
        g.setColour(known ? station::lit(juce::Colour(0xffe8605a)).withAlpha(0.45f + 0.55f * taken) : ui::colours::lineStrong.withAlpha(0.6f));
        g.fillRect(x, 530.0f - h, 3.6f, h);
        if (known) { g.setColour(teal()); g.fillRect(x, 530.0f - h - 4.0f, 3.6f, 3.0f); }
    }
    if (learning) { g.setColour(station::lit(ui::colours::warning)); g.drawRoundedRectangle(330.0f, 172.0f, 540.0f, 366.0f, 8.0f, 2.0f); }
}

} // namespace alien::stock::radiosweep
