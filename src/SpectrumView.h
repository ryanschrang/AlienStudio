#pragma once
// The Master spectrum display (T2-03); see SpectrumAnalyser.h.
#include "SpectrumAnalyser.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::spectrum {
// Draws the bands: frequency on a log axis (20 Hz to 20 kHz), level from -90 to 0 dB. Each new frame rises at once
// and falls back slowly, so the curve is readable while music plays.
class SpectrumView final : public juce::Component {
public:
    static constexpr float topDb = 0.0f, bottomDb = -90.0f, fallPerFrame = 1.5f;
    SpectrumView() { setName("Master spectrum"); setTitle("Master spectrum"); setOpaque(false); }
    void setSpectrum(const Bands& next) {
        if (shown.frequency.size() != next.frequency.size()) shown = next;
        else for (std::size_t i = 0; i < next.db.size(); ++i) shown.db[i] = std::max(next.db[i], shown.db[i] - fallPerFrame);
        repaint();
    }
    void clear() { shown = {}; repaint(); }
    const Bands& displayed() const noexcept { return shown; }
    float xFor(float hz) const { return static_cast<float>(getWidth()) * std::log(hz / 20.0f) / std::log(1000.0f); }
    float yFor(float db) const { return static_cast<float>(getHeight()) * (topDb - std::clamp(db, bottomDb, topDb)) / (topDb - bottomDb); }
    void paint(juce::Graphics& g) override {
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
        g.setFont(10.0f);
        for (const float hz : {100.0f, 1000.0f, 10000.0f}) {
            g.setColour(juce::Colours::white.withAlpha(0.15f)); g.drawVerticalLine(juce::roundToInt(xFor(hz)), 0.0f, static_cast<float>(getHeight()));
            g.setColour(juce::Colours::white.withAlpha(0.5f));
            g.drawText(hz >= 1000.0f ? juce::String(hz / 1000.0f, 0) + "k" : juce::String(hz, 0), juce::roundToInt(xFor(hz)) + 2, getHeight() - 14, 30, 12, juce::Justification::left);
        }
        for (const float db : {-30.0f, -60.0f}) {
            g.setColour(juce::Colours::white.withAlpha(0.1f)); g.drawHorizontalLine(juce::roundToInt(yFor(db)), 0.0f, static_cast<float>(getWidth()));
        }
        if (shown.db.empty()) return;
        juce::Path curve;
        curve.startNewSubPath(0.0f, static_cast<float>(getHeight()));
        for (std::size_t i = 0; i < shown.db.size(); ++i) curve.lineTo(xFor(shown.frequency[i]), yFor(shown.db[i]));
        curve.lineTo(static_cast<float>(getWidth()), static_cast<float>(getHeight()));
        curve.closeSubPath();
        g.setColour(juce::Colour(0xff4fc3f7).withAlpha(0.35f)); g.fillPath(curve);
        g.setColour(juce::Colour(0xff4fc3f7)); g.strokePath(curve, juce::PathStrokeType(1.2f));
    }
private:
    Bands shown;
};
} // namespace alien::spectrum
