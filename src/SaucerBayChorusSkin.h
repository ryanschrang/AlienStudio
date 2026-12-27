#pragma once
// Saucer Bay's sky of orbits: the Chorus's Field Station face. The planet is the dry sound and each voice is a craft
// in orbit round it. A craft is as far from the planet as its voice is late, so Depth shows as how far the orbit
// swings in and out, and Rate as how fast the craft go round. The sky, the planet, the craft and their trails take
// no Chorus settings themselves (only places, colours and strengths), so another effect that sweeps can fly its own
// orbits on them. Original vector artwork.
#include "FieldStation.h"
#include "SaucerBaySkin.h"
#include "StockDsp.h"
#include "StockEffects.h"
#include "UiLocale.h"

namespace alien::stock::bayorbit {

using Settings = dsp::StereoChorus::Settings;   // rate (Hz), depth and mix (0 to 1)

// ---- Places on the board -------------------------------------------------------------------------------------
inline const juce::Rectangle<float> display{340.0f, 104.0f, 520.0f, 532.0f}, glass = display.reduced(8.0f), readout{938.0f, 24.0f, 220.0f, 54.0f}, swingArea{1034.0f, 28.0f, 116.0f, 46.0f},
    reading{36.0f, 376.0f, 268.0f, 156.0f}, hintArea{44.0f, 540.0f, 250.0f, 84.0f}, footArea{40.0f, 660.0f, 520.0f, 36.0f},
    orbitPlate{18.0f, 98.0f, 304.0f, 544.0f}, fleetPlate{878.0f, 98.0f, 304.0f, 232.0f}, pairPlate{878.0f, 340.0f, 304.0f, 302.0f},
    pair{900.0f, 380.0f, 260.0f, 246.0f}, pairPlot{950.0f, 410.0f, 170.0f, 170.0f}, pairLowArea{950.0f, 584.0f, 64.0f, 14.0f}, pairHighArea{1056.0f, 584.0f, 64.0f, 14.0f},
    skyCountArea{384.0f, 128.0f, 250.0f, 18.0f}, skyOrbitArea{384.0f, 596.0f, 210.0f, 16.0f}, skySwingArea{606.0f, 596.0f, 210.0f, 16.0f};
// The sky: the planet in its middle, how far out a millisecond of delay is, and how far the orbits are tipped
// towards the viewer (1 would be seen from straight above).
inline constexpr float centreX = 600.0f, centreY = 366.0f, pixelsPerMs = 7.5f, tilt = 0.6f, planetRadius = 40.0f, craftRadius = 22.0f;
inline constexpr float swingSize = 25.0f, valueSize = 22.0f, skySize = 14.0f, shareSize = 15.0f, hintSize = 16.0f, scaleSize = 13.0f;

struct Word { locale::Id id; juce::Rectangle<float> area; float size; bool onMetal; };
inline const std::array<Word, 6> words{{
    {locale::Id::orbitSwing, {950.0f, 40.0f, 82.0f, 22.0f}, 15.0f, false},
    {locale::Id::orbitClosest, {50.0f, 382.0f, 240.0f, 16.0f}, 14.0f, false}, {locale::Id::orbitFarthest, {50.0f, 434.0f, 240.0f, 16.0f}, 14.0f, false},
    {locale::Id::orbitPitch, {50.0f, 486.0f, 240.0f, 16.0f}, 14.0f, false},
    {locale::Id::orbitDry, {1026.0f, 168.0f, 140.0f, 16.0f}, 14.0f, true}, {locale::Id::orbitVoices, {1026.0f, 228.0f, 140.0f, 16.0f}, 14.0f, true}}};
inline constexpr std::array<locale::Id, 4> headings{locale::Id::orbitOrbit, locale::Id::bayReading, locale::Id::orbitFleet, locale::Id::orbitPair};
// Every wording the face uses, for the tests.
inline constexpr std::array<locale::Id, 20> wordIds{
    locale::Id::stationStockEffect, locale::Id::bayReading, locale::Id::bayMix, locale::Id::orbitOrbit, locale::Id::orbitFleet, locale::Id::orbitPair, locale::Id::orbitRate,
    locale::Id::orbitDepth, locale::Id::orbitSwing, locale::Id::orbitTwoCraft, locale::Id::orbitLeft, locale::Id::orbitRight, locale::Id::orbitClosest, locale::Id::orbitFarthest,
    locale::Id::orbitPitch, locale::Id::orbitCents, locale::Id::orbitDry, locale::Id::orbitVoices, locale::Id::orbitTrip, locale::Id::orbitHint};
inline juce::Rectangle<float> valueArea(int row) { return {50.0f, 398.0f + 52.0f * static_cast<float>(row), 240.0f, 28.0f}; }   // the figures on the Reading screen
// Rate and Depth side by side on the left, Mix on the right.
inline juce::Rectangle<float> knobArea(std::size_t knob) {
    return knob < 2 ? juce::Rectangle<float>{22.0f + 150.0f * static_cast<float>(knob), 148.0f, 148.0f, 164.0f} : juce::Rectangle<float>{886.0f, 144.0f, 128.0f, 160.0f};
}
// The two bars beside Mix: how much of the dry sound is left (row 0) and how much of the voices is heard (row 1).
inline juce::Rectangle<float> shareBarArea(int row) { return {1026.0f, 192.0f + 60.0f * static_cast<float>(row), 76.0f, 10.0f}; }
inline juce::Rectangle<float> shareValueArea(int row) { return {1106.0f, 186.0f + 60.0f * static_cast<float>(row), 60.0f, 22.0f}; }
// A craft's name: in the corner of the glass, and on the small screen along the side that is its own.
inline juce::Rectangle<float> skyVoiceArea(int voice) { return {666.0f, 126.0f + 22.0f * static_cast<float>(voice), 150.0f, 18.0f}; }
inline juce::Rectangle<float> pairVoiceArea(int voice) { return voice == 0 ? juce::Rectangle<float>{950.0f, 602.0f, 170.0f, 16.0f} : juce::Rectangle<float>{914.0f, 388.0f, 150.0f, 16.0f}; }

// ---- What the Chorus does ----------------------------------------------------------------------------------------
// Each voice is `centreMs` late, and at full Depth up to `reachMs` more or less than that.
inline constexpr double centreMs = dsp::StereoChorus::centreSeconds * 1000.0, reachMs = dsp::StereoChorus::swingSeconds * 1000.0;
inline constexpr double lowestMs = centreMs - reachMs, highestMs = centreMs + reachMs;
inline constexpr double trailTurn = 0.2;   // how much of a trip a craft's trail covers
// The settings as the Chorus hears them: it keeps each inside its range.
inline Settings tidy(Settings s) {
    const auto bounded = [](double v, double lo, double hi, double fallback) { return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback; };
    return {bounded(s.rateHz, 0.05, 5.0, 0.8), bounded(s.depth, 0.0, 1.0, 0.5), bounded(s.mix, 0.0, 1.0, 0.35)};
}
inline bool same(const Settings& a, const Settings& b) { return a.rateHz == b.rateHz && a.depth == b.depth && a.mix == b.mix; }
// How late a voice is, `turn` of the way through a trip (0 to 1): 0 is the left voice, 1 the right, which is a
// quarter of a trip ahead.
inline double delayMs(const Settings& s, double turn, int voice) {
    const double angle = 2.0 * dsp::pi * turn;
    return centreMs + reachMs * s.depth * (voice == 0 ? std::sin(angle) : std::cos(angle));
}
inline double swingMs(const Settings& s) { return reachMs * s.depth; }
inline double closestMs(const Settings& s) { return centreMs - swingMs(s); }
inline double farthestMs(const Settings& s) { return centreMs + swingMs(s); }
inline double tripSeconds(const Settings& s) { return 1.0 / s.rateHz; }
// The furthest a voice's pitch is pulled from the dry sound's, in cents. A voice plays slower while its delay grows:
// at the fastest, by the share of a second that the delay grows each second. That pull flat is a little larger than
// the pull sharp half a trip later, so it is the one shown.
inline double pitchCents(const Settings& s) {
    const double fastest = 2.0 * dsp::pi * s.rateHz * swingMs(s) * 0.001;
    return fastest > 0.0 && fastest < 1.0 ? -1200.0 * std::log2(1.0 - fastest) : 0.0;
}
inline double dryShare(double mix) { return 1.0 - mix; }
inline double voiceShare(double mix) { return mix; }
// How bright a craft is: dim when Mix leaves its voice out, full when the voices are all that is heard.
inline float craftLight(double mix) { return 0.3f + 0.7f * static_cast<float>(std::clamp(mix, 0.0, 1.0)); }

// ---- The sky --------------------------------------------------------------------------------------------------------
// Where on its orbit a voice is: the right craft is a quarter of the way round from the left.
inline double craftTurn(double turn, int voice) { return turn + 0.25 * voice; }
// A place `ms` out from the planet, `angle` of the way round (0 to 1): 0 is behind the planet, a quarter is out to the right.
inline juce::Point<float> orbitPlace(double ms, double angle) {
    const double a = 2.0 * dsp::pi * angle, out = pixelsPerMs * ms;
    return {centreX + static_cast<float>(out * std::sin(a)), centreY - tilt * static_cast<float>(out * std::cos(a))};
}
inline juce::Point<float> craftPlace(const Settings& s, double turn, int voice) { return orbitPlace(delayMs(s, turn, voice), craftTurn(turn, voice)); }
// The small screen: across for how late the left voice is, up for the right, both from `lowestMs` to `highestMs`.
inline juce::Point<float> pairPlace(const Settings& s, double turn) {
    const auto share = [&](int voice) { return static_cast<float>((delayMs(s, turn, voice) - lowestMs) / (highestMs - lowestMs)); };
    return {pairPlot.getX() + pairPlot.getWidth() * share(0), pairPlot.getBottom() - pairPlot.getHeight() * share(1)};
}

// ---- The figures ------------------------------------------------------------------------------------------------
inline juce::String rateText(double hz) { return juce::String(hz, 2) + " Hz"; }
inline juce::String delayText(double ms) { return juce::String(ms, 1) + " ms"; }
inline juce::String swingText(double ms) { return delayText(ms); }
inline juce::String tripText(double seconds) { return formatMilliseconds(static_cast<float>(seconds * 1000.0)); }
inline juce::String centsText(double cents) { return (cents < 9.95 ? juce::String(cents, 1) : juce::String(juce::roundToInt(cents))) + " " + locale::tr(locale::Id::orbitCents); }
inline juce::String shareText(double share) { return juce::String(juce::roundToInt(share * 100.0)) + " %"; }
inline juce::String voiceName(int voice) { return locale::tr(voice == 0 ? locale::Id::orbitLeft : locale::Id::orbitRight); }
inline juce::String skyOrbit(const Settings& s) { return station::capitals(locale::tr(locale::Id::orbitOrbit) + " " + rateText(s.rateHz)); }
inline juce::String skySwing(const Settings& s) { return station::capitals(locale::tr(locale::Id::orbitSwing) + " " + swingText(swingMs(s))); }

// ---- Colour -------------------------------------------------------------------------------------------------------
inline juce::Colour lamp() { return saucerbay::lamp(); }
inline juce::Colour light() { return saucerbay::light(); }
inline juce::Colour cool() { return saucerbay::cool(); }
inline juce::Colour craftColour(int voice) { return voice == 0 ? saucerbay::light() : saucerbay::contact(); }

// ---- Drawing the sky: none of this knows what a chorus is ------------------------------------------------------------
inline juce::Path ring(double ms) {
    juce::Path p;
    const float out = pixelsPerMs * static_cast<float>(ms);
    p.addEllipse(centreX - out, centreY - tilt * out, 2.0f * out, 2.0f * tilt * out);
    return p;
}
// What does not change: the stars, the rings at set distances, and the planet.
template <std::size_t Rings>
void paintSkyGround(juce::Graphics& g, const std::array<double, Rings>& ringsMs, std::initializer_list<juce::Rectangle<float>> keepClear) {
    std::uint32_t seed = 0x0c40b175u;
    const auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 16777216.0f; };
    for (int made = 0, tries = 0; made < 90 && tries < 4000; ++tries) {
        const juce::Point<float> at(glass.getX() + glass.getWidth() * next(), glass.getY() + glass.getHeight() * next());
        const float size = next();
        bool clear = at.getDistanceFrom({centreX, centreY}) > planetRadius + 10.0f;
        for (const auto& area : keepClear) clear = clear && !area.expanded(4.0f).contains(at);
        if (!clear) continue;
        ++made;
        g.setColour(juce::Colours::white.withAlpha(0.10f + 0.34f * size * size));
        g.fillEllipse(juce::Rectangle<float>(1.1f + 1.5f * size, 1.1f + 1.5f * size).withCentre(at));
    }
    g.setGradientFill(juce::ColourGradient(light().withAlpha(0.10f), centreX, centreY, light().withAlpha(0.0f), centreX + 250.0f, centreY, true));
    g.fillRect(glass);
    const std::array<float, 2> dots{1.6f, 6.4f};
    for (const double ms : ringsMs) {
        juce::Path dotted;
        juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createDashedStroke(dotted, ring(ms), dots.data(), 2);
        g.setColour(juce::Colours::white.withAlpha(0.24f));
        g.fillPath(dotted);
    }
    const juce::Point<float> centre{centreX, centreY};
    const auto disc = juce::Rectangle<float>(2.0f * planetRadius, 2.0f * planetRadius).withCentre(centre);
    juce::Path globe;
    globe.addEllipse(disc);
    station::glow(g, globe, lamp(), 0.035f, 26.0f);
    g.setGradientFill(juce::ColourGradient(station::mixed(station::screen(), lamp(), 0.42f), centreX - 0.45f * planetRadius, centreY - 0.5f * planetRadius,
                                           station::mixed(station::screen(), lamp(), 0.08f), centreX + 0.9f * planetRadius, centreY + planetRadius, true));
    g.fillPath(globe);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(globe);
        juce::Path band;   // a belt of cloud round the middle, seen from a little above
        band.addCentredArc(centreX, centreY - 0.35f * planetRadius, 1.3f * planetRadius, 0.62f * planetRadius, 0.0f, juce::MathConstants<float>::halfPi, juce::MathConstants<float>::pi * 1.5f, true);
        g.setColour(station::mixed(station::screen(), lamp(), 0.55f).withAlpha(0.55f));
        g.strokePath(band, juce::PathStrokeType(4.0f));
        g.setColour(juce::Colours::black.withAlpha(0.22f));
        g.strokePath(band, juce::PathStrokeType(1.2f), juce::AffineTransform::translation(0.0f, 4.5f));
    }
    g.setColour(station::mixed(lamp(), juce::Colours::white, 0.2f).withAlpha(0.8f));
    g.strokePath(globe, juce::PathStrokeType(1.5f));
}
// A craft from the side with its light round it; `strength` is 0 to 1.
inline void paintCraft(juce::Graphics& g, juce::Point<float> at, juce::Colour colour, float strength) {
    const float r = craftRadius - 2.0f;
    g.setGradientFill(juce::ColourGradient(colour.withAlpha(0.50f * strength), at.x, at.y, colour.withAlpha(0.0f), at.x + r, at.y, true));
    g.fillEllipse(juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre(at));
    juce::Path hull;
    hull.addEllipse(at.x - 13.0f, at.y - 1.5f, 26.0f, 8.0f);
    hull.addPieSegment(at.x - 7.0f, at.y - 8.5f, 14.0f, 16.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, 0.0f);
    g.setColour(station::mixed(colour, juce::Colours::white, 0.82f).withAlpha(0.55f + 0.45f * strength));
    g.fillPath(hull);
    g.setColour(colour.withAlpha(0.9f));
    g.fillRoundedRectangle(at.x - 9.0f, at.y + 4.5f, 18.0f, 1.6f, 0.8f);
}
// A trail along `points`, oldest first: it fades and narrows towards where the craft was longest ago.
inline void paintTrail(juce::Graphics& g, const std::vector<juce::Point<float>>& points, juce::Colour colour, float strength) {
    for (std::size_t i = 1; i < points.size(); ++i) {
        const float along = static_cast<float>(i) / static_cast<float>(points.size() - 1);
        g.setColour(colour.withAlpha(0.16f * strength * along));
        g.drawLine({points[i - 1], points[i]}, 3.0f + 11.0f * along);
    }
    for (std::size_t i = 1; i < points.size(); ++i) {
        const float along = static_cast<float>(i) / static_cast<float>(points.size() - 1);
        g.setColour(station::mixed(colour, juce::Colours::white, 0.2f).withAlpha(strength * std::pow(along, 1.4f)));
        g.drawLine({points[i - 1], points[i]}, 1.2f + 3.0f * along);
    }
}

// ---- The Chorus in the sky, in board coordinates ----------------------------------------------------------------------
// What moves: the orbit, which Depth pulls out of the round, and the two craft with their trails, `turn` of the way
// through a trip.
inline void paintSky(juce::Graphics& g, const Settings& s, double turn) {
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(station::cut(glass, 22.0f));
    juce::Path orbit;
    for (int i = 0; i <= 160; ++i) {
        const double t = static_cast<double>(i) / 160.0;
        const auto at = orbitPlace(delayMs(s, t, 0), t);
        if (i == 0) orbit.startNewSubPath(at); else orbit.lineTo(at);
    }
    orbit.closeSubPath();
    g.setColour(station::mixed(light(), juce::Colours::white, 0.3f).withAlpha(0.5f));
    g.strokePath(orbit, juce::PathStrokeType(1.3f));
    const float strength = craftLight(s.mix);
    for (const int voice : {0, 1}) {
        std::vector<juce::Point<float>> trail;
        for (int i = 0; i <= 30; ++i) {
            const double t = turn - trailTurn * (1.0 - static_cast<double>(i) / 30.0);
            trail.push_back(craftPlace(s, t, voice));
        }
        paintTrail(g, trail, craftColour(voice), strength);
    }
    for (const int voice : {0, 1}) paintCraft(g, craftPlace(s, turn, voice), craftColour(voice), strength);
}
// The small screen's own picture: the path the two delays take over one trip, and where they are now.
inline void paintPair(juce::Graphics& g, const Settings& s, double turn) {
    juce::Path loop;
    for (int i = 0; i <= 96; ++i) {
        const auto at = pairPlace(s, static_cast<double>(i) / 96.0);
        if (i == 0) loop.startNewSubPath(at); else loop.lineTo(at);
    }
    loop.closeSubPath();
    station::glow(g, loop, light(), 0.05f, 10.0f);
    g.setColour(light());
    g.strokePath(loop, juce::PathStrokeType(2.0f));
    const auto dot = pairPlace(s, turn);
    g.setColour(station::screen().withAlpha(0.8f));
    g.fillEllipse(juce::Rectangle<float>(13.0f, 13.0f).withCentre(dot));
    g.setColour(station::mixed(light(), juce::Colours::white, 0.7f));
    g.fillEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre(dot));
}

// ---- The still picture ----------------------------------------------------------------------------------------------
// Everything that does not move, in board coordinates. No lettering: that is drawn live, in the language in use.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using station::Corners;
    station::paintBody(g, effectName, "Saucer Bay", lamp());
    station::paintPlate(g, station::cut(orbitPlate, Corners{10.0f, 10.0f, 10.0f, 22.0f}));
    station::paintPlate(g, station::cut(fleetPlate, Corners{10.0f, 10.0f, 10.0f, 10.0f}));
    station::paintPlate(g, station::cut(pairPlate, Corners{10.0f, 10.0f, 22.0f, 10.0f}));
    g.setColour(station::groove());
    g.fillRect(36.0f, 332.0f, 268.0f, 2.0f);
    g.setColour(station::sheen(0.07f));
    g.fillRect(36.0f, 334.0f, 268.0f, 1.0f);
    station::paintDisplay(g, display, light(), cool(), [&] {
        paintSkyGround(g, std::array<double, 3>{lowestMs, centreMs, highestMs}, {skyCountArea, skyOrbitArea, skySwingArea, skyVoiceArea(0), skyVoiceArea(1)});
    });
    station::paintReadout(g, readout, 9.0f);
    station::paintReadout(g, reading, 9.0f);
    g.setColour(ui::colours::lineStrong.withAlpha(0.5f));
    for (int row = 1; row < 3; ++row) g.fillRect(reading.getX() + 12.0f, reading.getY() + 52.0f * static_cast<float>(row) - 0.5f, reading.getWidth() - 24.0f, 1.0f);
    station::paintReadout(g, pair, 9.0f);
    for (int i = 0; i <= 4; ++i) {   // the small screen's scales: every 4 ms, and the middle a little brighter
        const float part = static_cast<float>(i) / 4.0f;
        g.setColour(juce::Colours::white.withAlpha(i == 2 ? 0.16f : 0.07f));
        g.fillRect(pairPlot.getX() + pairPlot.getWidth() * part - 0.5f, pairPlot.getY(), 1.0f, pairPlot.getHeight());
        g.fillRect(pairPlot.getX(), pairPlot.getY() + pairPlot.getHeight() * part - 0.5f, pairPlot.getWidth(), 1.0f);
    }
    juce::Path level, dashes;   // where both voices are as late as each other
    level.startNewSubPath(pairPlot.getBottomLeft());
    level.lineTo(pairPlot.getTopRight());
    const std::array<float, 2> lengths{5.0f, 5.0f};
    juce::PathStrokeType(1.2f).createDashedStroke(dashes, level, lengths.data(), 2);
    g.setColour(juce::Colours::white.withAlpha(0.22f));
    g.fillPath(dashes);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{34.0f, 628.0f}, {306.0f, 628.0f}, {894.0f, 316.0f}, {1166.0f, 316.0f}, {1166.0f, 356.0f}}) station::paintScrew(g, x, y);
}

// ---- What changes with the controls, the sound or the language, in window coordinates ------------------------------------
struct Figures { juce::String swing, trip, closest, farthest, pitch, dry, voices, skyOrbit, skySwing; };
inline Figures figuresFor(const Settings& s) {
    return {swingText(swingMs(s)), tripText(tripSeconds(s)), delayText(closestMs(s)), delayText(farthestMs(s)), centsText(pitchCents(s)),
            shareText(dryShare(s.mix)), shareText(voiceShare(s.mix)), skyOrbit(s), skySwing(s)};
}
inline void paintLive(juce::Graphics& g, const station::Board& board, const Figures& now, const Settings& s, double turn) {
    using juce::Justification;
    using locale::Id;
    const float scale = board.scale;
    const auto at = [&](juce::Rectangle<float> r) { return r * scale; };
    const auto onScreen = station::readable(ui::colours::textDim, station::screen()), onMetal = station::readable(ui::colours::textDim, station::plate());
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        station::paintHeading(g, locale::tr(Id::orbitOrbit), 40.0f, 123.0f, 300.0f, lamp());
        station::paintHeading(g, locale::tr(Id::bayReading), 40.0f, 357.0f, 300.0f, lamp());
        station::paintHeading(g, locale::tr(Id::orbitFleet), 900.0f, 123.0f, 1160.0f, lamp());
        station::paintHeading(g, locale::tr(Id::orbitPair), 900.0f, 365.0f, 1140.0f, lamp());
        for (int row = 0; row < 2; ++row) {   // the two bars beside Mix
            const auto bar = shareBarArea(row);
            const float share = static_cast<float>(row == 0 ? dryShare(s.mix) : voiceShare(s.mix));
            g.setColour(station::groove());
            g.fillRoundedRectangle(bar, 3.0f);
            g.setColour(row == 0 ? station::mixed(lamp(), ui::colours::textDim, 0.6f) : lamp());
            if (share > 0.0f) g.fillRoundedRectangle(bar.withWidth(juce::jmax(3.0f, bar.getWidth() * share)), 3.0f);
        }
    }
    for (const auto& word : words) station::write(g, station::capitals(locale::tr(word.id)), at(word.area), word.size * scale, word.onMetal ? onMetal : onScreen, Justification::centredLeft);
    station::write(g, now.swing, at(swingArea), swingSize * scale, light(), Justification::centredRight, true, 0.0f);
    station::write(g, now.closest, at(valueArea(0)), valueSize * scale, light(), Justification::centredLeft, true, 0.0f);
    station::write(g, now.farthest, at(valueArea(1)), valueSize * scale, light(), Justification::centredLeft, true, 0.0f);
    station::write(g, now.pitch, at(valueArea(2)), valueSize * scale, light(), Justification::centredLeft, true, 0.0f);
    station::write(g, now.dry, at(shareValueArea(0)), shareSize * scale, station::readable(lamp(), station::plate()), Justification::centredRight, true, 0.0f);
    station::write(g, now.voices, at(shareValueArea(1)), shareSize * scale, station::readable(lamp(), station::plate()), Justification::centredRight, true, 0.0f);
    saucerbay::hintLayout(locale::tr(Id::orbitHint), hintArea.getWidth() * scale, hintSize * scale, onMetal).draw(g, at(hintArea));

    // The small screen: its scale's ends, and each voice's name along its own side.
    station::write(g, delayText(lowestMs).upToFirstOccurrenceOf(".", false, false) + " ms", at(pairLowArea), scaleSize * scale, onScreen, Justification::centredLeft, false, 0.02f);
    station::write(g, delayText(highestMs).upToFirstOccurrenceOf(".", false, false) + " ms", at(pairHighArea), scaleSize * scale, onScreen, Justification::centredRight, false, 0.02f);
    station::write(g, station::capitals(voiceName(0)), at(pairVoiceArea(0)), skySize * scale, craftColour(0), Justification::centred, false, 0.04f);
    station::write(g, station::capitals(voiceName(1)), at(pairVoiceArea(1)), skySize * scale, craftColour(1), Justification::centredLeft, false, 0.04f);

    // On the glass: what is in the sky, the rate and the swing, each craft's name, and how far out each ring is.
    station::write(g, station::capitals(locale::tr(Id::orbitTwoCraft)), at(skyCountArea), skySize * scale, onScreen, Justification::centredLeft, false, 0.04f);
    station::write(g, now.skyOrbit, at(skyOrbitArea), skySize * scale, light(), Justification::centredLeft, false, 0.04f);
    station::write(g, now.skySwing, at(skySwingArea), skySize * scale, cool(), Justification::centredRight, false, 0.04f);
    for (const int voice : {0, 1}) {
        const auto name = station::capitals(voiceName(voice));
        station::write(g, name, at(skyVoiceArea(voice)), skySize * scale, craftColour(voice), Justification::centredRight, false, 0.04f);
        const float lettered = juce::GlyphArrangement::getStringWidth(station::lettering(skySize * scale, false, 0.04f), name);
        const auto mark = juce::Rectangle<float>(12.0f * scale, 4.0f * scale).withCentre({at(skyVoiceArea(voice)).getRight() - lettered - 14.0f * scale, at(skyVoiceArea(voice)).getCentreY()});
        g.setColour(craftColour(voice));
        g.fillEllipse(mark);
    }
    for (const double ms : {lowestMs, centreMs, highestMs})
        station::write(g, juce::String(juce::roundToInt(ms)) + " ms", at({centreX - pixelsPerMs * static_cast<float>(ms) - 30.0f, centreY + 8.0f, 60.0f, 14.0f}), scaleSize * scale,
                       onScreen.withMultipliedAlpha(0.8f), Justification::centred, false, 0.02f);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        paintSky(g, s, turn);
        paintPair(g, s, turn);
    }
    station::paintWords(g, board, "Saucer Bay", lamp(), locale::tr(Id::orbitTrip), now.trip, locale::tr(Id::stationStockEffect));
}

} // namespace alien::stock::bayorbit
