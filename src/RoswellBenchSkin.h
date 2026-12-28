#pragma once
// Roswell Bench: the Field Station faces of the Limiter and the Utility. The Limiter's is a hangar door hanging at
// the ceiling over the level going out; the Utility's is a patch bay cabled to a parked craft (utility_bench, below).
// Original vector artwork.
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


// ---- The Utility -------------------------------------------------------------------------------------------
// Two umbilicals run from a patch bay up to a parked craft and two more run on out of the frame; the switches sit
// under the jacks and a meter each shows what leaves on the left and on the right.
namespace utility_bench {

inline constexpr int segments = 20;
inline constexpr double meterFloorDb = -48.0;
inline const juce::Rectangle<float> meterScreen{932.0f, 144.0f, 230.0f, 476.0f}, levelReadout{954.0f, 24.0f, 204.0f, 54.0f},
    bay{344.0f, 436.0f, 512.0f, 176.0f}, umbilicalPlate{18.0f, 98.0f, 270.0f, 542.0f}, meterPlate{912.0f, 98.0f, 270.0f, 542.0f},
    footArea{40.0f, 660.0f, 520.0f, 36.0f};
inline const std::array<float, 4> jackX{404.0f, 512.0f, 688.0f, 796.0f};
inline constexpr float jackY = 494.0f;
// The switches, left to right: flip left, flip right, mono.
inline juce::Rectangle<float> switchArea(std::size_t i) { return {404.0f + 146.0f * static_cast<float>(i), 550.0f, 100.0f, 38.0f}; }
inline int litSegments(float peak) {
    return juce::jlimit(0, segments, static_cast<int>(std::ceil((peakDb(peak) - meterFloorDb) / -meterFloorDb * segments)));
}
inline juce::Colour amber() { return station::lit(ui::colours::warning); }

// A flat latching button of the patch bay: lit in the lamp's colour while it is on.
class SwitchLook : public juce::LookAndFeel_V4 {
public:
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool over, bool) override {
        const auto r = button.getLocalBounds().toFloat().reduced(2.0f);
        const bool on = button.getToggleState();
        const auto face = on ? amber() : ui::colours::control;
        const float corner = r.getHeight() * 0.18f;
        juce::Path shape;
        shape.addRoundedRectangle(r, corner);
        if (on) station::glow(g, shape, amber(), 0.12f, r.getHeight() * 0.35f);
        g.setColour(over ? face.brighter(0.12f) : face);
        g.fillPath(shape);
        g.setColour(button.hasKeyboardFocus(true) ? ui::colours::accent : ui::colours::lineStrong);
        g.strokePath(shape, juce::PathStrokeType(button.hasKeyboardFocus(true) ? 2.0f : 1.2f));
        station::write(g, station::capitals(button.getButtonText()), r, r.getHeight() * 0.46f,
                       station::readable(on ? juce::Colours::black : ui::colours::text, face), juce::Justification::centred, true, 0.06f);
    }
};

inline void paintCable(juce::Graphics& g, juce::Point<float> from, juce::Point<float> c1, juce::Point<float> c2, juce::Point<float> to, juce::Colour colour) {
    juce::Path p;
    p.startNewSubPath(from);
    p.cubicTo(c1, c2, to);
    station::glow(g, p, colour, 0.08f, 20.0f);
    g.setColour(station::mixed(station::screen(), colour, 0.45f));
    g.strokePath(p, juce::PathStrokeType(9.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(colour);
    g.strokePath(p, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

inline void paintPicture(juce::Graphics& g) {
    using namespace ui::colours;
    juce::Random sky(47);
    for (int i = 0; i < 90; ++i) {
        const float x = display.getX() + sky.nextFloat() * display.getWidth(), y = display.getY() + sky.nextFloat() * 300.0f, r = 0.6f + sky.nextFloat() * 0.9f;
        g.setColour(juce::Colours::white.withAlpha(0.1f + 0.4f * sky.nextFloat()));
        g.fillEllipse(x - r, y - r, 2.0f * r, 2.0f * r);
    }
    juce::Path beamLight;
    beamLight.addQuadrilateral(520.0f, 250.0f, 680.0f, 250.0f, 790.0f, 440.0f, 410.0f, 440.0f);
    g.setColour(beam().withAlpha(0.07f));
    g.fillPath(beamLight);
    // the craft
    juce::Path dome;
    dome.addEllipse(542.0f, 160.0f, 116.0f, 90.0f);
    g.setColour(station::mixed(station::screen(), beam(), 0.3f));
    g.fillPath(dome);
    juce::Path hull;
    hull.addEllipse(444.0f, 190.0f, 312.0f, 62.0f);
    station::glow(g, hull, beam(), 0.06f, 30.0f);
    station::shade(g, hull, lineStrong, station::mixed(surface, juce::Colours::black, 0.3f));
    g.setColour(juce::Colours::black);
    g.strokePath(hull, juce::PathStrokeType(2.0f));
    for (int i = 0; i < 9; ++i) {
        const float x = 476.0f + 31.0f * static_cast<float>(i), y = 228.0f + 8.0f * std::sin(juce::MathConstants<float>::pi * static_cast<float>(i) / 8.0f);
        g.setColour(i % 2 ? amber() : beam());
        g.fillEllipse(x - 4.0f, y - 4.0f, 8.0f, 8.0f);
    }
    station::paintPlate(g, station::cut(bay, station::Corners{14.0f, 14.0f, 22.0f, 22.0f}));
    paintCable(g, {jackX[0], jackY - 16.0f}, {jackX[0], 320.0f}, {566.0f, 340.0f}, {566.0f, 244.0f}, amber());
    paintCable(g, {jackX[1], jackY - 16.0f}, {jackX[1], 340.0f}, {634.0f, 330.0f}, {634.0f, 244.0f}, beam());
    paintCable(g, {jackX[2], jackY - 16.0f}, {jackX[2], 380.0f}, {790.0f, 400.0f}, {900.0f, 368.0f}, amber());
    paintCable(g, {jackX[3], jackY - 16.0f}, {jackX[3], 420.0f}, {850.0f, 440.0f}, {900.0f, 420.0f}, beam());
    for (std::size_t i = 0; i < jackX.size(); ++i) {
        const float x = jackX[i];
        g.setColour(inset);
        g.fillEllipse(x - 24.0f, jackY - 24.0f, 48.0f, 48.0f);
        g.setColour(i % 2 ? beam() : amber());
        g.drawEllipse(x - 22.0f, jackY - 22.0f, 44.0f, 44.0f, 3.0f);
        g.setColour(juce::Colours::black);
        g.fillEllipse(x - 9.0f, jackY - 9.0f, 18.0f, 18.0f);
        g.setColour(control);
        g.fillRoundedRectangle(x - 8.0f, jackY - 32.0f, 16.0f, 26.0f, 3.0f);
    }
}

inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using namespace ui::colours;
    using station::Corners;
    using juce::Justification;
    station::paintBody(g, effectName, "Roswell Bench", warning);
    station::paintDisplay(g, display, amber(), beam(), [&] { paintPicture(g); });
    station::paintPlate(g, station::cut(umbilicalPlate, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut(meterPlate, Corners{22.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, locale::tr(locale::Id::utilityUmbilicals), 38.0f, 123.0f, 258.0f, warning);
    station::paintHeading(g, locale::tr(locale::Id::utilityMeters), 932.0f, 123.0f, 1156.0f, warning);
    station::write(g, station::capitals(locale::tr(locale::Id::utilityCraft)), {344.0f, 126.0f, 300.0f, 22.0f}, 15.0f,
                   station::readable(textDim, station::screen()), Justification::centredLeft, false, 0.1f);
    const std::array<juce::String, 4> names{"IN L", "IN R", "OUT L", "OUT R"};
    for (std::size_t i = 0; i < jackX.size(); ++i)
        station::write(g, names[i], {jackX[i] - 40.0f, jackY + 26.0f, 80.0f, 18.0f}, 14.0f, station::readable(textDim, station::plate()));
    station::paintReadout(g, meterScreen);
    station::paintReadout(g, levelReadout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f},
                                                                              {924.0f, 627.0f}, {1170.0f, 627.0f}})
        station::paintScrew(g, x, y);
}

// `meter` is the peak each side shows now; `level` the higher of them.
inline void paintLive(juce::Graphics& g, const station::Board& board, const std::array<float, 2>& meter, bool mono) {
    using namespace ui::colours;
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        const float top = meterScreen.getY() + 26.0f, height = 406.0f, step = height / static_cast<float>(segments);
        for (std::size_t side = 0; side < 2; ++side) {
            const float x = meterScreen.getX() + (side == 0 ? 40.0f : 134.0f);
            const int lit = litSegments(meter[side]);
            const auto colour = side == 0 ? amber() : beam();
            for (int i = 0; i < segments; ++i) {
                g.setColour(i < lit ? colour : lcdText.withMultipliedAlpha(0.12f));
                g.fillRoundedRectangle(x, top + height - step * static_cast<float>(i + 1), 56.0f, step - 5.0f, 2.0f);
            }
            station::write(g, side == 0 ? "L" : "R", {x, top + height + 8.0f, 56.0f, 18.0f}, 14.0f, lcdText);
        }
    }
    const auto dim = station::readable(textDim, station::screen());
    const float highest = std::max(meter[0], meter[1]);
    station::write(g, station::capitals(locale::tr(locale::Id::utilityLevelOut)), at(968.0f, 28.0f, 90.0f, 46.0f), 14.0f * s, dim, Justification::centredLeft);
    station::write(g, peakDb(highest) < meterFloorDb ? juce::String::fromUTF8("\xe2\x80\x93\xe2\x88\x9e") : station::decibels(peakDb(highest), 1) + " dB",
                   at(1052.0f, 28.0f, 98.0f, 46.0f), 26.0f * s, amber(), Justification::centredRight, true, 0.0f);
    station::paintWords(g, board, "Roswell Bench", warning, locale::tr(locale::Id::utilityFoot), locale::tr(mono ? locale::Id::utilityMono : locale::Id::utilityStereo),
                        locale::tr(locale::Id::stationStockEffect));
}

} // namespace utility_bench

} // namespace alien::stock::roswellbench
