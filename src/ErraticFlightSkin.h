#pragma once
// Erratic Flight: the Auto Pan's Field Station face. A saucer seen from above flies to the side that is louder, and
// leaves a trail that is wider where the sound is louder. A second screen shows the left and right levels over one sweep.
// Original vector artwork.
#include "FieldStation.h"
#include "StockDsp.h"

namespace alien::stock::erraticflight {

using Settings = dsp::AutoPan::Settings;   // rate (Hz), depth (0..1), phase between the sides (degrees), mix (0..1) and shape
using Shape = dsp::AutoPan::Shape;
// As the effect takes them.
inline Settings tidy(Settings s) {
    s.rateHz = std::clamp(s.rateHz, 0.05, 10.0); s.depth = std::clamp(s.depth, 0.0, 1.0);
    s.phaseDegrees = std::clamp(s.phaseDegrees, 0.0, 180.0); s.mix = std::clamp(s.mix, 0.0, 1.0);
    return s;
}
inline bool same(const Settings& a, const Settings& b) {
    return a.rateHz == b.rateHz && a.depth == b.depth && a.phaseDegrees == b.phaseDegrees && a.mix == b.mix && a.shape == b.shape;
}

// ---- What the effect does to each side ------------------------------------------------------------------
// `phase` counts sweeps: 0.25 is a quarter of the way through one.
inline double swing(Shape shape, double phase) {
    const double wrapped = phase - std::floor(phase);
    if (shape == Shape::triangle) return wrapped < 0.5 ? 4.0 * wrapped - 1.0 : 3.0 - 4.0 * wrapped;
    return std::sin(2.0 * dsp::pi * wrapped);
}
struct Gains { double left{1.0}, right{1.0}; };   // 1 leaves a side as loud as it was, 0 silences it
inline Gains gains(const Settings& settings, double phase) {
    const auto s = tidy(settings);
    const auto side = [&](double at) { return 1.0 - s.mix + s.mix * (1.0 - s.depth + s.depth * (0.5 + 0.5 * swing(s.shape, at))); };
    return {side(phase), side(phase + s.phaseDegrees / 360.0)};
}
// Which side is louder, and by how much: -1 is the left alone, 0 both alike, 1 the right alone.
inline double balance(Gains g) {
    const double both = g.left + g.right;
    return both > 1.0e-9 ? (g.right - g.left) / both : 0.0;
}
inline double level(Gains g) { return 0.5 * (g.left + g.right); }
// The farthest to one side it gets in a sweep. It gets as far to the other.
inline double reach(const Settings& s) {
    double farthest = 0.0;
    for (int i = 0; i < 2880; ++i) farthest = std::max(farthest, std::abs(balance(gains(s, static_cast<double>(i) / 2880.0))));
    return farthest;
}

// ---- The figures ---------------------------------------------------------------------------------------
inline double sweepSeconds(double rateHz) { return 1.0 / std::clamp(rateHz, 0.05, 10.0); }
inline juce::String sweepText(double rateHz) {
    const double seconds = sweepSeconds(rateHz);
    return juce::String(seconds, seconds < 9.995 ? 2 : 1) + " s";
}
inline juce::String reachText(double reach) { return juce::String(juce::roundToInt(reach * 100.0)) + " % each way"; }

// ---- Places on the board ---------------------------------------------------------------------------------
inline const juce::Rectangle<float> display{28.0f, 104.0f, 720.0f, 534.0f}, sky = display.reduced(8.0f), waveDisplay{776.0f, 104.0f, 396.0f, 172.0f}, plot{800.0f, 150.0f, 348.0f, 104.0f},
    readout{972.0f, 24.0f, 186.0f, 54.0f}, sweepWordArea{983.0f, 40.0f, 75.0f, 22.0f}, sweepArea{1059.0f, 28.0f, 91.0f, 46.0f}, hintArea{980.0f, 536.0f, 186.0f, 52.0f},
    shapeWordArea{790.0f, 508.0f, 80.0f, 20.0f};
// The track: its middle, how far the edges are from it, the saucer's height on the screen and the height of one sweep.
inline constexpr float trackCentre = 388.0f, trackSpan = 250.0f, saucerY = 392.0f, saucerRadius = 44.0f, sweepHeight = 230.0f;
inline constexpr float sweepSize = 25.0f, wordSize = 15.0f, hintSize = 16.5f, keySize = 15.0f;
struct Word { const char* text; juce::Rectangle<float> area; bool onMetal; bool fromRight; };
inline const std::array<Word, 7> words{{
    {"LEFT", {86.0f, 124.0f, 70.0f, 18.0f}, false, false}, {"RIGHT", {620.0f, 124.0f, 70.0f, 18.0f}, false, true},
    {"ONE SWEEP", {812.0f, 125.0f, 136.0f, 18.0f}, false, false}, {"LEFT", {984.0f, 125.0f, 56.0f, 18.0f}, false, false}, {"RIGHT", {1080.0f, 125.0f, 72.0f, 18.0f}, false, false},
    {"SWEEP", sweepWordArea, false, false}, {"SHAPE", shapeWordArea, true, false}}};
inline constexpr std::array<const char*, 2> hint{"A wide trail is loud,", "a thin one is quiet."};
inline const juce::String note{"It strays"};
inline juce::Rectangle<float> key(int shape) { return {786.0f, 532.0f + 48.0f * static_cast<float>(shape), 180.0f, 40.0f}; }
inline juce::Rectangle<float> keyWordArea(int shape) { return key(shape).withTrimmedLeft(52.0f).withTrimmedRight(26.0f); }

inline juce::Point<float> saucerPlace(const Settings& s, double phase) { return {trackCentre + trackSpan * static_cast<float>(balance(gains(s, phase))), saucerY}; }
inline float trailWidth(double level) { return 5.0f + 24.0f * static_cast<float>(std::clamp(level, 0.0, 1.0)); }

// ---- Colour ------------------------------------------------------------------------------------------------
inline juce::Colour lamp() { return station::readable(ui::colours::accent, station::plate()); }
inline juce::Colour light() { return station::lit(ui::colours::accent); }   // the trail and the left side
inline juce::Colour cool() { return station::lit(ui::colours::solo); }      // the right side
inline juce::Colour keyFill(bool on) {
    const auto dark = station::mixed(ui::colours::lcd, station::screen(), 0.3f);
    return on ? station::mixed(dark, light(), 0.2f) : dark;
}
inline juce::Colour keyText(bool on) { return station::readable(on ? station::mixed(light(), juce::Colours::white, 0.5f) : ui::colours::textDim, keyFill(on)); }

// ---- The still pictures --------------------------------------------------------------------------------------
// Everything that does not move, in board coordinates.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using station::Corners;
    station::paintBody(g, effectName, "Erratic Flight", lamp());
    station::paintDisplay(g, display, light(), cool(), [&] {
        g.setGradientFill(juce::ColourGradient(light().withAlpha(0.07f), trackCentre, saucerY, light().withAlpha(0.0f), trackCentre + 400.0f, saucerY, true));
        g.fillRect(sky);
        for (const auto& [side, alpha] : {std::pair{-1.0f, 0.14f}, std::pair{-0.5f, 0.05f}, std::pair{0.5f, 0.05f}, std::pair{1.0f, 0.14f}}) {
            g.setColour(juce::Colours::white.withAlpha(alpha));
            g.fillRect(trackCentre + trackSpan * side - 0.6f, sky.getY(), 1.2f, sky.getHeight());
        }
        g.setColour(juce::Colours::white.withAlpha(0.20f));   // the middle: both sides as loud as each other
        for (float y = sky.getY() + 4.0f; y < sky.getBottom(); y += 14.0f) g.fillRect(trackCentre - 0.7f, y, 1.4f, 7.0f);
    });
    station::paintDisplay(g, waveDisplay, light(), cool(), [&] {
        for (const auto& [part, alpha] : {std::pair{0.0f, 0.16f}, std::pair{0.5f, 0.07f}, std::pair{1.0f, 0.16f}}) {   // silent, half and full level
            g.setColour(juce::Colours::white.withAlpha(alpha));
            g.fillRect(plot.getX(), plot.getBottom() - plot.getHeight() * part - 0.6f, plot.getWidth(), 1.2f);
        }
    });
    station::paintPlate(g, station::cut({766.0f, 294.0f, 416.0f, 346.0f}, Corners{10.0f, 10.0f, 22.0f, 10.0f}));
    station::paintHeading(g, "Flight plan", 794.0f, 319.0f, 1150.0f, lamp());
    g.setColour(station::groove());
    g.fillRect(784.0f, 496.0f, 380.0f, 2.0f);
    g.setColour(station::sheen(0.07f));
    g.fillRect(784.0f, 498.0f, 380.0f, 1.0f);
    station::paintReadout(g, readout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{1170.0f, 307.0f}, {1168.0f, 626.0f}}) station::paintScrew(g, x, y);
}

// ---- What moves, in board coordinates -----------------------------------------------------------------------------
// The saucer from above: a round hull, a ring of lights that turns as it flies, and the dome in the middle.
inline void paintSaucer(juce::Graphics& g, juce::Point<float> centre, double phase, double loudness) {
    const float r = saucerRadius, lit = static_cast<float>(std::clamp(loudness, 0.0, 1.0));
    const auto disc = [&](float radius) { return juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(centre); };
    g.setGradientFill(juce::ColourGradient(light().withAlpha(0.10f + 0.22f * lit), centre.x, centre.y, light().withAlpha(0.0f), centre.x + 2.2f * r, centre.y, true));
    g.fillEllipse(disc(2.2f * r));
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillEllipse(disc(r).translated(0.0f, 4.0f));
    const auto bright = station::mixed(ui::colours::lineStrong, juce::Colours::white, 0.45f), deep = station::mixed(ui::colours::surface, juce::Colours::black, 0.5f);
    g.setGradientFill(juce::ColourGradient(bright, centre.x - 0.35f * r, centre.y - 0.45f * r, deep, centre.x + 0.7f * r, centre.y + 0.9f * r, true));
    g.fillEllipse(disc(r));
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawEllipse(disc(r), 1.8f);
    g.setColour(juce::Colours::white.withAlpha(0.30f));
    g.drawEllipse(disc(0.95f * r), 1.0f);
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.drawEllipse(disc(0.56f * r), 1.2f);
    const float turn = juce::MathConstants<float>::halfPi * static_cast<float>(phase - std::floor(phase));   // a quarter turn each sweep: the eight lights end where they began
    const auto lightColour = station::mixed(light(), juce::Colours::white, 0.55f);
    for (int i = 0; i < 8; ++i) {
        const float angle = turn + juce::MathConstants<float>::twoPi * static_cast<float>(i) / 8.0f;
        const auto at = centre.getPointOnCircumference(0.76f * r, angle);
        g.setColour(light().withAlpha(0.10f + 0.30f * lit));
        g.fillEllipse(juce::Rectangle<float>(15.0f, 15.0f).withCentre(at));
        g.setColour(lightColour.withAlpha(0.35f + 0.65f * lit));
        g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre(at));
    }
    g.setGradientFill(juce::ColourGradient(station::mixed(cool(), juce::Colours::white, 0.45f), centre.x - 0.14f * r, centre.y - 0.18f * r,
                                           station::mixed(cool(), juce::Colours::black, 0.6f), centre.x + 0.3f * r, centre.y + 0.4f * r, true));
    g.fillEllipse(disc(0.40f * r));
    g.setColour(juce::Colours::white.withAlpha(0.6f));
    g.drawEllipse(disc(0.40f * r), 1.4f);
    g.setColour(juce::Colours::white.withAlpha(0.55f));
    g.fillEllipse(juce::Rectangle<float>(0.20f * r, 0.12f * r).withCentre(centre.translated(-0.14f * r, -0.18f * r)));
}

// The main screen. The saucer keeps its height and the ground goes by under it: what is below it has been flown, and
// the dashes above are where it goes next.
inline void paintFlight(juce::Graphics& g, const Settings& now, double phase) {
    const auto y = [&](double sweeps) { return saucerY - sweepHeight * static_cast<float>(sweeps); };   // sweeps from now; later is higher
    const double furrow = phase * 8.0 - std::floor(phase * 8.0);
    const int passed = static_cast<int>(std::floor((phase - std::floor(phase)) * 8.0));
    for (int k = -10; k <= 11; ++k) {   // the ground: a line every eighth of a sweep, a brighter one where a sweep begins
        const float line = y((static_cast<double>(k) - furrow) / 8.0);
        if (line < sky.getY() || line > sky.getBottom()) continue;
        g.setColour(juce::Colours::white.withAlpha(((k + passed) % 8 + 8) % 8 == 0 ? 0.13f : 0.045f));
        g.fillRect(sky.getX(), line - 0.5f, sky.getWidth(), 1.0f);
    }
    const auto spot = [&](double sweeps) { return juce::Point<float>(saucerPlace(now, phase + sweeps).x, y(sweeps)); };
    constexpr int steps = 192;   // to a sweep
    const double behind = (sky.getBottom() - saucerY) / sweepHeight + 0.02, ahead = (saucerY - sky.getY()) / sweepHeight + 0.02;
    juce::Path trail, middle, plan;
    std::vector<juce::Point<float>> rightEdge;
    for (int i = 0; static_cast<double>(i) / steps <= behind; ++i) {
        const double sweeps = -static_cast<double>(i) / steps;
        const auto at = spot(sweeps);
        const float half = 0.5f * trailWidth(level(gains(now, phase + sweeps)));
        if (i == 0) { trail.startNewSubPath(at.x - half, at.y); middle.startNewSubPath(at); } else { trail.lineTo(at.x - half, at.y); middle.lineTo(at); }
        rightEdge.push_back({at.x + half, at.y});
    }
    for (auto point = rightEdge.rbegin(); point != rightEdge.rend(); ++point) trail.lineTo(*point);
    trail.closeSubPath();
    station::glow(g, middle, juce::FillType(juce::ColourGradient(light(), 0.0f, saucerY, light().withAlpha(0.15f), 0.0f, sky.getBottom(), false)), 0.05f, 40.0f);
    g.setGradientFill(juce::ColourGradient(station::mixed(light(), juce::Colours::white, 0.25f).withAlpha(0.92f), 0.0f, saucerY, light().withAlpha(0.16f), 0.0f, sky.getBottom(), false));
    g.fillPath(trail);
    plan.startNewSubPath(spot(0.0));
    for (int i = 1; static_cast<double>(i) / steps <= ahead; ++i) plan.lineTo(spot(static_cast<double>(i) / steps));
    juce::Path dashes;
    const std::array<float, 2> lengths{7.0f, 8.0f};
    juce::PathStrokeType(2.0f).createDashedStroke(dashes, plan, lengths.data(), 2);
    g.setColour(juce::Colours::white.withAlpha(0.42f));
    g.fillPath(dashes);
    paintSaucer(g, spot(0.0), phase, level(gains(now, phase)));
}

// The small screen: how loud each side is over one sweep, the left as a line and the right as dashes, and where the effect is now.
inline void paintLevels(juce::Graphics& g, const Settings& now, double phase) {
    const auto x = [&](double sweeps) { return plot.getX() + plot.getWidth() * static_cast<float>(sweeps); };
    const auto y = [&](double gain) { return plot.getBottom() - plot.getHeight() * static_cast<float>(gain); };
    juce::Path left, right, dashes;
    constexpr int steps = 174;
    for (int i = 0; i <= steps; ++i) {
        const double sweeps = static_cast<double>(i) / steps;
        const auto g2 = gains(now, sweeps);
        if (i == 0) { left.startNewSubPath(x(sweeps), y(g2.left)); right.startNewSubPath(x(sweeps), y(g2.right)); }
        else { left.lineTo(x(sweeps), y(g2.left)); right.lineTo(x(sweeps), y(g2.right)); }
    }
    const auto leftColour = station::mixed(light(), juce::Colours::white, 0.3f);
    station::glow(g, left, light(), 0.05f, 14.0f);
    g.setColour(leftColour);
    g.strokePath(left, juce::PathStrokeType(2.4f));
    const std::array<float, 2> lengths{7.0f, 5.0f};
    juce::PathStrokeType(2.6f).createDashedStroke(dashes, right, lengths.data(), 2);
    g.setColour(cool());
    g.fillPath(dashes);
    const double at = phase - std::floor(phase);
    const auto here = gains(now, at);
    g.setColour(juce::Colours::white.withAlpha(0.6f));
    g.fillRect(x(at) - 0.75f, plot.getY() - 8.0f, 1.5f, plot.getHeight() + 16.0f);
    for (const auto& [gain, colour] : {std::pair{here.right, cool()}, std::pair{here.left, leftColour}}) {
        g.setColour(station::screen());
        g.fillEllipse(juce::Rectangle<float>(11.0f, 11.0f).withCentre({x(at), y(gain)}));
        g.setColour(colour);
        g.fillEllipse(juce::Rectangle<float>(7.5f, 7.5f).withCentre({x(at), y(gain)}));
    }
    g.setColour(leftColour);   // the key to the two lines
    g.fillRect(956.0f, 132.8f, 22.0f, 2.4f);
    g.setColour(cool());
    for (const float from : {1052.0f, 1064.0f}) g.fillRect(from, 132.7f, 7.0f, 2.6f);
}

// Everything that changes with the settings or the sound. The words are drawn in window coordinates, so they keep a readable size.
inline void paintLive(juce::Graphics& g, const station::Board& board, const Settings& now, double phase, const juce::String& sweep, const juce::String& strays) {
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](juce::Rectangle<float> r) { return r * s; };
    {
        juce::Graphics::ScopedSaveState state(g);
        auto glass = station::cut(sky, 22.0f);
        glass.applyTransform(board.transform());
        g.reduceClipRegion(glass);
        g.addTransform(board.transform());
        paintFlight(g, now, phase);
    }
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        paintLevels(g, now, phase);
    }
    for (const auto& word : words)
        station::write(g, word.text, at(word.area), wordSize * s, station::readable(ui::colours::textDim, word.onMetal ? station::plate() : station::screen()),
                       word.fromRight ? Justification::centredRight : Justification::centredLeft);
    station::write(g, sweep, at(sweepArea), sweepSize * s, light(), Justification::centredRight, true, 0.0f);
    for (std::size_t i = 0; i < hint.size(); ++i)
        station::write(g, hint[i], at(hintArea.withHeight(26.0f).translated(0.0f, 26.0f * static_cast<float>(i))), hintSize * s, station::readable(ui::colours::textDim, station::plate()),
                       Justification::centredLeft, false, 0.02f);
    station::paintWords(g, board, "Erratic Flight", lamp(), note, strays);
}

// One of the two Shape keys, in its own coordinates: one sweep of the shape, its name, and a lamp that is lit when it is the shape in use.
inline void paintKey(juce::Graphics& g, juce::Rectangle<float> r, float s, Shape shape, const juce::String& name, bool on, bool over, bool focused) {
    const auto body = station::cut(r.reduced(1.0f), 8.0f * s);
    g.setColour(keyFill(on));
    g.fillPath(body);
    if (over) { g.setColour(juce::Colours::white.withAlpha(0.06f)); g.fillPath(body); }
    g.setColour(on ? light() : ui::colours::lineStrong.withAlpha(0.8f));
    g.strokePath(body, juce::PathStrokeType(on ? 2.0f : 1.4f));
    const juce::Rectangle<float> box(r.getX() + 14.0f * s, r.getY() + 11.0f * s, 26.0f * s, r.getHeight() - 22.0f * s);
    juce::Path sweep;
    for (int i = 0; i <= 24; ++i) {
        const juce::Point<float> at(box.getX() + box.getWidth() * static_cast<float>(i) / 24.0f, box.getCentreY() - 0.5f * box.getHeight() * static_cast<float>(swing(shape, static_cast<double>(i) / 24.0 + 0.25)));
        if (i == 0) sweep.startNewSubPath(at); else sweep.lineTo(at);
    }
    g.setColour(keyText(on));
    g.strokePath(sweep, juce::PathStrokeType(juce::jmax(1.3f, 2.0f * s), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    station::write(g, name.toUpperCase(), r.withTrimmedLeft(52.0f * s).withTrimmedRight(26.0f * s), keySize * s, keyText(on), juce::Justification::centredLeft);
    const auto bulb = juce::Rectangle<float>(9.0f * s, 9.0f * s).withCentre({r.getRight() - 16.0f * s, r.getCentreY()});
    if (on) {
        g.setColour(light().withAlpha(0.3f));
        g.fillEllipse(bulb.expanded(3.0f * s));
        g.setColour(station::mixed(light(), juce::Colours::white, 0.4f));
        g.fillEllipse(bulb);
    } else {
        g.setColour(ui::colours::lineStrong);
        g.drawEllipse(bulb, 1.2f);
    }
    if (focused) {
        g.setColour(ui::colours::text);
        g.strokePath(station::cut(r.reduced(4.0f), 6.0f * s), juce::PathStrokeType(1.5f));
    }
}

} // namespace alien::stock::erraticflight
