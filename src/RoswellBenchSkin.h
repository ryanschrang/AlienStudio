#pragma once
// Roswell Bench: the Limiter's Field Station face. A hangar door hangs at the ceiling, the level going out stands
// under it as a row of bars, and what was held back hangs down a second screen. Original vector artwork.
#include "FieldStation.h"
#include "UiLocale.h"

namespace alien::stock::roswellbench {

inline constexpr int columns = 40, ticksPerColumn = 3;              // a tenth of a second each, four seconds across
inline constexpr double floorDb = -48.0, heldFloorDb = 12.0;        // the bottom of the bars, and of the held-back screen
inline constexpr float zeroY = 242.0f, floorY = 590.0f;             // where 0 dB and floorDb are drawn
inline const juce::Rectangle<float> display{306.0f, 104.0f, 588.0f, 528.0f}, heldGraph{932.0f, 144.0f, 230.0f, 476.0f},
    heldReadout{954.0f, 24.0f, 204.0f, 54.0f}, truePeakArea{44.0f, 552.0f, 220.0f, 32.0f}, noteArea{40.0f, 588.0f, 232.0f, 46.0f},
    footArea{40.0f, 660.0f, 520.0f, 36.0f}, doorPlate{18.0f, 98.0f, 270.0f, 542.0f}, heldPlate{912.0f, 98.0f, 270.0f, 542.0f};

// The window's bars: the level and what was held back, a tenth of a second to a column, the newest on the right.
struct History {
    std::array<float, columns> level{}, held{};   // linear peak going out; dB held back
    void push(float peak, float heldDb) {
        std::rotate(level.begin(), level.begin() + 1, level.end());
        std::rotate(held.begin(), held.begin() + 1, held.end());
        level.back() = peak; held.back() = heldDb;
    }
    float newestHeld() const { return held.back(); }
    bool operator==(const History& other) const { return level == other.level && held == other.held; }
};

inline float levelToY(double db) { return floorY + static_cast<float>(juce::jlimit(0.0, 1.0, (db - floorDb) / -floorDb)) * (zeroY - floorY); }
inline double peakDb(float peak) { return peak > 0.0f ? 20.0 * std::log10(static_cast<double>(peak)) : -200.0; }
inline juce::Rectangle<float> column(int i) {
    const float left = display.getX() + 30.0f, pitch = (display.getWidth() - 60.0f) / static_cast<float>(columns);
    return {left + pitch * static_cast<float>(i), zeroY, pitch * 0.72f, floorY - zeroY};
}
inline juce::Colour lamp() { return station::lit(ui::colours::danger); }
inline juce::Colour beam() { return station::lit(ui::colours::accent); }

// Everything that does not move, in board coordinates.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using namespace ui::colours;
    using station::Corners;
    station::paintBody(g, effectName, "Roswell Bench", danger);
    station::paintDisplay(g, display, lamp(), beam(), [] {});
    station::paintPlate(g, station::cut(doorPlate, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut(heldPlate, Corners{22.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, locale::tr(locale::Id::limiterDoor), 38.0f, 123.0f, 258.0f, danger);
    station::paintHeading(g, locale::tr(locale::Id::limiterHeld), 932.0f, 123.0f, 1156.0f, danger);
    station::paintReadout(g, heldGraph);
    station::paintReadout(g, heldReadout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f},
                                                                              {924.0f, 627.0f}, {1170.0f, 627.0f}})
        station::paintScrew(g, x, y);
}

// The parts that move, in window coordinates.
inline void paintLive(juce::Graphics& g, const station::Board& board, const History& history, double ceilingDb, bool truePeak) {
    using namespace ui::colours;
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        g.reduceClipRegion(station::cut(display.reduced(8.0f), 22.0f));
        const float door = levelToY(ceilingDb), left = display.getX() + 8.0f, width = display.getWidth() - 16.0f;
        // the bars, and their reflection on the hangar floor
        for (int i = 0; i < columns; ++i) {
            const auto slot = column(i);
            const float top = levelToY(peakDb(history.level[static_cast<std::size_t>(i)]));
            if (top >= floorY - 0.5f) continue;
            const bool held = history.held[static_cast<std::size_t>(i)] > 0.1f;
            g.setColour(beam().withAlpha(held ? 1.0f : 0.68f));
            g.fillRect(slot.withTop(top));
            g.setColour(beam().withAlpha(0.14f));
            g.fillRect(slot.getX(), floorY + 4.0f, slot.getWidth(), juce::jmin(34.0f, (floorY - top) * 0.12f));
            if (held) {
                g.setColour(lamp());
                g.fillRect(slot.getX(), top, slot.getWidth(), 6.0f);
            }
        }
        g.setColour(lineStrong);
        g.fillRect(left, floorY, width, 2.0f);
        for (const int db : {-12, -24, -36}) {
            const float y = levelToY(db);
            if (y <= door + 14.0f) continue;
            g.setColour(lcdText.withMultipliedAlpha(0.14f));
            g.fillRect(left, y, width, 1.0f);
            g.setColour(station::screen().withAlpha(0.8f));
            g.fillRect(display.getRight() - 74.0f, y - 9.0f, 60.0f, 18.0f);
            station::write(g, juce::String(db) + " dB", {display.getRight() - 74.0f, y - 9.0f, 56.0f, 18.0f}, 13.0f, lcdText, Justification::centredRight);
        }
        // the door: slats from the top of the screen down to the ceiling, with a striped bumper
        const auto slab = juce::Rectangle<float>(left, display.getY() + 8.0f, width, door - display.getY() - 8.0f);
        g.setColour(station::mixed(station::screen(), lamp(), 0.45f));
        g.fillRect(slab);
        g.setColour(station::groove());
        for (float y = slab.getY() + 16.0f; y < slab.getBottom() - 20.0f; y += 16.0f) g.fillRect(left, y, width, 2.0f);
        const auto bumper = slab.withTop(slab.getBottom() - 18.0f);
        g.setColour(station::screen());
        g.fillRect(bumper);
        {
            juce::Graphics::ScopedSaveState stripes(g);
            g.reduceClipRegion(bumper.getSmallestIntegerContainer());
            g.setColour(station::lit(warning));
            for (float x = left - 20.0f; x < left + width; x += 36.0f) {
                juce::Path stripe;
                stripe.addQuadrilateral(x, bumper.getBottom(), x + 18.0f, bumper.getBottom(), x + 36.0f, bumper.getY(), x + 18.0f, bumper.getY());
                g.fillPath(stripe);
            }
        }
        station::write(g, station::capitals(locale::tr(locale::Id::limiterCeiling)) + " " + station::decibels(ceilingDb, 1) + " dB",
                       {left, slab.getY() + 30.0f, width, 44.0f}, 36.0f, station::readable(text, station::mixed(station::screen(), lamp(), 0.45f)),
                       Justification::centred, true, 0.14f);

    }
    {
        // the held-back screen: the same columns hanging from the top, outside the display's clip
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        const auto plot = heldGraph.reduced(14.0f, 16.0f).withTrimmedBottom(26.0f);
        g.setColour(lcdText.withMultipliedAlpha(0.12f));
        for (int i = 0; i <= 4; ++i) {
            g.fillRect(plot.getX(), plot.getY() + plot.getHeight() * static_cast<float>(i) / 4.0f, plot.getWidth(), 1.0f);
            g.fillRect(plot.getX() + plot.getWidth() * static_cast<float>(i) / 4.0f, plot.getY(), 1.0f, plot.getHeight());
        }
        const float pitch = plot.getWidth() / static_cast<float>(columns);
        g.setColour(lamp());
        for (int i = 0; i < columns; ++i) {
            const float part = juce::jlimit(0.0f, 1.0f, history.held[static_cast<std::size_t>(i)] / static_cast<float>(heldFloorDb));
            if (part > 0.0f) g.fillRect(plot.getX() + pitch * static_cast<float>(i), plot.getY(), pitch * 0.72f, plot.getHeight() * part);
        }
        station::write(g, "0 dB", {plot.getX(), plot.getBottom() + 4.0f, 60.0f, 18.0f}, 13.0f, lcdText, Justification::centredLeft);
        station::write(g, station::decibels(-heldFloorDb, 0) + " dB " + juce::String::fromUTF8("\xe2\x86\x93"), {plot.getRight() - 90.0f, plot.getBottom() + 4.0f, 90.0f, 18.0f},
                       13.0f, lcdText, Justification::centredRight);
    }
    const auto dim = station::readable(textDim, station::screen());
    station::write(g, station::capitals(locale::tr(locale::Id::limiterHeld)), at(964.0f, 28.0f, 96.0f, 46.0f), 13.0f * s, dim, Justification::centredLeft);
    station::write(g, station::decibels(-history.newestHeld(), 1) + " dB", at(1056.0f, 28.0f, 96.0f, 46.0f), 24.0f * s, lamp(), Justification::centredRight, true, 0.0f);
    g.setColour(station::readable(textDim, station::plate()));
    g.setFont(station::lettering(13.0f * s, false, 0.02f));
    g.drawFittedText(locale::tr(truePeak ? locale::Id::limiterTrueNote : locale::Id::limiterSampleNote), at(noteArea.getX(), noteArea.getY(), noteArea.getWidth(), noteArea.getHeight()).toNearestInt(),
                     Justification::centred, 3, 0.8f);
    station::paintWords(g, board, "Roswell Bench", danger, locale::tr(locale::Id::limiterFoot), station::decibels(ceilingDb, 1) + " dB",
                        locale::tr(locale::Id::stationStockEffect));
}

} // namespace alien::stock::roswellbench
