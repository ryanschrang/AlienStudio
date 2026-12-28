#pragma once
// Cryptid Cam: Beat Repeat's Field Station face. Sixteen trail camera frames are sixteen steps of the interval; the
// frames the gate covers replay the slice just caught, so the same visitor stands in each. Original vector artwork.
#include "FieldStation.h"
#include "UiLocale.h"

namespace alien::stock::cryptidcam {

inline constexpr int frames = 16;
inline const juce::Rectangle<float> display{306.0f, 104.0f, 588.0f, 528.0f}, repeatScreen{932.0f, 324.0f, 230.0f, 302.0f},
    caughtReadout{954.0f, 24.0f, 204.0f, 54.0f}, footArea{40.0f, 660.0f, 520.0f, 36.0f},
    triggerPlate{18.0f, 98.0f, 270.0f, 542.0f}, filmPlate{912.0f, 98.0f, 270.0f, 176.0f}, repeatPlate{912.0f, 284.0f, 270.0f, 356.0f};

inline juce::Rectangle<float> frameArea(int i) {
    return {324.0f + 139.0f * static_cast<float>(i % 4), 124.0f + 124.0f * static_cast<float>(i / 4), 130.0f, 112.0f};
}
// How many of the sixteen frames the gate covers.
inline int caughtFrames(double gate) { return juce::jlimit(0, frames, juce::roundToInt(gate * frames)); }
inline int frameFor(double progress) { return juce::jlimit(0, frames - 1, static_cast<int>(progress * frames)); }
inline juce::Colour lime() { return station::lit(juce::Colour(0xff9fe060).interpolatedWith(ui::colours::accent, 0.12f)); }
inline juce::Colour amber() { return station::lit(ui::colours::warning); }

// Somebody walking: an original silhouette, not any particular creature.
inline juce::Path visitor(juce::Rectangle<float> r) {
    const auto at = [&](float x, float y) { return juce::Point<float>(r.getX() + x * r.getWidth(), r.getY() + y * r.getHeight()); };
    juce::Path p;
    p.addEllipse(juce::Rectangle<float>(r.getWidth() * 0.26f, r.getHeight() * 0.19f).withCentre(at(0.55f, 0.12f)));
    p.startNewSubPath(at(0.40f, 0.22f));
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{0.68f, 0.24f}, {0.76f, 0.42f}, {0.90f, 0.62f}, {0.78f, 0.66f}, {0.68f, 0.52f},
             {0.66f, 0.66f}, {0.80f, 1.0f}, {0.62f, 1.0f}, {0.52f, 0.74f}, {0.40f, 1.0f}, {0.22f, 1.0f}, {0.38f, 0.62f}, {0.34f, 0.50f},
             {0.20f, 0.72f}, {0.08f, 0.68f}, {0.24f, 0.40f}})
        p.lineTo(at(x, y));
    p.closeSubPath();
    return p;
}

inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using namespace ui::colours;
    using station::Corners;
    station::paintBody(g, effectName, "Cryptid Cam", lime());
    station::paintDisplay(g, display, lime(), amber(), [] {});
    station::paintPlate(g, station::cut(triggerPlate, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut(filmPlate, Corners{22.0f, 10.0f, 10.0f, 10.0f}));
    station::paintPlate(g, station::cut(repeatPlate, Corners{10.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, locale::tr(locale::Id::camTrigger), 38.0f, 123.0f, 258.0f, lime());
    station::paintHeading(g, locale::tr(locale::Id::camFilm), 932.0f, 123.0f, 1156.0f, lime());
    station::paintHeading(g, locale::tr(locale::Id::camRepeats), 932.0f, 307.0f, 1156.0f, lime());
    station::paintReadout(g, repeatScreen);
    station::paintReadout(g, caughtReadout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f}, {1170.0f, 262.0f},
                                                                              {924.0f, 262.0f}, {1170.0f, 297.0f}, {1170.0f, 628.0f}})
        station::paintScrew(g, x, y);
}

// current: the frame the interval is in now, or -1 when no sound is running.
inline void paintLive(juce::Graphics& g, const station::Board& board, int caught, int current) {
    using namespace ui::colours;
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        g.reduceClipRegion(station::cut(display.reduced(8.0f), 22.0f));
        for (int i = 0; i < frames; ++i) {
            const auto r = frameArea(i);
            const bool held = i < caught, now = i == current;
            g.setColour(station::mixed(station::screen(), lime(), held ? 0.16f : 0.05f));
            g.fillRoundedRectangle(r, 6.0f);
            g.setColour(lime().withAlpha(0.12f));
            for (int k = 0; k < 4; ++k)   // the trees behind, the same in a caught frame
                g.fillRect(r.getX() + 12.0f + static_cast<float>(((held ? 0 : i) * 17 + k * 31) % 104), r.getY() + 2.0f, 4.0f + static_cast<float>(k), r.getHeight() - 30.0f);
            if (held) {
                g.setColour(now ? lime().brighter(0.6f) : lime().withAlpha(0.85f));
                g.fillPath(visitor({r.getX() + 42.0f, r.getY() + 14.0f, 46.0f, 68.0f}));
                if (i == 0) station::write(g, station::capitals(locale::tr(locale::Id::camCaught)), r.reduced(8.0f, 4.0f).removeFromBottom(18.0f), 12.0f, lime(), Justification::centredLeft, true);
            }
            g.setColour(amber().withAlpha(held ? 1.0f : 0.55f));
            station::write(g, juce::String(i + 1), r.reduced(8.0f, 4.0f).removeFromBottom(18.0f), 13.0f, amber().withAlpha(held ? 1.0f : 0.55f), Justification::centredRight);
            g.setColour(now ? lime() : (held ? lime().withAlpha(0.5f) : lineStrong.withAlpha(0.6f)));
            g.drawRoundedRectangle(r, 6.0f, now ? 3.0f : 1.4f);
        }
    }
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        station::write(g, ui::utf8("\xc3\x97 ") + juce::String(caught), {repeatScreen.getX(), repeatScreen.getY() + 40.0f, repeatScreen.getWidth(), 100.0f},
                       86.0f, lime(), Justification::centred, true, 0.0f);
        const float left = repeatScreen.getX() + 18.0f, pitch = (repeatScreen.getWidth() - 36.0f) / static_cast<float>(frames);
        for (int i = 0; i < frames; ++i) {
            g.setColour(i == current ? lime().brighter(0.6f) : i < caught ? lime() : lcdText.withMultipliedAlpha(0.14f));
            g.fillRoundedRectangle(left + pitch * static_cast<float>(i), repeatScreen.getY() + 210.0f, pitch - 3.0f, 26.0f, 2.0f);
        }
        station::write(g, caught == 0 ? locale::tr(locale::Id::camNone) : juce::String(caught) + " " + locale::tr(locale::Id::camOfSixteen),
                       {repeatScreen.getX(), repeatScreen.getY() + 254.0f, repeatScreen.getWidth(), 22.0f}, 15.0f, lcdText, Justification::centred);
    }
    const juce::String times = ui::utf8("\xc3\x97 ") + juce::String(caught);
    station::write(g, station::capitals(locale::tr(locale::Id::camCaughtAgain)), at(968.0f, 28.0f, 118.0f, 46.0f), 13.0f * s,
                   station::readable(textDim, station::screen()), Justification::centredLeft);
    station::write(g, times, at(1086.0f, 28.0f, 64.0f, 46.0f), 26.0f * s, lime(), Justification::centredRight, true, 0.0f);
    station::paintWords(g, board, "Cryptid Cam", lime(), locale::tr(locale::Id::camFoot), times, locale::tr(locale::Id::stationStockEffect));
}

} // namespace alien::stock::cryptidcam
