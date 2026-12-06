#pragma once
// The Master spectrum display (T2-03); see SpectrumAnalyser.h.
#include "SpectrumAnalyser.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <optional>

namespace alien::spectrum {
// Draws the bands: frequency on a log axis (20 Hz to 20 kHz), level from -90 to 0 dB. Each new frame rises at once
// and falls back slowly, so the curve is readable while music plays.
class SpectrumView final : public juce::Component {
public:
    static constexpr float topDb = 0.0f, bottomDb = -90.0f, fallPerFrame = 1.5f;
    SpectrumView() {
        setName("Master spectrum");
        setTitle("Master spectrum");
        setOpaque(false);
        addAndMakeVisible(liveSpectrum);
        liveSpectrum.setClickingTogglesState(true);
        liveSpectrum.setToggleState(true, juce::dontSendNotification);
        liveSpectrum.setTooltip("Show the current Master spectrum alongside the average curves");
        liveSpectrum.onClick = [this] { repaint(); };
        addAndMakeVisible(peakHold);
        peakHold.setClickingTogglesState(true);
        peakHold.setTooltip("Keep the highest level seen in each Master output band. Switch off to reset.");
        peakHold.onClick = [this] {
            heldPeaks = {};
            repaint();
        };
        addAndMakeVisible(resetMixAverage);
        resetMixAverage.setTooltip("Start a fresh measurement of the mix spectrum average");
        resetMixAverage.onClick = [this] {
            mixAverage = {};
            repaint();
            if (onResetMixAverage) onResetMixAverage();
        };
    }
    std::function<void()> onResetMixAverage;
    void resized() override {
        auto controls = getLocalBounds().reduced(4).removeFromTop(20);
        resetMixAverage.setBounds(controls.removeFromLeft(116));
        controls.removeFromLeft(4);
        liveSpectrum.setBounds(controls.removeFromLeft(104));
        controls.removeFromLeft(4);
        peakHold.setBounds(controls.removeFromLeft(80));
    }
    void setSpectrum(const Bands& next) {
        if (peakHold.getToggleState()) {
            if (heldPeaks.frequency != next.frequency) heldPeaks = next;
            else for (std::size_t i = 0; i < next.db.size(); ++i)
                heldPeaks.db[i] = std::max(heldPeaks.db[i], next.db[i]);
        }
        if (shown.frequency != next.frequency) shown = next;
        else for (std::size_t i = 0; i < next.db.size(); ++i) shown.db[i] = std::max(next.db[i], shown.db[i] - fallPerFrame);
        repaint();
    }
    void clear() { shown = {}; heldPeaks = {}; repaint(); }
    // The long-term curves: the mix's running average and the reference's average at its playback level. Either may
    // be empty (not measured yet, or no reference).
    void setAverages(const Bands& mix, const Bands& reference) { mixAverage = mix; referenceAverage = reference; repaint(); }
    const Bands& mixAverageShown() const noexcept { return mixAverage; }
    const Bands& referenceAverageShown() const noexcept { return referenceAverage; }
    const Bands& displayed() const noexcept { return shown; }
    float xFor(float hz) const { return static_cast<float>(getWidth()) * std::log(hz / 20.0f) / std::log(1000.0f); }
    float yFor(float db) const { return static_cast<float>(getHeight()) * (topDb - std::clamp(db, bottomDb, topDb)) / (topDb - bottomDb); }
    juce::String bandReadoutAt(int x) const {
        if (x < 0 || x >= getWidth()) return {};
        const bool showLive = liveSpectrum.getToggleState() && !shown.db.empty();
        const bool showPeaks = peakHold.getToggleState() && !heldPeaks.db.empty();
        const auto& frequencies = showLive ? shown.frequency : showPeaks ? heldPeaks.frequency
            : !mixAverage.db.empty() ? mixAverage.frequency : referenceAverage.frequency;
        if (frequencies.empty()) return {};
        const auto nearest = std::min_element(frequencies.begin(), frequencies.end(), [&](float a, float b) {
            return std::abs(xFor(a) - x) < std::abs(xFor(b) - x);
        });
        const auto hz = *nearest;
        juce::String readout = juce::String(hz, hz < 100.0f ? 1 : 0) + " Hz";
        const auto appendLevel = [&](const Bands& bands, const char* label) -> std::optional<float> {
            const auto match = std::find(bands.frequency.begin(), bands.frequency.end(), hz);
            if (match == bands.frequency.end()) return {};
            const auto index = static_cast<std::size_t>(match - bands.frequency.begin());
            if (index >= bands.db.size()) return {};
            readout << "   " << label << " " << juce::String(bands.db[index], 1) << " dB";
            return bands.db[index];
        };
        if (showLive) appendLevel(shown, "Live");
        if (showPeaks) appendLevel(heldPeaks, "Peak");
        const auto mix = appendLevel(mixAverage, "Mix");
        const auto reference = appendLevel(referenceAverage, "Reference");
        // A floor-clamped band has no measured level to subtract. Compare only matching, measured averages,
        // independently of the live trace (which may be showing reference playback).
        if (mix && reference && std::isfinite(*mix) && std::isfinite(*reference) && *mix > floorDb && *reference > floorDb) {
            const auto difference = std::round((*mix - *reference) * 10.0f) / 10.0f;
            readout << "\nMix - reference " << (difference > 0.0f ? "+" : "")
                    << juce::String(difference == 0.0f ? 0.0f : difference, 1) << " dB";
        }
        return readout;
    }
    void mouseMove(const juce::MouseEvent& event) override { hoverX = event.x; repaint(); }
    void mouseEnter(const juce::MouseEvent& event) override { mouseMove(event); }
    void mouseExit(const juce::MouseEvent&) override { hoverX = -1; repaint(); }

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
        if (liveSpectrum.getToggleState() && !shown.db.empty()) {
            juce::Path curve;
            curve.startNewSubPath(0.0f, static_cast<float>(getHeight()));
            for (std::size_t i = 0; i < shown.db.size(); ++i) curve.lineTo(xFor(shown.frequency[i]), yFor(shown.db[i]));
            curve.lineTo(static_cast<float>(getWidth()), static_cast<float>(getHeight()));
            curve.closeSubPath();
            g.setColour(juce::Colour(0xff4fc3f7).withAlpha(0.35f)); g.fillPath(curve);
            g.setColour(juce::Colour(0xff4fc3f7)); g.strokePath(curve, juce::PathStrokeType(1.2f));
        }
        drawOverlays(g);
        const auto readout = bandReadoutAt(hoverX);
        if (readout.isNotEmpty()) {
            g.setColour(juce::Colours::white.withAlpha(0.35f));
            g.drawVerticalLine(hoverX, 24.0f, static_cast<float>(getHeight() - 14));
            const auto label = getLocalBounds().reduced(4, 0).withTrimmedTop(legendY() == 2 ? 26 : 38)
                .removeFromTop(readout.containsChar('\n') ? 34 : 18).removeFromLeft(450);
            g.setColour(juce::Colours::black.withAlpha(0.8f));
            g.fillRoundedRectangle(label.toFloat(), 3.0f);
            g.setColour(juce::Colours::white);
            g.setFont(12.0f);
            g.drawFittedText(readout, label.reduced(5, 0), juce::Justification::centredLeft, 2);
        }
    }
private:
    int legendY() const noexcept { return getWidth() < 470 ? 24 : 2; }
    void drawOverlays(juce::Graphics& g) const {
        const auto line = [&](const Bands& b, juce::Colour colour, bool dashed) {
            if (b.db.empty()) return;
            juce::Path p;
            for (std::size_t i = 0; i < b.db.size(); ++i) {
                const juce::Point<float> at{xFor(b.frequency[i]), yFor(b.db[i])};
                if (i == 0) p.startNewSubPath(at); else p.lineTo(at);
            }
            g.setColour(colour);
            if (!dashed) { g.strokePath(p, juce::PathStrokeType(1.6f)); return; }
            juce::Path dashes; const float lengths[]{5.0f, 4.0f};
            juce::PathStrokeType(1.6f).createDashedStroke(dashes, p, lengths, 2);
            g.fillPath(dashes);
        };
        line(mixAverage, juce::Colours::white.withAlpha(0.85f), false);
        line(referenceAverage, juce::Colour(0xffffb74d), true);
        if (peakHold.getToggleState()) line(heldPeaks, juce::Colour(0xffb39ddb), false);
        g.setFont(10.0f);
        const int x = getWidth() - 150;
        if (!mixAverage.db.empty()) { g.setColour(juce::Colours::white.withAlpha(0.85f)); g.drawText("Mix average", x, legendY(), 70, 12, juce::Justification::left); }
        if (!referenceAverage.db.empty()) { g.setColour(juce::Colour(0xffffb74d)); g.drawText("Reference", x + 75, legendY(), 70, 12, juce::Justification::left); }
    }
    juce::TextButton resetMixAverage{"Reset mix average"}, liveSpectrum{"Live spectrum"}, peakHold{"Peak hold"};
    int hoverX = -1;
    Bands shown, heldPeaks, mixAverage, referenceAverage;
};
} // namespace alien::spectrum
