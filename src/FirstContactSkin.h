#pragma once
// First Contact: the Vocoder's Field Station face. A ship hangs over a row of lights on the ground. The lights under
// the ship are the bands the effect listens in, the lights on the ground the bands it lets through, and each line joins
// a pair, so Formant leans the lines. A small screen shows how one band's level follows a short note.
// Original vector artwork.
#include "FieldStation.h"
#include "StockDsp.h"

namespace alien::stock::firstcontact {

using Settings = dsp::Vocoder::Settings;   // bands, depth, formant, attack and release (ms), the range (Hz), mix and output (dB)
// As the effect takes them.
inline Settings taken(Settings s) {
    const auto bound = [](double v, double low, double high, double otherwise) { return std::isfinite(v) ? std::clamp(v, low, high) : otherwise; };
    s.bands = std::clamp(s.bands, 4, 32);
    s.depth = bound(s.depth, 0, 1, 1);
    s.formant = bound(s.formant, -24, 24, 0);
    s.attackMs = bound(s.attackMs, 0.1, 50, 5);
    s.releaseMs = bound(s.releaseMs, 1, 200, 30);
    s.rangeLo = bound(s.rangeLo, 20, 2000, 80);
    s.rangeHi = bound(s.rangeHi, 500, 20000, 12000);
    s.mix = bound(s.mix, 0, 1, 1);
    s.outputDb = bound(s.outputDb, -24, 12, 0);
    if (s.rangeHi <= s.rangeLo) s.rangeHi = s.rangeLo * 2;
    return s;
}
inline bool same(const Settings& a, const Settings& b) {
    return a.bands == b.bands && a.depth == b.depth && a.formant == b.formant && a.attackMs == b.attackMs && a.releaseMs == b.releaseMs
        && a.rangeLo == b.rangeLo && a.rangeHi == b.rangeHi && a.mix == b.mix && a.outputDb == b.outputDb;
}

// ---- The bands: where each one listens and where it answers, in Hz ------------------------------------
struct Bank {
    int count{};
    std::array<double, 32> listens{}, answers{};
    double step{};   // from one band to the next, as the natural logarithm of the ratio of their pitches
};
inline Bank bankFor(const Settings& given, double sampleRate) {
    const auto s = taken(given);
    const double rate = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 44100.0;
    Bank bank;
    bank.count = s.bands;
    const double low = std::log(s.rangeLo), span = std::log(s.rangeHi) - low;
    bank.step = span / s.bands;
    const double lean = s.formant * bank.step / 2.0;
    for (int b = 0; b < s.bands; ++b) {
        const double pitch = std::exp(low + (b + 0.5) / s.bands * span);
        bank.answers[static_cast<std::size_t>(b)] = std::clamp(pitch, 10.0, rate * 0.45);
        bank.listens[static_cast<std::size_t>(b)] = std::clamp(pitch * std::exp(lean), 10.0, rate * 0.45);
    }
    return bank;
}
// How many bands higher the effect listens than it answers: half a band for each step of Formant.
inline double shiftBands(const Settings& s) { return taken(s).formant / 2.0; }
inline juce::String shiftText(double formant) {
    const double bands = std::round(std::abs(formant) * 5.0) / 10.0;
    if (bands == 0.0) return "as it is";
    const auto number = bands == std::floor(bands) ? juce::String(juce::roundToInt(bands)) : juce::String(bands, 1);
    return number + (bands == 1.0 ? " band " : " bands ") + (formant > 0.0 ? "higher" : "lower");
}
// How much of what comes out is the vocoded sound: Depth blends it in first, and Mix blends the result in again.
inline double share(const Settings& s) { const auto used = taken(s); return used.mix * used.depth; }
inline juce::String shareText(const Settings& s) { return juce::String(juce::roundToInt(100.0 * share(s))) + " %"; }

// ---- The trace: the level of one band while a note of a tenth of a second sounds, and after it --------------
struct Trace {
    static constexpr int points = 400, noteMs = 100;   // one point each millisecond
    std::array<float, points> level{};
    Trace(double attackMs, double releaseMs) {
        constexpr double rate = 48000.0;
        constexpr int each = 48;
        const double up = 1.0 - std::exp(-1.0 / (std::max(attackMs, 0.1) * 0.001 * rate)), down = 1.0 - std::exp(-1.0 / (std::max(releaseMs, 1.0) * 0.001 * rate));
        double followed = 0.0;
        for (int ms = 0; ms < points; ++ms) {
            double sum = 0.0;
            for (int i = 0; i < each; ++i) {
                const double heard = ms < noteMs ? std::abs(std::sin(juce::MathConstants<double>::twoPi * 1000.0 * static_cast<double>(ms * each + i) / rate)) : 0.0;
                followed += (heard > followed ? up : down) * (heard - followed);
                sum += followed;
            }
            level[static_cast<std::size_t>(ms)] = static_cast<float>(sum / each);
        }
    }
};

// ---- Places on the board ------------------------------------------------------------------------------
inline const juce::Rectangle<float> display{28.0f, 104.0f, 720.0f, 356.0f}, scene = display.reduced(8.0f), traceDisplay{776.0f, 104.0f, 396.0f, 172.0f}, plot{800.0f, 150.0f, 348.0f, 104.0f},
    readout{972.0f, 24.0f, 186.0f, 54.0f}, shareWordArea{983.0f, 40.0f, 75.0f, 22.0f}, shareArea{1059.0f, 28.0f, 91.0f, 46.0f}, hintArea{794.0f, 340.0f, 360.0f, 78.0f},
    hintPlate{766.0f, 294.0f, 416.0f, 166.0f}, knobPlate{18.0f, 478.0f, 1164.0f, 166.0f};
inline constexpr float shareSize = 25.0f, wordSize = 15.0f, hintSize = 16.5f, markSize = 14.0f, markWidth = 44.0f;
inline constexpr const char* shareWord = "REPLY";
inline constexpr std::array<const char*, 3> hint{"Top lights: what it hears.", "Bottom lights: what it lets out.", "Brighter: more of it in the mix."};
inline const juce::String note{"The voice is read"};
// The scale along the bottom, even by pitch.
inline constexpr double axisLow = 10.0, axisHigh = 25000.0;
inline constexpr float axisLeft = 62.0f, axisRight = 628.0f, listenY = 186.0f, answerTop = 364.0f, answerHeight = 30.0f, groundY = 398.0f;
inline float xFor(double hz) {
    return axisLeft + (axisRight - axisLeft) * static_cast<float>(std::log(std::clamp(hz, axisLow, axisHigh) / axisLow) / std::log(axisHigh / axisLow));
}
inline const std::array<std::pair<double, const char*>, 3> marks{{{100.0, "100"}, {1000.0, "1k"}, {10000.0, "10k"}}};
inline constexpr std::array<double, 10> ticks{20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0};
inline const std::array<std::pair<const char*, juce::Rectangle<float>>, 5> words{{
    {"LISTENS", {636.0f, 176.0f, 98.0f, 20.0f}}, {"ANSWERS", {636.0f, 369.0f, 98.0f, 20.0f}}, {"HZ", {636.0f, 414.0f, 40.0f, 20.0f}},
    {"A 0.1 S NOTE", {824.0f, 125.0f, 150.0f, 18.0f}}, {"LEVEL", {1068.0f, 125.0f, 80.0f, 18.0f}}}};

// ---- Colour --------------------------------------------------------------------------------------------
inline juce::Colour lamp() { return station::readable(ui::colours::accent, station::plate()); }
inline juce::Colour light() { return station::lit(ui::colours::accent); }
inline juce::Colour cool() { return station::lit(ui::colours::solo); }
// A light on the ground: out at 0, fully lit at 1.
inline juce::Colour panel(float share) { return station::mixed(station::mixed(station::screen(), light(), 0.3f), station::mixed(light(), juce::Colours::white, 0.25f), share); }

// The ground stays dark on light themes too, as the screens do, so the scale on it can be read.
inline juce::Colour earth() { return station::mixed(station::screen(), cool(), 0.14f); }
inline juce::Colour figures() { return station::readable(ui::colours::textDim, earth()); }

// ---- The still pictures ---------------------------------------------------------------------------------------
// Behind the glass: the night, the ship and the ground with its scale.
inline void paintScene(juce::Graphics& g) {
    g.setGradientFill(juce::ColourGradient(station::mixed(station::screen(), juce::Colours::black, 0.35f), 0.0f, scene.getY(), station::mixed(station::screen(), cool(), 0.10f), 0.0f, groundY, false));
    g.fillRect(scene);
    juce::Random random(1977);
    for (int i = 0; i < 90; ++i) {
        const float x = scene.getX() + random.nextFloat() * scene.getWidth(), y = 176.0f + random.nextFloat() * 170.0f, r = 0.5f + 0.9f * random.nextFloat();
        g.setColour(juce::Colours::white.withAlpha(0.12f + 0.4f * random.nextFloat()));
        g.fillEllipse(juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre({x, y}));
    }
    // The ship: only its underside fits in the picture.
    const float middle = scene.getCentreX();
    juce::Path hull, rim;
    hull.startNewSubPath(scene.getX() - 20.0f, scene.getY() - 4.0f);
    hull.lineTo(scene.getRight() + 20.0f, scene.getY() - 4.0f);
    hull.lineTo(scene.getRight() + 20.0f, 146.0f);
    hull.quadraticTo(middle, 186.0f, scene.getX() - 20.0f, 146.0f);
    hull.closeSubPath();
    rim.startNewSubPath(scene.getX() - 20.0f, 146.0f);
    rim.quadraticTo(middle, 186.0f, scene.getRight() + 20.0f, 146.0f);
    station::glow(g, rim, cool(), 0.035f, 30.0f);
    station::shade(g, hull, station::mixed(station::plate(), juce::Colours::black, 0.55f), station::mixed(station::plate(), juce::Colours::black, 0.2f));
    g.setColour(station::mixed(ui::colours::lineStrong, cool(), 0.45f));
    g.strokePath(rim, juce::PathStrokeType(2.0f));
    g.setColour(station::sheen(0.10f));
    for (int i = -8; i <= 8; ++i) {
        const float x = middle + 40.0f * static_cast<float>(i), y = 150.0f - 0.03f * static_cast<float>(i * i) * 6.0f;
        g.fillEllipse(juce::Rectangle<float>(3.0f, 3.0f).withCentre({x, y}));
    }
    const juce::Rectangle<float> window(middle - 30.0f, 119.0f, 60.0f, 24.0f);
    juce::Path glassPane;
    glassPane.addRoundedRectangle(window, 11.0f);
    station::glow(g, glassPane, cool(), 0.05f, 16.0f);
    g.setColour(station::mixed(station::screen(), cool(), 0.55f));
    g.fillPath(glassPane);
    station::paintHead(g, middle, 132.0f, 0.2f, station::mixed(station::screen(), juce::Colours::black, 0.2f), cool());
    g.setColour(cool());
    g.strokePath(glassPane, juce::PathStrokeType(1.4f));

    // The ground, low hills behind it, and the scale.
    juce::Path hills;
    hills.startNewSubPath(scene.getX(), groundY);
    hills.cubicTo(150.0f, groundY - 22.0f, 250.0f, groundY - 4.0f, 380.0f, groundY - 12.0f);
    hills.cubicTo(520.0f, groundY - 22.0f, 640.0f, groundY - 2.0f, scene.getRight(), groundY - 16.0f);
    hills.lineTo(scene.getRight(), groundY);
    hills.closeSubPath();
    g.setColour(station::mixed(station::screen(), cool(), 0.07f));
    g.fillPath(hills);
    g.setColour(earth());
    g.fillRect(scene.getX(), groundY, scene.getWidth(), scene.getBottom() - groundY);
    g.setColour(figures().withAlpha(0.8f));
    g.fillRect(axisLeft, groundY, axisRight - axisLeft, 1.4f);
    for (const double hz : ticks) {
        const bool marked = std::any_of(marks.begin(), marks.end(), [&](const auto& mark) { return mark.first == hz; });
        g.fillRect(xFor(hz) - 0.7f, groundY, 1.4f, marked ? 11.0f : 6.0f);
    }
}
// Everything that does not move, in board coordinates.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using station::Corners;
    station::paintBody(g, effectName, "First Contact", lamp());
    station::paintDisplay(g, display, cool(), light(), [&] { paintScene(g); });
    station::paintDisplay(g, traceDisplay, cool(), light(), [&] {
        g.setColour(juce::Colours::white.withAlpha(0.16f));
        g.fillRect(plot.getX(), plot.getBottom() - 0.6f, plot.getWidth(), 1.2f);
        for (int tenth = 0; tenth <= 4; ++tenth) g.fillRect(plot.getX() + plot.getWidth() * 0.25f * static_cast<float>(tenth) - 0.6f, plot.getBottom(), 1.2f, 5.0f);
    });
    station::paintPlate(g, station::cut(hintPlate, Corners{10.0f, 10.0f, 22.0f, 10.0f}));
    station::paintHeading(g, "Reading it", 794.0f, 319.0f, 1150.0f, lamp());
    station::paintPlate(g, station::cut(knobPlate, Corners{10.0f, 10.0f, 22.0f, 22.0f}));
    for (const float x : {533.0f, 785.0f}) {   // the bands, how the level moves, and what is sent out
        g.setColour(station::groove());
        g.fillRect(x, 498.0f, 2.0f, 126.0f);
        g.setColour(station::sheen(0.07f));
        g.fillRect(x + 2.0f, 498.0f, 1.0f, 126.0f);
    }
    station::paintReadout(g, readout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{1170.0f, 307.0f}, {778.0f, 448.0f}, {1168.0f, 446.0f}}) station::paintScrew(g, x, y);
}

// ---- What changes with the settings, in window coordinates --------------------------------------------------------
inline void paintLive(juce::Graphics& g, const station::Board& board, const Settings& now, const Bank& bank, const Trace& trace) {
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](juce::Rectangle<float> r) { return r * s; };
    const auto dim = figures();
    const auto left = Justification::centredLeft;
    const auto lit = static_cast<float>(share(now));

    {   // the lights and the lines between them
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(at(scene).toNearestInt());
        const float stepWide = (axisRight - axisLeft) * static_cast<float>(bank.step / std::log(axisHigh / axisLow));
        const float bulb = juce::jlimit(1.2f, 6.5f, 0.36f * stepWide), wide = juce::jmax(1.2f, stepWide - juce::jmin(4.0f, 0.3f * stepWide));
        juce::Path lines, heard, answers;
        for (int b = 0; b < bank.count; ++b) {
            const float from = xFor(bank.listens[static_cast<std::size_t>(b)]) * s, to = xFor(bank.answers[static_cast<std::size_t>(b)]) * s;
            lines.startNewSubPath(from, (listenY + bulb) * s);
            lines.lineTo(to, answerTop * s);
            heard.addEllipse(juce::Rectangle<float>(2.0f * bulb * s, 2.0f * bulb * s).withCentre({from, listenY * s}));
            answers.addRectangle(juce::Rectangle<float>(wide * s, answerHeight * s).withCentre({to, (answerTop + 0.5f * answerHeight) * s}));
        }
        g.setGradientFill(juce::ColourGradient(cool().withAlpha(0.5f), 0.0f, listenY * s, light().withAlpha(0.12f + 0.4f * lit), 0.0f, answerTop * s, false));
        g.strokePath(lines, juce::PathStrokeType(juce::jmax(1.0f, 1.3f * s)));
        station::glow(g, heard, cool(), 0.06f, 12.0f * s);
        g.setColour(station::mixed(cool(), juce::Colours::white, 0.35f));
        g.fillPath(heard);
        if (lit > 0.0f) station::glow(g, answers, light(), 0.07f * lit, 16.0f * s);
        g.setColour(panel(lit));
        g.fillPath(answers);
    }
    for (std::size_t i = 0; i < words.size(); ++i) station::write(g, words[i].first, at(words[i].second), wordSize * s, dim, left);
    for (const auto& [hz, label] : marks)
        station::write(g, label, at(juce::Rectangle<float>(markWidth, 20.0f).withCentre({xFor(hz), 424.0f})), markSize * s, dim, Justification::centred, false, 0.02f);

    // The trace: the note as a block, and the level as a line.
    const float each = plot.getWidth() / static_cast<float>(Trace::points);
    const auto block = juce::Rectangle<float>(plot.getX(), plot.getY(), each * static_cast<float>(Trace::noteMs), plot.getHeight());
    g.setColour(cool().withAlpha(0.2f));
    g.fillRect(at(block));
    g.setColour(cool().withAlpha(0.7f));
    g.drawRect(at(block), juce::jmax(1.0f, 1.2f * s));
    juce::Path level;
    level.startNewSubPath(plot.getX() * s, plot.getBottom() * s);
    for (int ms = 0; ms < Trace::points; ++ms)
        level.lineTo((plot.getX() + each * (static_cast<float>(ms) + 0.5f)) * s, (plot.getBottom() - plot.getHeight() * trace.level[static_cast<std::size_t>(ms)]) * s);
    station::glow(g, level, light(), 0.05f, 14.0f * s);
    g.setColour(station::mixed(light(), juce::Colours::white, 0.3f));
    g.strokePath(level, juce::PathStrokeType(juce::jmax(1.4f, 2.4f * s)));
    g.setColour(cool().withAlpha(0.7f));
    g.drawRect(at({800.0f, 128.0f, 16.0f, 12.0f}), juce::jmax(1.0f, 1.2f * s));
    g.setColour(station::mixed(light(), juce::Colours::white, 0.3f));
    g.fillRect(at({1038.0f, 132.8f, 22.0f, 2.4f}));

    station::write(g, shareWord, at(shareWordArea), wordSize * s, dim, left);
    station::write(g, shareText(now), at(shareArea), shareSize * s, light(), Justification::centredRight, true, 0.0f);
    for (std::size_t i = 0; i < hint.size(); ++i)
        station::write(g, hint[i], at(hintArea.withHeight(26.0f).translated(0.0f, 26.0f * static_cast<float>(i))), hintSize * s, station::readable(ui::colours::textDim, station::plate()), left, false, 0.02f);
    station::paintWords(g, board, "First Contact", lamp(), firstcontact::note, shiftText(taken(now).formant));
}

} // namespace alien::stock::firstcontact
