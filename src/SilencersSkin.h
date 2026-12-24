#pragma once
// The Silencers: the Compressor's Field Station face. A figure in a hat whose sunglasses are the input and
// output meters and whose tie lights one stripe per dB held back. Original vector artwork.
#include "FieldStation.h"

namespace alien::stock::silencers {

inline constexpr int stripes = 12;
inline constexpr float needleSweep = 52.0f;   // degrees either side of upright

inline float scaleFor(juce::Rectangle<int> screen) { return station::Board::scaleFor(screen); }
inline juce::Point<int> sizeFor(float scale) { return station::Board::sizeFor(scale); }
inline int litStripes(double heldBackDb) { return juce::jlimit(0, stripes, static_cast<int>(std::floor(heldBackDb + 1.0e-6))); }

// A needle runs from -42 dB at the left stop (0) to +6 dB at the right stop (1); the red part starts near -5 dB.
inline constexpr double quietestDb = -42.0, loudestDb = 6.0;
inline float needleFor(double peak) {
    if (!(peak > 0.0)) return 0.0f;
    return static_cast<float>(juce::jlimit(0.0, 1.0, (20.0 * std::log10(peak) - quietestDb) / (loudestDb - quietestDb)));
}
inline double needleDb(float needle) { return quietestDb + static_cast<double>(needle) * (loudestDb - quietestDb); }

// Places on the board. The figure has its own coordinates, which figure() puts behind the glass.
inline const juce::Rectangle<float> display{306.0f, 104.0f, 588.0f, 528.0f}, curveArea{932.0f, 324.0f, 230.0f, 302.0f}, heldBack{972.0f, 24.0f, 186.0f, 54.0f};
inline juce::AffineTransform figure() { return juce::AffineTransform::scale(0.8f).translated(120.0f, 66.0f); }
inline constexpr float lensX[2]{510.0f, 690.0f}, lensY = 352.0f;
inline juce::Rectangle<float> stripe(int i) { return {574.0f, 550.0f + 12.4f * static_cast<float>(i), 52.0f, 8.0f}; }

inline juce::Path path(const char* svg) { return juce::Drawable::parseSVGPath(svg); }
inline const juce::Path& tiePath() {
    static const auto p = path("M582 520H618L612 546L630 676L600 706L570 676L588 546Z");
    return p;
}
// Light themes use deep colours, which need lifting to look lit on a dark screen.
inline juce::Colour lit(juce::Colour colour) { return station::readable(station::darkTheme() ? colour : colour.withMultipliedBrightness(1.6f), station::screen()); }
inline juce::Colour warm() { return lit(ui::colours::warning); }
inline juce::Colour cool() { return lit(ui::colours::accent); }

// He is lit on a dark screen on every theme: dark themes shade him from their panel colours, light ones from the screen's.
struct Tones {
    juce::Colour suitTop, suitLow, lapel, hatTop, hatLow, band, faceTop, faceLow, shirt, collar, outline;
    static Tones current() {
        using namespace ui::colours;
        if (station::darkTheme())
            return {control, surface, raised, hover, raised, window, control, raised.interpolatedWith(text, 0.24f), text, textDim, lineStrong};
        const auto lift = [](float amount) { return station::mixed(station::screen(), juce::Colours::white, amount); };
        return {lift(0.18f), lift(0.10f), lift(0.14f), lift(0.24f), lift(0.14f), station::screen(), lift(0.20f), lift(0.36f), lift(0.94f), lift(0.72f), lift(0.34f)};
    }
};

inline void paintLens(juce::Graphics& g, float x, const Tones& tone) {
    using namespace ui::colours;
    juce::Path lens;
    lens.startNewSubPath(x - 78.0f, 274.0f);
    lens.lineTo(x + 78.0f, 274.0f);
    lens.cubicTo(x + 80.0f, 330.0f, x + 48.0f, 356.0f, x, 356.0f);
    lens.cubicTo(x - 48.0f, 356.0f, x - 80.0f, 330.0f, x - 78.0f, 274.0f);
    lens.closeSubPath();
    station::glow(g, lens, cool(), 0.055f, 30.0f);
    g.setColour(lcd);
    g.fillPath(lens);
    g.setColour(tone.outline);
    g.strokePath(lens, juce::PathStrokeType(3.0f));
    const auto arc = [&](float from, float to, float width, juce::Colour colour) {
        juce::Path p;
        p.addCentredArc(x, lensY, 54.0f, 54.0f, 0.0f, juce::degreesToRadians(from), juce::degreesToRadians(to), true);
        g.setColour(colour);
        g.strokePath(p, juce::PathStrokeType(width));
    };
    arc(-needleSweep, 24.0f, 3.0f, lcdText.withMultipliedAlpha(0.85f));
    arc(28.0f, needleSweep, 4.5f, station::readable(danger, lcd));
    g.setColour(lcdText.withMultipliedAlpha(0.7f));
    for (int i = 0; i < 7; ++i) {
        const float angle = juce::degreesToRadians(-needleSweep + static_cast<float>(i) * needleSweep / 3.0f);
        const juce::Point<float> centre(x, lensY);
        g.drawLine({centre.getPointOnCircumference(59.0f, angle), centre.getPointOnCircumference(66.0f, angle)}, 2.0f);
    }
}

inline void paintFigure(juce::Graphics& g) {
    const auto tone = Tones::current();
    static const auto coat = path("M300 720C306 610 356 560 440 530L536 488L600 560L664 488L760 530C844 560 894 610 900 720Z");
    static const auto face = path("M468 236H732C738 330 722 392 684 440C656 474 626 494 600 494C574 494 544 474 516 440C478 392 462 330 468 236Z");
    static const auto hat = path("M452 206C456 120 474 84 520 78C560 74 580 92 600 92C620 92 640 74 680 78C726 84 744 120 748 206Z");
    static const auto band = path("M452 206C453 190 454 180 456 168C540 184 660 184 744 168C746 180 747 190 748 206Z");
    static const auto brim = path("M352 214C430 186 770 186 848 214C800 250 690 254 600 254C510 254 400 250 352 214Z");
    static const auto neck = path("M536 488L600 560L664 488L642 466C626 484 614 494 600 494C586 494 574 484 558 466Z");
    static const auto shirt = path("M558 466L526 494L566 556L600 520ZM642 466L674 494L634 556L600 520ZM566 556L600 520L634 556L626 720H574Z");
    static const auto lapelLeft = path("M526 494L470 520L498 580L486 600L574 720L566 556Z");
    static const auto lapelRight = path("M674 494L730 520L702 580L714 600L626 720L634 556Z");
    static const auto nose = path("M600 372V404M590 410Q600 416 610 410"), mouth = path("M566 444H634");
    const auto rim = [&](const juce::Path& p) { return station::twoLamps(p.getBounds(), warm(), cool(), 0.0f); };
    const auto edge = [&](const juce::Path& p) { g.setGradientFill(rim(p)); g.strokePath(p, juce::PathStrokeType(2.5f)); };

    for (int i = 0; i < 9; ++i) {
        g.setColour(tone.outline.withMultipliedAlpha(0.40f - 0.042f * static_cast<float>(i)));
        const float r = 200.0f + 34.0f * static_cast<float>(i);
        g.drawEllipse(600.0f - r, 330.0f - r, 2.0f * r, 2.0f * r, 1.2f);
    }
    for (const auto* p : {&coat, &face, &hat, &brim}) station::glow(g, *p, juce::FillType(rim(*p)), p == &face ? 0.04f : 0.08f, 34.0f);
    station::shade(g, face, tone.faceTop, tone.faceLow);
    station::shade(g, coat, tone.suitTop, tone.suitLow);
    edge(coat);
    g.setColour(tone.collar);
    g.fillPath(neck);
    g.setColour(tone.shirt);
    g.fillPath(shirt);
    for (const auto* p : {&lapelLeft, &lapelRight}) {
        g.setColour(tone.lapel);
        g.fillPath(*p);
        g.setColour(tone.outline);
        g.strokePath(*p, juce::PathStrokeType(1.2f));
    }
    g.setColour(station::screen());
    g.fillPath(tiePath());
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(tiePath());
        g.setColour(tone.suitTop.withMultipliedAlpha(0.8f));
        for (int i = 0; i < stripes; ++i) g.fillRect(stripe(i));
    }
    const juce::PathStrokeType round(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour(tone.shirt.withMultipliedAlpha(0.45f));
    g.strokePath(nose, round);
    g.setColour(tone.shirt.withMultipliedAlpha(0.7f));
    g.strokePath(mouth, round);
    station::shade(g, hat, tone.hatTop, tone.hatLow);
    g.setColour(tone.band);
    g.fillPath(band);
    edge(hat);
    g.setColour(tone.hatLow);
    g.fillPath(brim);
    edge(brim);
    g.setColour(tone.outline);
    g.fillRect(585.0f, 276.5f, 30.0f, 7.0f);
    for (const float x : lensX) paintLens(g, x, tone);
}

// Everything that does not move, in board coordinates.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using namespace ui::colours;
    using station::Corners;
    station::paintBody(g, effectName, "The Silencers", warning);
    station::paintDisplay(g, display, warm(), cool(), [&] {
        g.setGradientFill(juce::ColourGradient(warm().withAlpha(0.28f), 600.0f, 360.0f, warm().withAlpha(0.0f), 600.0f, 700.0f, true));
        g.fillRect(display);
        juce::Random sky(21);
        for (int i = 0; i < 90; ++i) {
            const float x = display.getX() + sky.nextFloat() * display.getWidth(), y = display.getY() + sky.nextFloat() * 340.0f, r = 0.6f + sky.nextFloat() * 0.9f;
            g.setColour(juce::Colours::white.withAlpha(0.12f + 0.5f * sky.nextFloat()));
            g.fillEllipse(x - r, y - r, 2.0f * r, 2.0f * r);
        }
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(figure());
        paintFigure(g);
    });
    station::paintPlate(g, station::cut({18.0f, 98.0f, 270.0f, 542.0f}, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut({912.0f, 98.0f, 270.0f, 176.0f}, Corners{22.0f, 10.0f, 10.0f, 10.0f}));
    station::paintPlate(g, station::cut({912.0f, 284.0f, 270.0f, 356.0f}, Corners{10.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, "Detector", 38.0f, 123.0f, 258.0f, warning);
    station::paintHeading(g, "Output", 940.0f, 123.0f, 1156.0f, warning);
    station::paintHeading(g, "In and out", 932.0f, 307.0f, 1156.0f, warning);
    g.setColour(station::groove());
    g.fillRect(36.0f, 370.0f, 234.0f, 2.0f);
    g.setColour(station::sheen(0.07f));
    g.fillRect(36.0f, 372.0f, 234.0f, 1.0f);
    station::paintReadout(g, curveArea);
    station::paintReadout(g, heldBack, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f}, {1170.0f, 262.0f},
                                                                              {924.0f, 262.0f}, {1170.0f, 297.0f}, {1170.0f, 628.0f}})
        station::paintScrew(g, x, y);
}

// The parts that move: `needle` 0..1 per lens (in, out), the dB held back and the threshold. In window coordinates.
inline void paintLive(juce::Graphics& g, const station::Board& board, const std::array<float, 2>& needle, double heldBackDb, double thresholdDb) {
    using namespace ui::colours;
    using juce::Justification;
    const float s = board.scale;
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(figure().followedBy(board.transform()));
        for (std::size_t i = 0; i < needle.size(); ++i) {
            const juce::Point<float> pivot(lensX[i], lensY);
            const float angle = juce::degreesToRadians(needleSweep * (2.0f * needle[i] - 1.0f));
            juce::Path p;
            p.startNewSubPath(pivot.getPointOnCircumference(24.0f, angle));
            p.lineTo(pivot.getPointOnCircumference(57.0f, angle));
            g.setColour(station::readable(text, lcd));
            g.strokePath(p, juce::PathStrokeType(3.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        const int lit = litStripes(heldBackDb);
        const float part = static_cast<float>(heldBackDb - std::floor(heldBackDb));   // the next stripe fades in
        g.reduceClipRegion(tiePath());
        for (int i = 0; i < juce::jmin(stripes, lit + 1); ++i) {
            const float strength = i < lit ? 1.0f : part;
            g.setColour(warm().withMultipliedAlpha(0.28f * strength));
            g.fillRect(stripe(i).expanded(0.0f, 2.2f));
            g.setColour(warm().withMultipliedAlpha(strength));
            g.fillRect(stripe(i));
        }
    }
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    for (int i = 0; i < 2; ++i)
        station::write(g, i == 0 ? "IN" : "OUT", at(lensX[i] * 0.8f + 120.0f - 30.0f, 331.0f, 60.0f, 16.0f), 13.0f * s, lcdText, Justification::centred, true);
    const auto dim = station::readable(textDim, station::screen());
    station::write(g, "HELD", at(986.0f, 31.0f, 60.0f, 20.0f), 15.0f * s, dim, Justification::centredLeft);
    station::write(g, "BACK", at(986.0f, 50.0f, 60.0f, 20.0f), 15.0f * s, dim, Justification::centredLeft);
    station::write(g, station::decibels(-heldBackDb, 1) + " dB", at(1030.0f, 28.0f, 118.0f, 46.0f), 31.0f * s, warm(), Justification::centredRight, true, 0.0f);
    station::write(g, "ALIEN STUDIO", at(116.0f, 30.0f, 220.0f, 22.0f), 19.0f * s, text, Justification::centredLeft, false, 0.12f);
    station::write(g, "STOCK EFFECT", at(116.0f, 52.0f, 220.0f, 18.0f), 15.0f * s, textDim, Justification::centredLeft, false, 0.12f);
    station::write(g, "THE SILENCERS", at(450.0f, 63.0f, 300.0f, 20.0f), 17.0f * s, station::readable(warning, station::plate()), Justification::centred, false, 0.24f);
    const auto note = station::lettering(18.0f * s, false, 0.1f);
    const juce::String words("YOU HEARD NOTHING ABOVE");
    station::write(g, words, at(82.0f, 666.0f, 340.0f, 24.0f), 18.0f * s, text, Justification::centredLeft, false, 0.1f);
    station::write(g, station::decibels(thresholdDb, 1) + " dB", at(94.0f, 666.0f, 140.0f, 24.0f).translated(juce::GlyphArrangement::getStringWidth(note, words), 0.0f), 19.0f * s,
                   station::readable(warning, station::plate()), Justification::centredLeft, true, 0.02f);
}

} // namespace alien::stock::silencers
