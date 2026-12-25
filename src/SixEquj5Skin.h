#pragma once
// 6EQUJ5: the EQ's Field Station face, after the printout of the 1977 Wow! signal. The EQ's response runs over a sheet
// of faint figures, and 6EQUJ5 is written, and circled by hand, under the band that boosts most. Original vector artwork.
#include "FieldStation.h"
#include "StockDsp.h"

namespace alien::stock::sixequj5 {

// ---- What is marked ----------------------------------------------------------------------
struct Signal { int band{-1}; double hz{}, db{}; };   // no band: nothing is boosted
// The band with the biggest boost; of equal ones the lowest. A boost that reads 0.0 dB is none.
inline Signal signalIn(const dsp::ParametricEq::Settings& settings) {
    Signal found{-1, 0.0, 0.05};
    for (int b = 0; b < dsp::ParametricEq::bandCount; ++b)
        if (const auto& band = settings.band[static_cast<std::size_t>(b)]; band.gainDb > found.db) found = {b, band.frequency, band.gainDb};
    return found.band < 0 ? Signal{} : found;
}
// How brightly it glows, 0..1.
inline float strengthFor(double db) { return static_cast<float>(juce::jlimit(0.0, 1.0, 0.3 + 0.7 * db / 12.0)); }

// ---- Places on the board --------------------------------------------------------------------
inline const juce::Rectangle<float> display{28.0f, 104.0f, 1144.0f, 366.0f}, glass = display.reduced(8.0f), plot{92.0f, 126.0f, 1044.0f, 306.0f}, topGain{972.0f, 24.0f, 186.0f, 54.0f};
struct Group { int first, count; const char* name; };   // the knobs of one plate, in the order of the EQ's settings
inline constexpr std::array<Group, 5> groups{{{0, 2, "Low shelf"}, {2, 3, "Low mid"}, {5, 3, "High mid"}, {8, 2, "High shelf"}, {10, 1, "Output"}}};
inline const std::array<juce::Rectangle<float>, 2> topWordAreas{juce::Rectangle<float>{986.0f, 31.0f, 60.0f, 20.0f}, juce::Rectangle<float>{986.0f, 50.0f, 60.0f, 20.0f}};
inline constexpr std::array<const char*, 2> topWords{"TOP", "GAIN"};
inline constexpr float topWordSize = 15.0f;
inline constexpr float cell = 1132.0f / 11.0f, plateTop = 484.0f;
inline float knobX(int knob, int group) { return 18.0f + 8.0f * static_cast<float>(group) + cell * static_cast<float>(knob); }
inline juce::Rectangle<float> plate(std::size_t group) {
    return {knobX(groups[group].first, static_cast<int>(group)), plateTop, cell * static_cast<float>(groups[group].count), 156.0f};
}

// The theme's own colours, low to high. light() is the same colour as lamp light on the screen.
inline juce::Colour bandColour(int band) {
    const std::array<juce::Colour, 4> colours{ui::colours::danger, ui::colours::warning, ui::colours::accent, ui::colours::solo};
    return colours[static_cast<std::size_t>(band)];
}
inline juce::Colour light(int band) { return station::lit(bandColour(band)); }
inline juce::Colour lamp() { return station::lit(ui::colours::accent); }
inline juce::Rectangle<float> around(juce::Point<float> centre, float radius) { return juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(centre); }

// ---- The pen loop ------------------------------------------------------------------------------
inline constexpr float beadSize = 12.5f;
// The room for the six characters under a handle: longer the higher the handle is. `scale` is the board's.
inline juce::Rectangle<float> loopFor(juce::Rectangle<float> area, juce::Point<float> handle, float scale) {
    const float top = handle.y + 18.0f * scale, height = juce::jmin(area.getBottom() - 4.0f * scale - top, 208.0f * scale);
    return juce::Rectangle<float>((26.0f + 0.13f * height / scale) * scale, height).withCentre({handle.x, top + height * 0.5f});
}
inline float letterPitch(juce::Rectangle<float> loop, float scale) { return (loop.getHeight() - 16.0f * scale) / 6.0f; }
// Once round and a little further, a touch wider at the end than at the start, as a pen goes.
inline juce::Path penLoop(juce::Rectangle<float> r) {
    juce::Path p;
    const auto rounded = [](float v) { return std::copysign(std::pow(std::abs(v), 0.72f), v); };   // straighter sides than an ellipse
    for (int i = 0; i <= 80; ++i) {
        const float turn = -0.05f + 1.13f * static_cast<float>(i) / 80.0f, angle = juce::MathConstants<float>::twoPi * turn;
        const float reach = 0.95f + 0.05f * turn, lean = 0.035f * std::sin(2.0f * angle + 0.7f);
        const juce::Point<float> at(r.getCentreX() + r.getWidth() * 0.5f * (rounded(std::sin(angle)) * reach + lean),
                                    r.getCentreY() - r.getHeight() * 0.5f * rounded(std::cos(angle)) * reach);
        if (i == 0) p.startNewSubPath(at); else p.lineTo(at);
    }
    return p;
}

// ---- The still picture ----------------------------------------------------------------------------
// The printout: one figure for how strong each reading was, most of them blank or low. It is only paper.
inline void paintPrintout(juce::Graphics& g) {
    juce::Random random(1977);
    g.setFont(ui::monoFont(15.0f));
    for (float y = glass.getY() + 6.0f; y < plot.getBottom() - 14.0f; y += 19.0f)
        for (float x = plot.getX() + 2.0f; x < plot.getRight() - 14.0f; x += 19.0f) {   // the scales keep their margin
            const float reading = random.nextFloat(), ink = random.nextFloat();
            if (reading < 0.56f) continue;
            g.setColour(juce::Colours::white.withAlpha(0.09f + 0.09f * ink));
            g.drawText(reading < 0.82f ? "1" : reading < 0.94f ? "2" : reading < 0.98f ? "3" : "4", juce::Rectangle<float>(x, y, 19.0f, 19.0f), juce::Justification::centred, false);
        }
}
inline void paintGrid(juce::Graphics& g, float (*xOf)(double, float), float (*yOf)(double, float)) {
    g.setColour(juce::Colours::white.withAlpha(0.13f));
    for (const double hz : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) g.fillRect(plot.getX() + xOf(hz, plot.getWidth()) - 0.6f, plot.getY(), 1.2f, plot.getHeight());
    for (const double db : {-12.0, -6.0, 6.0, 12.0}) g.fillRect(plot.getX(), plot.getY() + yOf(db, plot.getHeight()) - 0.6f, plot.getWidth(), 1.2f);
    const float dashes[]{6.0f, 5.0f};
    g.setColour(juce::Colours::white.withAlpha(0.4f));
    g.drawDashedLine({plot.getX(), plot.getCentreY(), plot.getRight(), plot.getCentreY()}, dashes, 2, 1.4f);
}

// A numbered bead: the same one marks a band's handle on the curve and its knobs.
inline void paintBead(juce::Graphics& g, juce::Point<float> centre, float radius, int band, bool held) {
    juce::Path bead;
    bead.addEllipse(around(centre, radius));
    station::glow(g, bead, light(band), held ? 0.16f : 0.07f, radius * 1.5f);
    station::shade(g, bead, station::mixed(light(band), juce::Colours::white, held ? 0.45f : 0.2f), light(band));
    g.setColour(station::screen());
    g.strokePath(bead, juce::PathStrokeType(radius * 0.14f));
    station::write(g, juce::String(band + 1), around(centre, radius), radius * 1.5f, station::screen(), juce::Justification::centred, true, 0.0f);
}

// Everything that does not move, in board coordinates. `xOf` and `yOf` place a frequency and a gain on a width and a height.
inline void paintStill(juce::Graphics& g, const juce::String& effectName, float (*xOf)(double, float), float (*yOf)(double, float)) {
    using station::Corners;
    station::paintBody(g, effectName, "6EQUJ5", ui::colours::accent);
    station::paintDisplay(g, display, lamp(), lamp(), [&] {
        g.setGradientFill(juce::ColourGradient(lamp().withAlpha(0.10f), 600.0f, glass.getBottom(), lamp().withAlpha(0.0f), 600.0f, glass.getY(), false));
        g.fillRect(glass);
        paintPrintout(g);
        paintGrid(g, xOf, yOf);
    });
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const auto r = plate(i);
        const bool first = i == 0, last = i + 1 == groups.size(), band = !last;
        station::paintPlate(g, station::cut(r, Corners{10.0f, 10.0f, last ? 22.0f : 10.0f, first ? 22.0f : 10.0f}));
        if (band) paintBead(g, {r.getX() + 24.0f, r.getY() + 19.0f}, 9.0f, static_cast<int>(i), false);
        station::paintHeading(g, groups[i].name, r.getX() + (band ? 42.0f : 16.0f), r.getY() + 19.0f, groups[i].count > 2 ? r.getRight() - 28.0f : 0.0f, band ? bandColour(static_cast<int>(i)) : ui::colours::textDim);
        if (band) station::paintScrew(g, r.getRight() - 14.0f, r.getY() + 14.0f);
    }
    station::paintReadout(g, topGain, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
}

// ---- What moves -----------------------------------------------------------------------------------
// The scales, the mark and the curve, on a screen whose plot is `area`. `response` runs from the left of the plot to its right.
struct Live {
    juce::Rectangle<float> area;
    float scale{1.0f};
    juce::Path response;
    std::array<juce::Point<float>, 4> handles{};
    Signal signal;
    int held{-1};                 // the band being dragged
    juce::String heldHz, heldDb;
};

inline void paintSignal(juce::Graphics& g, const Live& live) {
    const float s = live.scale, strength = strengthFor(live.signal.db);
    const auto colour = light(live.signal.band);
    const auto loop = loopFor(live.area, live.handles[static_cast<std::size_t>(live.signal.band)], s);
    // The glow: a tall soft oval.
    const float across = loop.getWidth() * 2.1f, tall = (loop.getHeight() * 0.5f + 70.0f * s) / across;
    juce::ColourGradient halo(colour.withAlpha(0.42f * strength), 0.0f, 0.0f, colour.withAlpha(0.0f), across, 0.0f, true);
    halo.addColour(0.45, colour.withAlpha(0.17f * strength));
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(juce::AffineTransform::scale(1.0f, tall).translated(loop.getCentre()));
        g.setGradientFill(halo);
        g.fillEllipse(around({}, across));
    }
    const auto pen = penLoop(loop);
    g.setColour(station::mixed(station::screen(), colour, 0.12f).withAlpha(0.88f));
    g.fillPath(pen);
    const float pitch = letterPitch(loop, s);
    g.setFont(ui::monoFont(pitch * 1.06f, true));
    g.setColour(station::mixed(colour, juce::Colours::white, 0.45f).withAlpha(0.55f + 0.45f * strength));
    for (int i = 0; i < 6; ++i)
        g.drawText(juce::String("6EQUJ5").substring(i, i + 1), juce::Rectangle<float>(loop.getX(), loop.getY() + 8.0f * s + pitch * static_cast<float>(i), loop.getWidth(), pitch), juce::Justification::centred, false);
    station::glow(g, pen, colour, 0.05f * strength, 14.0f * s);
    g.setColour(colour.withAlpha(0.6f + 0.4f * strength));
    g.strokePath(pen, juce::PathStrokeType(juce::jmax(1.4f, 2.4f * s), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// In the coordinates of the component that covers the glass.
inline void paintLive(juce::Graphics& g, juce::Rectangle<float> screen, const Live& live, float (*xOf)(double, float), float (*yOf)(double, float)) {
    using juce::Justification;
    const auto& area = live.area;
    const float s = live.scale;
    g.reduceClipRegion(station::cut(screen, 22.0f * s));   // the glass has cut corners
    if (live.signal.band >= 0) paintSignal(g, live);

    const auto ink = station::readable(ui::colours::textDim, station::screen());
    for (const double hz : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0})
        station::write(g, hz >= 1000.0 ? juce::String(juce::roundToInt(hz / 1000.0)) + "k" : juce::String(juce::roundToInt(hz)),
                       juce::Rectangle<float>(60.0f, 18.0f).withCentre({area.getX() / s + xOf(hz, area.getWidth()) / s, area.getBottom() / s + 13.0f}) * s, 14.5f * s, ink, Justification::centred, false, 0.02f);
    for (const double db : {-12.0, -6.0, 0.0, 6.0, 12.0})
        station::write(g, (db > 0.0 ? "+" : "") + station::decibels(db, 0),
                       juce::Rectangle<float>(area.getX() / s - 50.0f, (area.getY() + yOf(db, area.getHeight())) / s - 9.0f, 42.0f, 18.0f) * s, 14.5f * s, ink, Justification::centredRight, false, 0.02f);

    juce::Path body(live.response);
    body.lineTo(area.getRight(), area.getCentreY());
    body.lineTo(area.getX(), area.getCentreY());
    body.closeSubPath();
    g.setColour(lamp().withAlpha(0.17f));
    g.fillPath(body);
    station::glow(g, live.response, lamp(), 0.055f, 20.0f * s);
    g.setColour(lamp());
    g.strokePath(live.response, juce::PathStrokeType(juce::jmax(1.8f, 3.2f * s), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    for (int b = 0; b < 4; ++b) if (b != live.held) paintBead(g, live.handles[static_cast<std::size_t>(b)], beadSize * s, b, false);
    if (live.held < 0) return;

    // The band being dragged is on top, with its values beside it.
    const auto handle = live.handles[static_cast<std::size_t>(live.held)];
    paintBead(g, handle, beadSize * s, live.held, true);
    const juce::Rectangle<float> size(122.0f * s, 54.0f * s);
    const bool onLeft = handle.x + 46.0f * s + size.getWidth() > area.getRight();
    const auto box = size.withPosition(onLeft ? handle.x - 46.0f * s - size.getWidth() : handle.x + 46.0f * s,
                                       juce::jlimit(area.getY(), area.getBottom() - size.getHeight(), handle.y - size.getHeight() * 0.5f));
    station::paintReadout(g, box, 8.0f * s);
    station::write(g, live.heldHz, box.withHeight(box.getHeight() * 0.5f).translated(0.0f, 3.0f * s), 18.0f * s, station::readable(ui::colours::lcdText, ui::colours::lcd), Justification::centred, true, 0.02f);
    station::write(g, live.heldDb, box.withTrimmedTop(box.getHeight() * 0.5f).translated(0.0f, -3.0f * s), 18.0f * s, light(live.held), Justification::centred, true, 0.02f);
}

// The words round the screen, in window coordinates.
inline void paintWords(juce::Graphics& g, const station::Board& board, const Signal& signal, const juce::String& frequency) {
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](float x, float y, float w, float h) { return juce::Rectangle<float>(x, y, w, h) * s; };
    const bool heard = signal.band >= 0;
    const auto dim = station::readable(ui::colours::textDim, station::screen());
    for (std::size_t i = 0; i < topWords.size(); ++i) station::write(g, topWords[i], topWordAreas[i] * s, topWordSize * s, dim, Justification::centredLeft);
    station::write(g, (heard ? "+" + station::decibels(signal.db, 1) : juce::String("0.0")) + " dB", at(1030.0f, 28.0f, 118.0f, 46.0f), 31.0f * s, heard ? light(signal.band) : dim, Justification::centredRight, true, 0.0f);
    station::paintWords(g, board, "6EQUJ5", ui::colours::accent, heard ? "The signal came from" : "No signal tonight", frequency);
}

} // namespace alien::stock::sixequj5
