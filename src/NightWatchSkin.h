#pragma once
// Night Watch: the Gate's and the Ring Modulator's Field Station face. A night camera on a fence. For the Gate the
// level coming in is drawn against the threshold, with a strip of lock lights under it that is green while the gate
// is open. Original vector artwork.
#include "FieldStation.h"
#include "UiLocale.h"

namespace alien::stock::nightwatch {

inline constexpr int columns = 120, segments = 20, ticksPerColumn = 1;
inline constexpr double floorDb = -80.0;
inline constexpr float openBelowDb = 1.0f;   // turned down by less than this counts as open
inline const juce::Rectangle<float> display{306.0f, 104.0f, 588.0f, 528.0f}, meterScreen{932.0f, 324.0f, 230.0f, 302.0f},
    stateReadout{954.0f, 24.0f, 204.0f, 54.0f}, footArea{40.0f, 660.0f, 520.0f, 36.0f},
    perimeterPlate{18.0f, 98.0f, 270.0f, 542.0f}, lockPlate{912.0f, 98.0f, 270.0f, 176.0f}, meterPlate{912.0f, 284.0f, 270.0f, 356.0f};
inline constexpr float topY = 196.0f, floorY = 524.0f, lockY = 552.0f;

inline double peakDb(float peak) { return peak > 0.0f ? 20.0 * std::log10(static_cast<double>(peak)) : -200.0; }
inline float levelToY(double db) { return floorY + static_cast<float>(juce::jlimit(0.0, 1.0, (db - floorDb) / -floorDb)) * (topY - floorY); }
inline int litSegments(double db) { return juce::jlimit(0, segments, static_cast<int>(std::ceil((db - floorDb) / -floorDb * segments))); }
// A column of the screen: the level coming in and whether the gate was open. A column with no sound is shut.
struct History {
    std::array<float, columns> level{};
    std::array<bool, columns> open{};
    void push(float peak, bool isOpen) {
        std::rotate(level.begin(), level.begin() + 1, level.end());
        std::rotate(open.begin(), open.begin() + 1, open.end());
        level.back() = peak; open.back() = isOpen;
    }
    bool operator==(const History& other) const { return level == other.level && open == other.open; }
};
inline juce::Colour night() { return station::lit(juce::Colour(0xff9fe060).interpolatedWith(ui::colours::accent, 0.15f)); }
inline juce::Colour shut() { return station::lit(ui::colours::danger); }
inline juce::Colour wire() { return station::lit(ui::colours::warning); }

inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using namespace ui::colours;
    using station::Corners;
    station::paintBody(g, effectName, "Night Watch", night());
    station::paintDisplay(g, display, night(), shut(), [] {});
    station::paintPlate(g, station::cut(perimeterPlate, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut(lockPlate, Corners{22.0f, 10.0f, 10.0f, 10.0f}));
    station::paintPlate(g, station::cut(meterPlate, Corners{10.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, locale::tr(locale::Id::gatePerimeter), 38.0f, 123.0f, 258.0f, night());
    station::paintHeading(g, locale::tr(locale::Id::gateLock), 932.0f, 123.0f, 1156.0f, night());
    station::paintHeading(g, locale::tr(locale::Id::gateInOut), 932.0f, 307.0f, 1156.0f, night());
    station::paintReadout(g, meterScreen);
    station::paintReadout(g, stateReadout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f}, {1170.0f, 262.0f},
                                                                              {924.0f, 262.0f}, {1170.0f, 297.0f}, {1170.0f, 628.0f}})
        station::paintScrew(g, x, y);
}

inline void paintLive(juce::Graphics& g, const station::Board& board, const History& history, const std::array<float, 2>& meter, bool open, double thresholdDb) {
    using namespace ui::colours;
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        g.reduceClipRegion(station::cut(display.reduced(8.0f), 22.0f));
        const float left = display.getX() + 30.0f, width = display.getWidth() - 60.0f, pitch = width / static_cast<float>(columns);
        g.setColour(night().withAlpha(0.035f));
        for (float y = display.getY() + 8.0f; y < display.getBottom() - 8.0f; y += 6.0f) g.fillRect(display.getX() + 8.0f, y, display.getWidth() - 16.0f, 2.0f);
        const juce::Point<float> sight(display.getCentreX(), 236.0f);
        g.setColour(night().withAlpha(0.3f));
        g.drawEllipse(juce::Rectangle<float>(68.0f, 68.0f).withCentre(sight), 1.0f);
        for (const auto& d : {juce::Point<float>(1, 0), juce::Point<float>(-1, 0), juce::Point<float>(0, 1), juce::Point<float>(0, -1)})
            g.drawLine({sight + d * 10.0f, sight + d * 50.0f}, 1.0f);
        for (int i = 0; i < columns; ++i) {
            const float y = levelToY(peakDb(history.level[static_cast<std::size_t>(i)]));
            if (y >= floorY - 0.5f) continue;
            g.setColour(night().withAlpha(history.open[static_cast<std::size_t>(i)] ? 0.95f : 0.3f));
            g.fillRect(left + pitch * static_cast<float>(i), y, pitch * 0.68f, floorY - y);
        }
        g.setColour(lineStrong);
        g.fillRect(left, floorY, width, 2.0f);
        const float threshold = levelToY(thresholdDb);
        const float dashes[]{8.0f, 6.0f};
        g.setColour(wire());
        g.drawDashedLine({{left, threshold}, {left + width, threshold}}, dashes, 2, 1.8f);
        const juce::Rectangle<float> label(display.getCentreX() - 110.0f, juce::jlimit(topY - 26.0f, floorY - 26.0f, threshold - 24.0f), 220.0f, 20.0f);
        g.setColour(station::screen().withAlpha(0.88f));
        g.fillRoundedRectangle(label, 4.0f);
        station::write(g, station::capitals(locale::tr(locale::Id::gateThreshold)) + " " + station::decibels(thresholdDb, 0) + " dB",
                       label, 15.0f, wire(), Justification::centred, true);
        for (int i = 0; i < columns; ++i) {
            g.setColour(history.open[static_cast<std::size_t>(i)] ? night() : shut().withAlpha(0.85f));
            g.fillRect(left + pitch * static_cast<float>(i), lockY, pitch + 0.5f, 14.0f);
        }
        station::write(g, station::capitals(locale::tr(locale::Id::gateLockLights)), {left, 584.0f, 220.0f, 22.0f}, 15.0f, station::readable(textDim, station::screen()), Justification::centredLeft);
        const auto colour = open ? night() : shut();
        g.setColour(colour);
        g.fillEllipse(juce::Rectangle<float>(12.0f, 12.0f).withCentre({left + width - 150.0f, 595.0f}));
        station::write(g, station::capitals(locale::tr(open ? locale::Id::gateOpenWords : locale::Id::gateShutWords)), {left + width - 138.0f, 584.0f, 138.0f, 22.0f}, 15.0f, colour, Justification::centredRight, true);
        station::write(g, station::capitals(locale::tr(locale::Id::gateCamera)), {left, 126.0f, 200.0f, 22.0f}, 15.0f, shut(), Justification::centredLeft);
    }
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        const float dashes[]{8.0f, 6.0f};
        const float top = meterScreen.getY() + 16.0f, height = 252.0f, step = height / static_cast<float>(segments);
        for (std::size_t side = 0; side < 2; ++side) {
            const float x = meterScreen.getX() + (side == 0 ? 40.0f : 134.0f);
            const int lit = litSegments(peakDb(meter[side]));
            for (int i = 0; i < segments; ++i) {
                g.setColour(i < lit ? night() : lcdText.withMultipliedAlpha(0.12f));
                g.fillRoundedRectangle(x, top + height - step * static_cast<float>(i + 1), 56.0f, step - 4.0f, 2.0f);
            }
            station::write(g, locale::tr(side == 0 ? locale::Id::gateIn : locale::Id::gateOut), {x, top + height + 4.0f, 56.0f, 18.0f}, 14.0f, lcdText);
        }
        g.setColour(wire());
        const float mark = top + height - height * static_cast<float>((thresholdDb - floorDb) / -floorDb);
        g.drawDashedLine({{meterScreen.getX() + 30.0f, mark}, {meterScreen.getRight() - 30.0f, mark}}, dashes, 2, 1.6f);
    }
    const auto dim = station::readable(textDim, station::screen());
    station::write(g, station::capitals(locale::tr(locale::Id::gateNow)), at(968.0f, 28.0f, 90.0f, 46.0f), 14.0f * s, dim, Justification::centredLeft);
    station::write(g, locale::tr(open ? locale::Id::gateOpen : locale::Id::gateShut), at(1052.0f, 28.0f, 98.0f, 46.0f), 28.0f * s, open ? night() : shut(), Justification::centredRight, true, 0.0f);
    station::paintWords(g, board, "Night Watch", night(), locale::tr(locale::Id::gateFoot), station::decibels(thresholdDb, 0) + " dB",
                        locale::tr(locale::Id::stationStockEffect));
}

// The Ring Modulator: the carrier and your sound as two orbs, the wave leaving it, and how its loudness rises and
// falls over the last couple of seconds.
namespace ring {

inline constexpr int samples = 256, columns = 56;
inline const juce::Rectangle<float> display{306.0f, 104.0f, 588.0f, 528.0f}, waveArea{336.0f, 424.0f, 528.0f, 164.0f},
    toneReadout{954.0f, 24.0f, 204.0f, 54.0f}, footArea{40.0f, 660.0f, 520.0f, 36.0f},
    orbsPlate{18.0f, 98.0f, 270.0f, 542.0f}, skyPlate{912.0f, 98.0f, 270.0f, 176.0f}, beatPlate{912.0f, 284.0f, 270.0f, 356.0f},
    beatScreen{932.0f, 324.0f, 230.0f, 302.0f};
inline const juce::Point<float> carrier{456.0f, 244.0f}, source{736.0f, 214.0f};

struct Picture {
    std::array<float, samples> wave{};
    std::array<float, columns> beat{};
    void push(float peak) { std::rotate(beat.begin(), beat.begin() + 1, beat.end()); beat.back() = peak; }
    bool operator==(const Picture& other) const { return wave == other.wave && beat == other.beat; }
};
inline juce::Colour pink() { return station::lit(juce::Colour(0xffff6f9f).interpolatedWith(ui::colours::accent, 0.1f)); }
inline juce::Colour blue() { return station::lit(juce::Colour(0xff5aa9ff).interpolatedWith(ui::colours::accent, 0.1f)); }
inline juce::String hertz(double hz) { return juce::String(hz, hz < 10.0 ? 2 : hz < 100.0 ? 1 : 0) + " Hz"; }

inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using namespace ui::colours;
    using station::Corners;
    station::paintBody(g, effectName, "Night Watch", pink());
    station::paintDisplay(g, display, pink(), blue(), [] {});
    station::paintPlate(g, station::cut(orbsPlate, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut(skyPlate, Corners{22.0f, 10.0f, 10.0f, 10.0f}));
    station::paintPlate(g, station::cut(beatPlate, Corners{10.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, locale::tr(locale::Id::ringOrbs), 38.0f, 123.0f, 258.0f, pink());
    station::paintHeading(g, locale::tr(locale::Id::ringSky), 932.0f, 123.0f, 1156.0f, pink());
    station::paintHeading(g, locale::tr(locale::Id::ringBeating), 932.0f, 307.0f, 1156.0f, pink());
    station::paintReadout(g, beatScreen);
    station::paintReadout(g, toneReadout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f}, {1170.0f, 262.0f},
                                                                              {924.0f, 262.0f}, {1170.0f, 297.0f}, {1170.0f, 628.0f}})
        station::paintScrew(g, x, y);
}

inline void paintLive(juce::Graphics& g, const station::Board& board, const Picture& picture, double carrierHz) {
    using namespace ui::colours;
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    const float loudest = juce::jlimit(0.0f, 1.0f, picture.beat.back());
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        g.reduceClipRegion(station::cut(display.reduced(8.0f), 22.0f));
        const auto orb = [&](juce::Point<float> centre, juce::Colour colour, float glow, const juce::String& name) {
            for (int i = 2; i <= 9; ++i) {
                g.setColour(colour.withAlpha(0.42f - 0.04f * static_cast<float>(i)));
                g.drawEllipse(juce::Rectangle<float>(64.0f * static_cast<float>(i), 64.0f * static_cast<float>(i)).withCentre(centre), 1.2f);
            }
            g.setColour(colour.withAlpha(0.18f + 0.3f * glow));
            g.fillEllipse(juce::Rectangle<float>(84.0f, 84.0f).withCentre(centre));
            g.setColour(colour.brighter(0.7f));
            g.fillEllipse(juce::Rectangle<float>(42.0f, 42.0f).withCentre(centre));
            station::write(g, name, {centre.x - 110.0f, centre.y + 46.0f, 220.0f, 22.0f}, 16.0f, colour, Justification::centred);
        };
        orb(carrier, pink(), 0.5f, station::capitals(locale::tr(locale::Id::ringOrb)) + " " + hertz(carrierHz));
        orb(source, blue(), std::sqrt(loudest), station::capitals(locale::tr(locale::Id::ringYourSound)));
        station::write(g, station::capitals(locale::tr(locale::Id::ringHear)), {waveArea.getX(), waveArea.getY() - 26.0f, 300.0f, 20.0f}, 15.0f,
                       station::readable(textDim, station::screen()), Justification::centredLeft);
        juce::Path wave;
        for (int i = 0; i < samples; ++i) {
            const float x = waveArea.getX() + waveArea.getWidth() * static_cast<float>(i) / static_cast<float>(samples - 1);
            const float y = waveArea.getCentreY() - juce::jlimit(-1.0f, 1.0f, picture.wave[static_cast<std::size_t>(i)]) * waveArea.getHeight() * 0.5f;
            if (i == 0) wave.startNewSubPath(x, y); else wave.lineTo(x, y);
        }
        g.setGradientFill(juce::ColourGradient(pink(), waveArea.getX(), 0.0f, blue(), waveArea.getRight(), 0.0f, false));
        g.strokePath(wave, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved));
    }
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        const auto area = beatScreen.reduced(16.0f);
        g.setColour(lcdText.withMultipliedAlpha(0.14f));
        for (int i = 0; i <= 4; ++i) g.fillRect(area.getX(), area.getY() + area.getHeight() * static_cast<float>(i) / 4.0f, area.getWidth(), 1.0f);
        const float pitch = area.getWidth() / static_cast<float>(columns);
        g.setColour(pink());
        for (int i = 0; i < columns; ++i) {
            const float half = juce::jlimit(0.0f, 1.0f, picture.beat[static_cast<std::size_t>(i)]) * area.getHeight() * 0.5f;
            g.fillRect(area.getX() + pitch * static_cast<float>(i), area.getCentreY() - std::max(1.0f, half), pitch * 0.7f, std::max(2.0f, half * 2.0f));
        }
    }
    station::write(g, station::capitals(locale::tr(locale::Id::ringOrbTone)), at(968.0f, 28.0f, 90.0f, 46.0f), 14.0f * s,
                   station::readable(textDim, station::screen()), Justification::centredLeft);
    station::write(g, hertz(carrierHz), at(1052.0f, 28.0f, 98.0f, 46.0f), 26.0f * s, pink(), Justification::centredRight, true, 0.0f);
    station::paintWords(g, board, "Night Watch", pink(), locale::tr(locale::Id::ringFoot), hertz(carrierHz), locale::tr(locale::Id::stationStockEffect));
}

} // namespace ring

} // namespace alien::stock::nightwatch
