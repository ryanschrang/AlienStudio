#pragma once
// Timberline: the Saturator's Field Station face. The sound coming in is a stand of pines; the tops above the
// timberline, the level where the curve starts to bend them, are trimmed. Original vector artwork.
#include "FieldStation.h"
#include "StockDsp.h"
#include "UiLocale.h"

namespace alien::stock::timberline {

inline constexpr int trees = 40;
inline constexpr double floorDb = -48.0;
inline const juce::Rectangle<float> display{306.0f, 104.0f, 588.0f, 528.0f}, curveScreen{932.0f, 324.0f, 230.0f, 302.0f},
    heatReadout{954.0f, 24.0f, 204.0f, 54.0f}, footArea{40.0f, 660.0f, 520.0f, 36.0f},
    tapePlate{18.0f, 98.0f, 270.0f, 542.0f}, recorderPlate{912.0f, 98.0f, 270.0f, 176.0f}, curvePlate{912.0f, 284.0f, 270.0f, 356.0f};
inline constexpr float topY = 150.0f, groundY = 512.0f;
inline juce::Rectangle<float> switchArea(std::size_t i) { return {34.0f + 82.0f * static_cast<float>(i), 566.0f, 74.0f, 34.0f}; }

inline double peakDb(float peak) { return peak > 0.0f ? 20.0 * std::log10(static_cast<double>(peak)) : -200.0; }
inline float levelToY(double db) { return groundY + static_cast<float>(juce::jlimit(0.0, 1.0, (db - floorDb) / -floorDb)) * (topY - groundY); }
// The level coming in where the curve has turned a top down by 1 dB, in dB.
inline double timberlineDb(dsp::SaturationCurve curve, double driveDb) {
    const double gain = dsp::dbToGain(driveDb);
    for (double db = floorDb; db < 0.0; db += 0.1) {
        const double driven = dsp::dbToGain(db) * gain;
        if (dsp::saturate(curve, driven) < driven * dsp::dbToGain(-1.0)) return db;
    }
    return 0.0;
}
struct Stand {
    std::array<float, trees> peak{};
    void push(float value) { std::rotate(peak.begin(), peak.begin() + 1, peak.end()); peak.back() = value; }
    bool operator==(const Stand& other) const { return peak == other.peak; }
};
inline juce::Colour amber() { return station::lit(ui::colours::warning); }
inline juce::Colour pine() { return station::lit(juce::Colour(0xff3fbf8a).interpolatedWith(ui::colours::accent, 0.15f)); }

inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using namespace ui::colours;
    using station::Corners;
    station::paintBody(g, effectName, "Timberline", amber());
    station::paintDisplay(g, display, amber(), pine(), [&] {
        juce::Path ridge;
        ridge.startNewSubPath(display.getX(), 430.0f);
        ridge.lineTo(420.0f, 330.0f); ridge.lineTo(500.0f, 392.0f); ridge.lineTo(610.0f, 262.0f); ridge.lineTo(720.0f, 390.0f);
        ridge.lineTo(800.0f, 318.0f); ridge.lineTo(display.getRight(), 402.0f);
        ridge.lineTo(display.getRight(), groundY); ridge.lineTo(display.getX(), groundY);
        ridge.closeSubPath();
        g.setColour(pine().withAlpha(0.07f));
        g.fillPath(ridge);
    });
    station::paintPlate(g, station::cut(tapePlate, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut(recorderPlate, Corners{22.0f, 10.0f, 10.0f, 10.0f}));
    station::paintPlate(g, station::cut(curvePlate, Corners{10.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, locale::tr(locale::Id::timberTape), 38.0f, 123.0f, 258.0f, amber());
    station::paintHeading(g, locale::tr(locale::Id::timberCharacter), 38.0f, 548.0f, 258.0f, amber());
    station::paintHeading(g, locale::tr(locale::Id::timberRecorder), 932.0f, 123.0f, 1156.0f, amber());
    station::paintHeading(g, locale::tr(locale::Id::timberCurve), 932.0f, 307.0f, 1156.0f, amber());
    station::paintReadout(g, curveScreen);
    station::paintReadout(g, heatReadout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f}, {1170.0f, 262.0f},
                                                                              {924.0f, 262.0f}, {1170.0f, 297.0f}, {1170.0f, 628.0f}})
        station::paintScrew(g, x, y);
}

inline void paintLive(juce::Graphics& g, const station::Board& board, const Stand& stand, dsp::SaturationCurve curve, double driveDb) {
    using namespace ui::colours;
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    const double lineDb = timberlineDb(curve, driveDb);
    const float line = levelToY(lineDb);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        g.reduceClipRegion(station::cut(display.reduced(8.0f), 22.0f));
        const float left = display.getX() + 30.0f, width = display.getWidth() - 60.0f, pitch = width / static_cast<float>(trees);
        for (int i = 0; i < trees; ++i) {
            const float peak = stand.peak[static_cast<std::size_t>(i)];
            const float tip = levelToY(peakDb(peak));
            if (tip >= groundY - 1.0f) continue;
            const float centre = left + pitch * (static_cast<float>(i) + 0.5f), half = pitch * 0.85f;
            juce::Path tree;
            tree.addTriangle(centre - half, groundY, centre, tip, centre + half, groundY);
            {
                juce::Graphics::ScopedSaveState below(g);
                g.reduceClipRegion(juce::Rectangle<float>(left - pitch, line, width + 2.0f * pitch, groundY - line).getSmallestIntegerContainer());
                g.setColour(pine().withAlpha(0.45f));
                g.fillPath(tree);
                g.setColour(pine());
                g.strokePath(tree, juce::PathStrokeType(1.2f));
            }
            if (tip < line) {   // the part that is trimmed
                juce::Graphics::ScopedSaveState above(g);
                g.reduceClipRegion(juce::Rectangle<float>(left - pitch, topY - 10.0f, width + 2.0f * pitch, line - topY + 10.0f).getSmallestIntegerContainer());
                g.setColour(textFaint.withAlpha(0.6f));
                g.strokePath(tree, juce::PathStrokeType(1.0f));
                g.setColour(amber());
                const float cutHalf = half * (line - tip) / (groundY - tip);
                g.fillRect(centre - cutHalf, line - 1.0f, cutHalf * 2.0f, 3.0f);
            }
        }
        g.setColour(lineStrong);
        g.fillRect(left, groundY, width, 2.0f);
        const float dashes[]{10.0f, 6.0f};
        g.setColour(amber());
        g.drawDashedLine({{left, line}, {left + width, line}}, dashes, 2, 1.6f);
        const juce::Rectangle<float> label(left + width - 230.0f, juce::jmax(topY - 20.0f, line - 24.0f), 230.0f, 20.0f);
        station::write(g, station::capitals(locale::tr(locale::Id::timberLine)), label, 15.0f, amber(), Justification::centredRight, true);
        g.setColour(danger);
        g.fillEllipse(left + 12.0f, 136.0f, 10.0f, 10.0f);
        station::write(g, station::capitals(locale::tr(locale::Id::timberRecording)), {left + 30.0f, 130.0f, 260.0f, 22.0f}, 15.0f,
                       station::readable(textDim, station::screen()), Justification::centredLeft);
    }
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        const auto area = curveScreen.reduced(16.0f);
        g.setColour(lcdText.withMultipliedAlpha(0.14f));
        for (int i = 0; i <= 4; ++i) {
            g.fillRect(area.getX(), area.getY() + area.getHeight() * static_cast<float>(i) / 4.0f, area.getWidth(), 1.0f);
            g.fillRect(area.getX() + area.getWidth() * static_cast<float>(i) / 4.0f, area.getY(), 1.0f, area.getHeight());
        }
        const auto toPoint = [&](double in, double out) {
            return juce::Point<float>(area.getX() + static_cast<float>((in + 1.0) * 0.5) * area.getWidth(),
                                      area.getBottom() - static_cast<float>((std::clamp(out, -1.2, 1.2) + 1.2) / 2.4) * area.getHeight());
        };
        g.setColour(lcdText.withMultipliedAlpha(0.35f));
        const float dashes[]{5.0f, 5.0f};
        g.drawDashedLine({toPoint(-1.0, -1.0), toPoint(1.0, 1.0)}, dashes, 2, 1.0f);
        juce::Path shape;
        for (int i = 0; i <= 200; ++i) {
            const double in = -1.0 + i * 0.01;
            const auto p = toPoint(in, dsp::saturate(curve, in * dsp::dbToGain(driveDb)));
            if (i == 0) shape.startNewSubPath(p); else shape.lineTo(p);
        }
        g.setColour(amber());
        g.strokePath(shape, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved));
    }
    const juce::String heat = "+" + station::decibels(driveDb, 1) + " dB";
    station::write(g, station::capitals(locale::tr(locale::Id::timberHeat)), at(968.0f, 28.0f, 100.0f, 46.0f), 14.0f * s,
                   station::readable(textDim, station::screen()), Justification::centredLeft);
    station::write(g, heat, at(1058.0f, 28.0f, 94.0f, 46.0f), 24.0f * s, amber(), Justification::centredRight, true, 0.0f);
    station::paintWords(g, board, "Timberline", amber(), locale::tr(locale::Id::timberFoot), station::decibels(lineDb, 1) + " dB",
                        locale::tr(locale::Id::stationStockEffect));
}

} // namespace alien::stock::timberline
