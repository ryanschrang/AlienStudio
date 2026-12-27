#pragma once
// Saucer Bay: the Filter's Field Station face. A radar scope with the filter's response drawn across it. The saucer is
// the contact: it sits over the cutoff, as high as the response is there, and is dragged to set cutoff and resonance.
// The scope draws any dsp::MultimodeFilter::Settings, so another filter effect can show itself on it too.
// Original vector artwork.
#include "FieldStation.h"
#include "StockDsp.h"
#include "StockEffects.h"
#include "UiLocale.h"

namespace alien::stock::saucerbay {

using Settings = dsp::MultimodeFilter::Settings;   // mode, slope, cutoff (Hz) and resonance (Q); mix and output are not drawn
using Mode = dsp::FilterMode;

// ---- Places on the board -------------------------------------------------------------------------------------
inline const juce::Rectangle<float> display{340.0f, 104.0f, 520.0f, 532.0f}, glass = display.reduced(8.0f), plot{412.0f, 258.0f, 376.0f, 216.0f},
    readout{938.0f, 24.0f, 220.0f, 54.0f}, cutoffArea{1034.0f, 28.0f, 116.0f, 46.0f}, reading{896.0f, 382.0f, 268.0f, 112.0f},
    hintArea{900.0f, 508.0f, 262.0f, 126.0f}, footArea{40.0f, 660.0f, 520.0f, 36.0f}, modeBox{898.0f, 168.0f, 264.0f, 44.0f}, slopeBox{898.0f, 250.0f, 264.0f, 44.0f},
    contactPlate{18.0f, 98.0f, 304.0f, 544.0f}, filterPlate{878.0f, 98.0f, 304.0f, 232.0f}, readingPlate{878.0f, 340.0f, 304.0f, 302.0f},
    iconArea{384.0f, 128.0f, 44.0f, 26.0f}, slopeArea{700.0f, 130.0f, 116.0f, 18.0f}, lowArea{384.0f, 596.0f, 80.0f, 16.0f}, highArea{736.0f, 596.0f, 80.0f, 16.0f};
// The scope: its middle, its rim, and how far out the ring of marks round it goes. `plot` is the part with the scales:
// 20 Hz to 20 kHz across and +18 to -42 dB down, as on the standard window's curve. Its corners are inside the rim.
inline constexpr float centreX = 600.0f, centreY = 366.0f, radius = 222.0f, marks = 12.0f;
inline constexpr float cutoffSize = 25.0f, labelSize = 15.0f, contactLabelWidth = 120.0f, valueSize = 24.0f, chooserSize = 16.0f, hintSize = 17.0f, scaleSize = 13.0f;

struct Word { locale::Id id; juce::Rectangle<float> area; float size; bool onMetal; };
inline const std::array<Word, 5> words{{
    {locale::Id::bayMode, {900.0f, 146.0f, 264.0f, 18.0f}, 15.0f, true}, {locale::Id::baySlope, {900.0f, 228.0f, 264.0f, 18.0f}, 15.0f, true},
    {locale::Id::bayPeak, {912.0f, 382.0f, 110.0f, 56.0f}, 15.0f, false}, {locale::Id::bayRings, {912.0f, 438.0f, 110.0f, 56.0f}, 15.0f, false},
    {locale::Id::bayCutoff, {950.0f, 40.0f, 82.0f, 22.0f}, 15.0f, false}}};
inline constexpr std::array<locale::Id, 4> headings{locale::Id::bayContact, locale::Id::bayOutput, locale::Id::bayFilter, locale::Id::bayReading};
// Every wording the face uses, for the tests.
inline constexpr std::array<locale::Id, 20> wordIds{
    locale::Id::stationStockEffect, locale::Id::bayContact, locale::Id::bayOutput, locale::Id::bayFilter, locale::Id::bayReading, locale::Id::bayCutoff, locale::Id::bayResonance,
    locale::Id::bayMix, locale::Id::bayLevel, locale::Id::bayMode, locale::Id::baySlope, locale::Id::bayLowPass, locale::Id::bayHighPass, locale::Id::bayBandPass, locale::Id::bayNotch,
    locale::Id::bayPeak, locale::Id::bayRings, locale::Id::bayHeldAt, locale::Id::bayHint, locale::Id::bayScope};
inline juce::Rectangle<float> valueArea(int row) { return {1024.0f, 382.0f + 56.0f * static_cast<float>(row), 126.0f, 56.0f}; }   // the figures on the Reading screen
inline juce::Rectangle<float> knobArea(std::size_t knob) { return {22.0f + 150.0f * static_cast<float>(knob % 2), 148.0f + 274.0f * static_cast<float>(knob / 2), 148.0f, 164.0f}; }
// The room for a chooser's wording, between its lamp and its arrow.
inline juce::Rectangle<float> chooserTextArea(juce::Rectangle<float> box) { return box.withTrimmedLeft(34.0f).withTrimmedRight(36.0f); }

// ---- The scales, as the standard window's curve has them ---------------------------------------------------------
inline constexpr double lowestHz = 20.0, highestHz = 20000.0, topDb = 18.0, bottomDb = -42.0;
inline float frequencyToX(double hz) {
    return plot.getX() + plot.getWidth() * static_cast<float>(std::log(std::clamp(hz, lowestHz, highestHz) / lowestHz) / std::log(highestHz / lowestHz));
}
inline double xToFrequency(float x) { return lowestHz * std::pow(highestHz / lowestHz, std::clamp(static_cast<double>((x - plot.getX()) / plot.getWidth()), 0.0, 1.0)); }
inline float levelToY(double db) {
    const double level = db > bottomDb ? std::min(db, topDb) : bottomDb;   // the bottom of a notch is no number at all
    return plot.getY() + plot.getHeight() * static_cast<float>((topDb - level) / (topDb - bottomDb));
}
// The curve's height. Above the scale it stops at the top line, as the saucer does; below it, it runs on to the rim.
inline float curveY(double db) {
    const double level = db > -200.0 ? std::min(db, topDb) : -200.0;
    return std::min(plot.getY() + plot.getHeight() * static_cast<float>((topDb - level) / (topDb - bottomDb)), centreY + radius);
}
// What the filter does at one frequency, in dB (the filtered sound, before Mix and Level).
inline double responseDb(const Settings& s, double hz, double sampleRate) { return dsp::MultimodeFilter::responseDb(s, hz, sampleRate); }
// Where the saucer is: over the cutoff, as high as the response is there.
inline juce::Point<float> contactPlace(const Settings& s, double sampleRate) { return {frequencyToX(s.frequency), levelToY(responseDb(s, s.frequency, sampleRate))}; }

// ---- The figures ------------------------------------------------------------------------------------------------
// The highest point of the curve between 20 Hz and 20 kHz.
inline double peakDb(const Settings& s, double sampleRate) {
    double highest = -200.0;
    constexpr int steps = 720;
    for (int i = 0; i <= steps; ++i) highest = std::max(highest, responseDb(s, lowestHz * std::pow(highestHz / lowestHz, static_cast<double>(i) / steps), sampleRate));
    return std::max(highest, responseDb(s, s.frequency, sampleRate));
}
// How long a click rings before it is 60 dB down: the ringing of a resonance falls by 1/e every 2Q / w0 seconds.
inline double ringSeconds(const Settings& s) {
    const auto q = dsp::MultimodeFilter::stageQ(s.steep, s.resonance);
    return std::log(1000.0) * 2.0 * std::max(q[0], q[1]) / (2.0 * dsp::pi * std::max(s.frequency, 10.0));
}
inline juce::String cutoffText(double hz) { return formatFrequency(static_cast<float>(hz)); }
inline juce::String peakText(double db) {
    const auto digits = station::decibels(db, 1);
    return (db > 0.0 && digits.getDoubleValue() > 0.0 ? "+" : "") + digits + " dB";
}
inline juce::String ringText(double seconds) { return formatMilliseconds(static_cast<float>(seconds * 1000.0)); }
inline juce::StringArray modeNames() {
    return {locale::tr(locale::Id::bayLowPass), locale::tr(locale::Id::bayHighPass), locale::tr(locale::Id::bayBandPass), locale::tr(locale::Id::bayNotch)};
}
inline juce::TextLayout hintLayout(const juce::String& text, float width, float size, juce::Colour colour) {
    juce::AttributedString lines;
    lines.setJustification(juce::Justification::topLeft);
    lines.setWordWrap(juce::AttributedString::byWord);
    lines.append(text, station::lettering(size, false, 0.02f), colour);
    juce::TextLayout layout;
    layout.createLayout(lines, width);
    return layout;
}
inline float hintHeight(const juce::String& text, float width, float size) { return hintLayout(text, width, size, juce::Colours::white).getHeight(); }

// ---- Colour -------------------------------------------------------------------------------------------------------
// The theme's two signal colours. Neighbours (Graphite's green and blue) are mixed into the cyan between them and the
// echoes take the first; colours far apart are kept, the one nearer to cyan for the scope and the other for the echoes.
inline juce::Colour beamColour() {
    const auto first = ui::colours::accent, second = ui::colours::solo;
    const float apart = std::abs(first.getHue() - second.getHue());
    if (std::min(apart, 1.0f - apart) < 0.25f) return station::mixed(first, second, 0.5f);
    return std::abs(first.getHue() - 0.5f) <= std::abs(second.getHue() - 0.5f) ? first : second;
}
inline juce::Colour echoColour() { return beamColour() == ui::colours::accent ? ui::colours::solo : ui::colours::accent; }
inline juce::Colour lamp() { return station::readable(beamColour(), station::plate()); }
inline juce::Colour light() { return station::lit(beamColour()); }            // the curve and the rim
inline juce::Colour cool() { return station::lit(echoColour()); }               // the echoes, and the lamp at the glass's right
inline juce::Colour contact() { return station::lit(ui::colours::warning); }    // the saucer's ring and the cutoff over it
inline juce::Colour chooserFill() { return station::mixed(ui::colours::lcd, station::screen(), 0.3f); }
inline juce::Colour chooserText() { return station::readable(station::mixed(light(), juce::Colours::white, 0.4f), chooserFill()); }

// ---- The scope ----------------------------------------------------------------------------------------------------
inline juce::Path rim(float r = radius) {
    juce::Path p;
    p.addEllipse(centreX - r, centreY - r, 2.0f * r, 2.0f * r);
    return p;
}
struct Speck { float x, y, size; };
// The same specks every time: `inside` picks those on the scope's scales, otherwise those on the glass round the scope.
template <std::size_t Count>
std::array<Speck, Count> specks(std::uint32_t seed, bool inside) {
    std::array<Speck, Count> all{};
    const auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 16777216.0f; };
    std::size_t made = 0;
    for (int tries = 0; made < Count && tries < 20000; ++tries) {
        const Speck speck{glass.getX() + glass.getWidth() * next(), glass.getY() + glass.getHeight() * next(), next()};
        const float out = juce::Point<float>(speck.x, speck.y).getDistanceFrom({centreX, centreY});
        if (inside ? out < radius * 0.9f && speck.x > plot.getX() + 6.0f && speck.x < plot.getRight() - 6.0f : out > radius + marks + 10.0f) all[made++] = speck;
    }
    return all;
}
// What does not change: the glass round the scope, the ring of marks, and the scales.
inline void paintScopeGround(juce::Graphics& g) {
    const juce::Point<float> centre{centreX, centreY};
    static const auto stars = specks<46>(0x5a0cebau, false);
    for (const auto& star : stars) {
        g.setColour(juce::Colours::white.withAlpha(0.08f + 0.2f * star.size));
        g.fillEllipse(juce::Rectangle<float>(1.2f + 1.4f * star.size, 1.2f + 1.4f * star.size).withCentre({star.x, star.y}));
    }
    for (int i = 0; i < 72; ++i) {
        const float angle = juce::MathConstants<float>::twoPi * static_cast<float>(i) / 72.0f;
        const bool main = i % 6 == 0;
        g.setColour(main ? station::mixed(ui::colours::lineStrong, juce::Colours::white, 0.35f) : ui::colours::lineStrong);
        g.drawLine({centre.getPointOnCircumference(radius + 4.0f, angle), centre.getPointOnCircumference(radius + (main ? marks : 8.0f), angle)}, main ? 1.8f : 1.2f);
    }
    g.setColour(station::mixed(station::screen(), light(), 0.06f));
    g.fillPath(rim());
    g.setGradientFill(juce::ColourGradient(light().withAlpha(0.10f), centreX, centreY, light().withAlpha(0.0f), centreX + radius, centreY, true));
    g.fillPath(rim());
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(rim());
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        for (const float part : {0.25f, 0.5f, 0.75f}) g.drawEllipse(juce::Rectangle<float>(2.0f * radius * part, 2.0f * radius * part).withCentre(centre), 1.0f);
        for (int decade = 10; decade <= 10000; decade *= 10)
            for (int step = 2; step <= 10; ++step) {
                const double hz = static_cast<double>(decade) * step;
                if (hz > highestHz) break;
                const bool edge = hz == lowestHz || hz == highestHz;
                g.setColour(juce::Colours::white.withAlpha(edge ? 0.2f : (step == 10 ? 0.13f : 0.045f)));
                g.fillRect(frequencyToX(hz) - 0.5f, centreY - radius, 1.0f, 2.0f * radius);
            }
        for (const double db : {12.0, 0.0, -12.0, -24.0, -36.0}) {
            g.setColour(juce::Colours::white.withAlpha(db == 0.0 ? 0.26f : 0.07f));
            g.fillRect(plot.getX(), levelToY(db) - 0.5f, plot.getWidth(), 1.0f);
        }
    }
    station::glow(g, rim(), light(), 0.03f, 14.0f);
    g.setColour(light().withAlpha(0.85f));
    g.strokePath(rim(), juce::PathStrokeType(2.0f));
}

// The saucer from the side, small, inside its ring.
inline void paintContact(juce::Graphics& g, juce::Point<float> at, bool hot) {
    const auto disc = [&](float r) { return juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre(at); };
    juce::Path halo, dashes;
    halo.addEllipse(disc(27.0f));
    const std::array<float, 2> lengths{3.0f, 5.0f};
    juce::PathStrokeType(1.3f).createDashedStroke(dashes, halo, lengths.data(), 2);
    g.setColour(contact().withAlpha(hot ? 0.9f : 0.55f));
    g.fillPath(dashes);
    juce::Path ring;
    ring.addEllipse(disc(17.0f));
    g.setColour(station::screen().withAlpha(0.82f));
    g.fillPath(ring);
    station::glow(g, ring, contact(), hot ? 0.12f : 0.06f, 12.0f);
    g.setColour(contact());
    g.strokePath(ring, juce::PathStrokeType(hot ? 3.2f : 2.6f));
    juce::Path saucer;
    saucer.addEllipse(at.x - 11.5f, at.y - 0.5f, 23.0f, 7.0f);
    saucer.addPieSegment(at.x - 6.5f, at.y - 7.0f, 13.0f, 15.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, 0.0f);
    g.setColour(station::mixed(ui::colours::lcdText, juce::Colours::white, 0.75f));
    g.fillPath(saucer);
}

// The shape of the mode and slope in use, small, in the corner of the glass: four octaves each side of the cutoff.
inline void paintModeIcon(juce::Graphics& g, const Settings& s, double sampleRate) {
    Settings shape = s;
    shape.frequency = 1000.0;
    juce::Path line;
    for (int i = 0; i <= 44; ++i) {
        const double db = responseDb(shape, 1000.0 * std::pow(2.0, -4.0 + 8.0 * i / 44.0), sampleRate);
        const float up = static_cast<float>((std::clamp(db > -36.0 ? db : -36.0, -36.0, 12.0) + 36.0) / 48.0);
        const juce::Point<float> at(iconArea.getX() + iconArea.getWidth() * static_cast<float>(i) / 44.0f, iconArea.getBottom() - iconArea.getHeight() * up);
        if (i == 0) line.startNewSubPath(at); else line.lineTo(at);
    }
    g.setColour(chooserText());
    g.strokePath(line, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// What moves with the controls, in board coordinates: the echoes, the beam, the curve and the saucer. `hot` is the
// saucer under the pointer or being dragged.
inline void paintScope(juce::Graphics& g, const Settings& s, double sampleRate, bool hot) {
    const juce::Point<float> centre{centreX, centreY};
    const auto place = contactPlace(s, sampleRate);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(rim(radius - 1.0f));
        // Echoes: each is as bright as the share of its pitch that the filter lets through.
        static const auto echoes = specks<48>(0x0b1e55edu, true);
        for (const auto& echo : echoes) {
            const double db = responseDb(s, xToFrequency(echo.x), sampleRate);
            const float through = db > -60.0 ? static_cast<float>(std::clamp(dsp::dbToGain(db), 0.0, 1.0)) : 0.0f;
            g.setColour(cool().withAlpha(0.07f + 0.63f * through));
            g.fillEllipse(juce::Rectangle<float>(2.6f + 3.4f * echo.size, 2.6f + 3.4f * echo.size).withCentre({echo.x, echo.y}));
        }
        // The beam that holds the contact, with the sweep fading behind it.
        if (const float out = place.getDistanceFrom(centre); out > 2.0f) {
            const float bearing = std::atan2(place.x - centreX, centreY - place.y), strength = juce::jmin(1.0f, out / 40.0f);
            for (int i = 0; i < 12; ++i) {
                juce::Path slice;
                slice.addPieSegment(juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(centre), bearing - 0.075f * static_cast<float>(i + 1), bearing - 0.075f * static_cast<float>(i) + 0.004f, 0.0f);
                g.setColour(light().withAlpha(0.17f * strength * (1.0f - static_cast<float>(i) / 12.0f)));
                g.fillPath(slice);
            }
            for (int i = 1; i <= 24; ++i) {   // the fine lines of the sweep
                g.setColour(light().withAlpha(0.10f * strength * (1.0f - static_cast<float>(i) / 25.0f)));
                g.drawLine({centre, centre.getPointOnCircumference(radius, bearing - 0.0375f * static_cast<float>(i))}, 0.8f);
            }
            g.setColour(light().withAlpha(0.5f * strength));
            g.drawLine({centre, centre.getPointOnCircumference(radius, bearing)}, 1.4f);
        }
        juce::Path curve;
        for (float x = plot.getX(); x <= plot.getRight() + 0.01f; x += 2.0f) {
            const float y = curveY(responseDb(s, xToFrequency(x), sampleRate));
            if (x == plot.getX()) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
        }
        juce::Path under(curve);
        under.lineTo(plot.getRight(), centreY + radius);
        under.lineTo(plot.getX(), centreY + radius);
        under.closeSubPath();
        g.setGradientFill(juce::ColourGradient(light().withAlpha(0.24f), 0.0f, plot.getY(), light().withAlpha(0.05f), 0.0f, centreY + radius, false));
        g.fillPath(under);
        station::glow(g, curve, light(), 0.05f, 16.0f);
        g.setColour(station::mixed(light(), juce::Colours::white, 0.25f));
        g.strokePath(curve, juce::PathStrokeType(2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    paintContact(g, place, hot);
    paintModeIcon(g, s, sampleRate);
}

// The lettering on the glass, in the coordinates of the component that covers it, so it keeps a readable size.
// `s` is the board's scale and `corner` the component's top left corner in the window.
inline void paintScopeWords(juce::Graphics& g, float s, juce::Point<float> corner, const Settings& now, double sampleRate, const juce::String& slopeName) {
    using juce::Justification;
    const auto at = [&](juce::Rectangle<float> r) { return r * s - corner; };
    const auto dim = station::readable(ui::colours::textDim, station::screen());
    for (const auto& [hz, name] : {std::pair{100.0, "100"}, std::pair{1000.0, "1k"}, std::pair{10000.0, "10k"}})
        station::write(g, name, at({frequencyToX(hz) - 30.0f, plot.getBottom() + 36.0f, 60.0f, 16.0f}), scaleSize * s, dim, Justification::centred, false, 0.02f);   // clear of the saucer at its lowest
    for (const int db : {12, 0, -12, -24, -36})
        station::write(g, (db > 0 ? "+" : "") + station::decibels(db, 0), at({plot.getX() + 5.0f, levelToY(db) - 16.0f, 44.0f, 14.0f}), scaleSize * s, dim.withMultipliedAlpha(0.75f),
                       Justification::centredLeft, false, 0.02f);
    station::write(g, juce::String(juce::roundToInt(lowestHz)) + " Hz", at(lowArea), scaleSize * s, dim, Justification::centredLeft, false, 0.04f);
    station::write(g, juce::String(juce::roundToInt(highestHz / 1000.0)) + " kHz", at(highArea), scaleSize * s, dim, Justification::centredRight, false, 0.04f);
    station::write(g, slopeName, at(slopeArea), scaleSize * s, chooserText(), Justification::centredRight, false, 0.04f);
    const auto place = contactPlace(now, sampleRate);
    const auto label = cutoffText(now.frequency).toUpperCase();
    const auto labelArea = at({place.x - 0.5f * contactLabelWidth, place.y - 49.0f, contactLabelWidth, 18.0f});
    const float lettered = juce::GlyphArrangement::getStringWidth(station::lettering(labelSize * s, true, 0.04f), label);
    g.setColour(station::screen().withAlpha(0.78f));   // the curve may run behind it
    g.fillRoundedRectangle(labelArea.withSizeKeepingCentre(lettered + 10.0f * s, labelArea.getHeight() + 2.0f * s), 4.0f * s);
    station::write(g, label, labelArea, labelSize * s, contact(), Justification::centred, true, 0.04f);
}

// ---- The still picture ----------------------------------------------------------------------------------------------
// Everything that does not move, in board coordinates. No lettering: that is drawn live, in the language in use.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using station::Corners;
    station::paintBody(g, effectName, "Saucer Bay", lamp());
    station::paintPlate(g, station::cut(contactPlate, Corners{10.0f, 10.0f, 10.0f, 22.0f}));
    station::paintPlate(g, station::cut(filterPlate, Corners{10.0f, 10.0f, 10.0f, 10.0f}));
    station::paintPlate(g, station::cut(readingPlate, Corners{10.0f, 10.0f, 22.0f, 10.0f}));
    g.setColour(station::groove());
    g.fillRect(36.0f, 372.0f, 268.0f, 2.0f);
    g.setColour(station::sheen(0.07f));
    g.fillRect(36.0f, 374.0f, 268.0f, 1.0f);
    station::paintDisplay(g, display, light(), cool(), [&] { paintScopeGround(g); });
    station::paintReadout(g, readout, 9.0f);
    station::paintReadout(g, reading, 9.0f);
    g.setColour(ui::colours::lineStrong.withAlpha(0.5f));
    g.fillRect(reading.getX() + 12.0f, reading.getCentreY() - 0.5f, reading.getWidth() - 24.0f, 1.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{34.0f, 628.0f}, {306.0f, 628.0f}, {894.0f, 316.0f}, {1166.0f, 316.0f}}) station::paintScrew(g, x, y);
}

// ---- What changes with the controls or the language, in window coordinates ---------------------------------------------
struct Figures { juce::String cutoff, peak, rings; };
inline void paintLive(juce::Graphics& g, const station::Board& board, const Figures& now) {
    using juce::Justification;
    using locale::Id;
    const float s = board.scale;
    const auto at = [&](juce::Rectangle<float> r) { return r * s; };
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        station::paintHeading(g, locale::tr(Id::bayContact), 40.0f, 123.0f, 300.0f, lamp());
        station::paintHeading(g, locale::tr(Id::bayOutput), 40.0f, 397.0f, 300.0f, lamp());
        station::paintHeading(g, locale::tr(Id::bayFilter), 900.0f, 123.0f, 1160.0f, lamp());
        station::paintHeading(g, locale::tr(Id::bayReading), 900.0f, 365.0f, 1160.0f, lamp());
    }
    for (const auto& word : words)
        station::write(g, locale::tr(word.id).toUpperCase(), at(word.area), word.size * s, station::readable(ui::colours::textDim, word.onMetal ? station::plate() : station::screen()),
                       Justification::centredLeft);
    station::write(g, now.cutoff, at(cutoffArea), cutoffSize * s, light(), Justification::centredRight, true, 0.0f);
    station::write(g, now.peak, at(valueArea(0)), valueSize * s, light(), Justification::centredRight, true, 0.0f);
    station::write(g, now.rings, at(valueArea(1)), valueSize * s, light(), Justification::centredRight, true, 0.0f);
    hintLayout(locale::tr(Id::bayHint), hintArea.getWidth() * s, hintSize * s, station::readable(ui::colours::textDim, station::plate())).draw(g, at(hintArea));
    station::paintWords(g, board, "Saucer Bay", lamp(), locale::tr(Id::bayHeldAt), now.cutoff, locale::tr(Id::stationStockEffect));
}

// ---- The choosers -------------------------------------------------------------------------------------------------------
// A drop-down list drawn as a lit window in the metal: a lamp, the choice in capitals, and an arrow. The list that drops
// down is the app's own.
class ChooserLook final : public ui::StudioLookAndFeel {
public:
    float scale{1.0f};   // the board's
    // Each tick: takes the theme's colours once they have changed, and says whether they had.
    bool follow() {
        const std::array<juce::Colour, 4> now{chooserFill(), chooserText(), ui::colours::control, ui::colours::text};
        if (now == seen) return false;
        seen = now;
        applyCurrentColours();
        return true;
    }
    void drawComboBox(juce::Graphics& g, int width, int height, bool down, int, int, int, int, juce::ComboBox& box) override {
        const juce::Rectangle<float> r(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
        const bool focused = box.hasKeyboardFocus(true), over = box.isMouseOver(true);
        const auto body = station::cut(r.reduced(1.0f), 8.0f * scale);
        g.setColour(chooserFill());
        g.fillPath(body);
        if (down || over) { g.setColour(juce::Colours::white.withAlpha(0.06f)); g.fillPath(body); }
        g.setColour(focused ? ui::colours::text : (over ? light() : ui::colours::lineStrong.withAlpha(0.9f)));
        g.strokePath(body, juce::PathStrokeType(focused ? 2.0f : 1.4f));
        const auto bulb = juce::Rectangle<float>(9.0f * scale, 9.0f * scale).withCentre({r.getX() + 18.0f * scale, r.getCentreY()});
        g.setColour(light().withAlpha(0.3f));
        g.fillEllipse(bulb.expanded(3.0f * scale));
        g.setColour(station::mixed(light(), juce::Colours::white, 0.4f));
        g.fillEllipse(bulb);
        station::write(g, box.getItemText(box.getSelectedItemIndex()).toUpperCase(), r.withTrimmedLeft(34.0f * scale).withTrimmedRight(36.0f * scale), chooserSize * scale, chooserText(),
                       juce::Justification::centredLeft);
        juce::Path arrow;
        const juce::Point<float> tip(r.getRight() - 20.0f * scale, r.getCentreY() + 3.5f * scale);
        arrow.startNewSubPath(tip.translated(-6.5f * scale, -7.0f * scale));
        arrow.lineTo(tip);
        arrow.lineTo(tip.translated(6.5f * scale, -7.0f * scale));
        g.setColour(chooserText());
        g.strokePath(arrow, juce::PathStrokeType(juce::jmax(1.3f, 2.0f * scale), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // The look writes the choice itself, in the panel's lettering.
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(box.getLocalBounds());
        label.setVisible(false);
    }
private:
    std::array<juce::Colour, 4> seen{};
};

} // namespace alien::stock::saucerbay
