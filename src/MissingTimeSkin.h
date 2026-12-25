#pragma once
// Missing Time: the Echo's Field Station face. A stopped clock in a forest clearing with a craft overhead. Every
// repeat has a hand: where it points is when the repeat comes, how faint it is is how quiet. Original vector artwork.
#include "FieldStation.h"
#include "StockDsp.h"

namespace alien::stock::missingtime {

// ---- What the clock shows ---------------------------------------------------------------
inline constexpr double turnMs = 2400.0;      // once round the clock, so an hour is a fifth of a second
inline constexpr double goneLevel = 0.001;    // 60 dB down
inline constexpr int mostHands = 12;

struct Hand { float turn{}, level{}; };       // turn: 0..1 of the clock; level: 1 is as loud as the sound itself
struct Hands { std::array<Hand, mostHands> hand{}; int count{}; };

inline double feedbackOf(double feedback) { return std::clamp(feedback, 0.0, 0.95); }   // the Echo's own limits
// The Echo sends its first repeat out at full level after `timeMs`, and each later one turned down by the feedback.
inline Hands handsFor(double timeMs, double feedback) {
    Hands hands;
    double level = 1.0;
    for (int n = 1; n <= mostHands && n * timeMs < turnMs && level >= goneLevel; ++n, level *= feedbackOf(feedback))
        hands.hand[static_cast<std::size_t>(hands.count++)] = {static_cast<float>(n * timeMs / turnMs), static_cast<float>(level)};
    return hands;
}
inline int repeatsUntilGone(double feedback) {
    const double fb = feedbackOf(feedback);
    return fb < 0.01 ? 1 : static_cast<int>(std::ceil(std::log(goneLevel) / std::log(fb))) + 1;
}
inline double lostSeconds(double timeMs, double feedback) { return timeMs * 0.001 * repeatsUntilGone(feedback); }
// Always four figures: "05.42", or "272.0" from a hundred seconds.
inline juce::String counter(double seconds) {
    const auto fine = juce::String(seconds, 2);
    return fine.length() > 5 ? juce::String(seconds, 1) : fine.paddedLeft('0', 5);
}
// 0..1: from 48 dB down to full level.
inline float glowFor(double peak) { return peak > 0.0 ? static_cast<float>(juce::jlimit(0.0, 1.0, (20.0 * std::log10(peak) + 48.0) / 48.0)) : 0.0f; }

// The level that went into the Echo over the last turn of the clock, so a hand can light when its repeat sounds.
class Past {
public:
    void add(double seconds, float peak) {
        if (!(seconds > 0.0)) return;
        newest = (newest + 1) % spans.size();
        now += seconds;
        spans[newest] = {now - seconds, now, peak};
    }
    // The highest level in a stretch as long as the newest one, `ago` seconds before it.
    float heard(double ago) const {
        constexpr double hair = 1.0e-6;   // spans that only touch do not count
        const double from = spans[newest].from - ago + hair, to = spans[newest].to - ago - hair;
        float peak = 0.0f;
        for (const auto& span : spans) if (span.to > from && span.from < to) peak = juce::jmax(peak, span.peak);
        return peak;
    }
private:
    struct Span { double from{}, to{}; float peak{}; };
    std::array<Span, 256> spans{};   // a tick adds one: over eight seconds at 30 a second
    std::size_t newest{};
    double now{};
};

// ---- Places on the board --------------------------------------------------------------------
inline const juce::Rectangle<float> display{306.0f, 104.0f, 588.0f, 528.0f}, repeats{972.0f, 24.0f, 186.0f, 54.0f}, lost{932.0f, 516.0f, 230.0f, 76.0f};
inline const juce::Point<float> middle{600.0f, 404.0f};
inline constexpr float rim = 192.0f, track = 181.0f, dial = 170.0f, handLength = 104.0f;
inline const juce::Rectangle<float> clock{middle.x - rim - 14.0f, middle.y - rim - 14.0f, 2.0f * rim + 28.0f, 2.0f * rim + 28.0f}, timeBox{348.0f, 556.0f, 124.0f, 36.0f};   // on the ground beside the clock, clear of the hands

inline juce::Colour lamp() { return station::lit(ui::colours::solo); }
inline juce::Colour cool() { return station::lit(ui::colours::accent); }
inline juce::Colour night(float amount) { return station::mixed(station::screen(), juce::Colours::white, amount); }   // the scene is dark on every theme
inline juce::Rectangle<float> around(juce::Point<float> centre, float radius) { return juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(centre); }

// ---- The still picture ------------------------------------------------------------------------
inline juce::Path pine(float x, float base, float height) {
    const float w = height * 0.42f;
    juce::Path p;
    p.startNewSubPath(x, base - height);
    for (const auto& [reach, down, back] : std::initializer_list<std::array<float, 3>>{{0.22f, 0.36f, 0.14f}, {0.34f, 0.66f, 0.26f}, {0.50f, 1.0f, 0.0f}}) {
        p.lineTo(x + w * reach, base - height * (1.0f - down));
        p.lineTo(x + w * back, base - height * (1.0f - down));
    }
    for (const auto& [reach, down, back] : std::initializer_list<std::array<float, 3>>{{0.50f, 1.0f, 0.26f}, {0.34f, 0.66f, 0.14f}, {0.22f, 0.36f, 0.0f}}) {
        p.lineTo(x - w * reach, base - height * (1.0f - down));
        if (back > 0.0f) p.lineTo(x - w * back, base - height * (1.0f - (down == 1.0f ? 0.66f : 0.36f)));
    }
    p.closeSubPath();
    return p;
}

inline void paintForest(juce::Graphics& g) {
    const float horizon = 336.0f;
    g.setGradientFill(juce::ColourGradient(station::screen(), 0.0f, display.getY(), station::mixed(station::screen(), lamp(), 0.42f), 0.0f, horizon, false));
    g.fillRect(display);
    juce::Random random(14);
    for (int i = 0; i < 80; ++i) {
        const float x = display.getX() + random.nextFloat() * display.getWidth(), y = display.getY() + random.nextFloat() * 150.0f, r = 0.6f + 0.9f * random.nextFloat();
        g.setColour(juce::Colours::white.withAlpha(0.15f + 0.55f * random.nextFloat()));
        g.fillEllipse(around({x, y}, r));
    }
    // The craft and its beam.
    const juce::Point<float> craft(806.0f, 176.0f);
    juce::Path beam, hull, dome;
    beam.addQuadrilateral(craft.x - 17.0f, craft.y + 5.0f, craft.x + 17.0f, craft.y + 5.0f, craft.x + 66.0f, horizon, craft.x - 66.0f, horizon);
    g.setGradientFill(juce::ColourGradient(lamp().withAlpha(0.65f), 0.0f, craft.y, lamp().withAlpha(0.05f), 0.0f, horizon, false));
    g.fillPath(beam);
    dome.addCentredArc(craft.x, craft.y - 4.0f, 18.0f, 15.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    dome.closeSubPath();
    hull.startNewSubPath(craft.x - 50.0f, craft.y);
    hull.cubicTo(craft.x - 26.0f, craft.y - 12.0f, craft.x + 26.0f, craft.y - 12.0f, craft.x + 50.0f, craft.y);
    hull.cubicTo(craft.x + 26.0f, craft.y + 13.0f, craft.x - 26.0f, craft.y + 13.0f, craft.x - 50.0f, craft.y);
    station::glow(g, hull, lamp(), 0.07f, 34.0f);
    g.setColour(station::mixed(lamp(), juce::Colours::white, 0.25f));
    g.fillPath(dome);
    g.setColour(juce::Colours::white.withAlpha(0.95f));
    g.fillPath(hull);
    // Trees, taller towards the sides, and the clearing.
    const auto wood = station::mixed(station::screen(), juce::Colours::black, 0.45f);
    g.setColour(wood);
    for (float x = 300.0f; x < 900.0f;) {
        const float side = std::abs(x - middle.x) / 300.0f, height = (52.0f + 118.0f * side) * (0.78f + 0.44f * random.nextFloat());
        g.fillPath(pine(x, horizon + 6.0f, height));
        x += height * 0.42f * (0.42f + 0.3f * random.nextFloat());
    }
    for (float x = 300.0f; x < 900.0f; x += 9.0f) g.fillPath(pine(x, horizon + 8.0f, 58.0f + 30.0f * random.nextFloat()));   // undergrowth between the trunks
    juce::Path ground;
    ground.startNewSubPath(display.getX(), horizon + 4.0f);
    ground.quadraticTo(middle.x, horizon - 26.0f, display.getRight(), horizon + 4.0f);
    ground.lineTo(display.getRight(), display.getBottom());
    ground.lineTo(display.getX(), display.getBottom());
    ground.closeSubPath();
    station::shade(g, ground, night(0.05f), station::mixed(station::screen(), juce::Colours::black, 0.3f));
    g.setColour(night(0.26f));
    g.strokePath(ground, juce::PathStrokeType(1.6f));
}

inline void paintClock(juce::Graphics& g) {
    juce::Path edge;
    edge.addEllipse(around(middle, rim));
    station::glow(g, edge, lamp(), 0.05f, 46.0f);
    station::shade(g, edge, night(0.17f), night(0.07f));
    g.setColour(night(0.38f));
    g.strokePath(edge, juce::PathStrokeType(1.8f));
    g.setColour(station::mixed(station::screen(), juce::Colours::black, 0.5f));
    g.drawEllipse(around(middle, track), 7.0f);
    g.setGradientFill(juce::ColourGradient(night(0.11f), middle.x, middle.y, night(0.02f), middle.x, middle.y + dial, true));
    g.fillEllipse(around(middle, dial));
    g.setColour(night(0.24f));
    g.drawEllipse(around(middle, dial), 1.2f);
    for (int minute = 0; minute < 60; ++minute) {
        const float angle = juce::MathConstants<float>::twoPi * static_cast<float>(minute) / 60.0f;
        const bool hour = minute % 5 == 0;
        g.setColour(night(hour ? 0.92f : 0.42f));
        g.drawLine({middle.getPointOnCircumference(hour ? 147.0f : 154.0f, angle), middle.getPointOnCircumference(162.0f, angle)}, hour ? 3.0f : 1.8f);
    }
    for (int hour = 1; hour <= 12; ++hour)
        station::write(g, juce::String(hour), around(middle.getPointOnCircumference(127.0f, juce::MathConstants<float>::twoPi * static_cast<float>(hour) / 12.0f), 18.0f), 23.0f,
                       night(0.72f), juce::Justification::centred, true, 0.0f);
}

// Everything that does not move, in board coordinates.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using station::Corners;
    const auto tint = ui::colours::solo;
    station::paintBody(g, effectName, "Missing Time", tint);
    station::paintDisplay(g, display, lamp(), cool(), [&] { paintForest(g); paintClock(g); });
    station::paintPlate(g, station::cut({18.0f, 98.0f, 270.0f, 542.0f}, Corners{10.0f, 22.0f, 22.0f, 10.0f}));
    station::paintPlate(g, station::cut({912.0f, 98.0f, 270.0f, 176.0f}, Corners{22.0f, 10.0f, 10.0f, 10.0f}));
    station::paintPlate(g, station::cut({912.0f, 284.0f, 270.0f, 356.0f}, Corners{10.0f, 10.0f, 10.0f, 22.0f}));
    station::paintHeading(g, "Repeats", 38.0f, 123.0f, 258.0f, tint);
    station::paintHeading(g, "Filter", 940.0f, 123.0f, 1156.0f, tint);
    station::paintHeading(g, "Drift", 932.0f, 307.0f, 1156.0f, tint);
    station::paintHeading(g, "Lost time", 932.0f, 498.0f, 1156.0f, tint);
    for (const auto& r : {juce::Rectangle<float>(36.0f, 370.0f, 234.0f, 2.0f), juce::Rectangle<float>(930.0f, 478.0f, 234.0f, 2.0f)}) {
        g.setColour(station::groove());
        g.fillRect(r);
        g.setColour(station::sheen(0.07f));
        g.fillRect(r.translated(0.0f, 2.0f).withHeight(1.0f));
    }
    station::paintReadout(g, repeats, 9.0f);
    station::paintReadout(g, lost);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{30.0f, 111.0f}, {276.0f, 121.0f}, {30.0f, 627.0f}, {1170.0f, 111.0f}, {1170.0f, 262.0f},
                                                                              {924.0f, 262.0f}, {1170.0f, 297.0f}, {1170.0f, 628.0f}})
        station::paintScrew(g, x, y);
}

// ---- What moves ---------------------------------------------------------------------------------
struct Live {
    Hands hands;
    std::array<float, mostHands + 1> glow{};   // 0..1 now: the hand at twelve is the sound itself, then one per repeat
    juce::String time;
    int repeats{};
    double lost{};
};

inline void paintHand(juce::Graphics& g, float turn, float length, float width, juce::Colour colour, float strength, float glow, float beadSize) {
    const float angle = juce::MathConstants<float>::twoPi * turn;
    juce::Path hand, bead;
    hand.startNewSubPath(middle.getPointOnCircumference(24.0f, angle + juce::MathConstants<float>::pi));
    hand.lineTo(middle.getPointOnCircumference(length, angle));
    bead.addEllipse(around(middle.getPointOnCircumference(track, angle), beadSize));
    const auto light = station::mixed(colour, juce::Colours::white, 0.55f * glow).withAlpha(juce::jmin(1.0f, strength + 0.5f * glow));
    if (glow > 0.0f) {
        station::glow(g, hand, colour, 0.10f * glow, 26.0f);
        station::glow(g, bead, colour, 0.16f * glow, 24.0f);
    }
    g.setColour(light);
    g.strokePath(hand, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillPath(bead);
}

// In window coordinates.
inline void paintLive(juce::Graphics& g, const station::Board& board, const Live& live) {
    using juce::Justification;
    const auto tint = ui::colours::solo;
    const float s = board.scale;
    const auto at = [&](juce::Rectangle<float> r) { return r * s; };
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        for (int i = live.hands.count; i-- > 0;) {   // the loudest on top
            const auto& hand = live.hands.hand[static_cast<std::size_t>(i)];
            paintHand(g, hand.turn, handLength - 4.0f, 6.0f, lamp(), 0.22f + 0.63f * glowFor(hand.level), live.glow[static_cast<std::size_t>(i) + 1], 6.5f);
        }
        paintHand(g, 0.0f, handLength, 5.0f, night(0.94f), 0.95f, live.glow[0], 7.0f);
        g.setColour(night(0.12f));
        g.fillEllipse(around(middle, 13.0f));
        g.setColour(lamp());
        g.drawEllipse(around(middle, 13.0f), 4.0f);
        station::paintReadout(g, timeBox, 8.0f);
    }
    station::write(g, live.time, at(timeBox), 22.0f * s, station::readable(ui::colours::lcdText, ui::colours::lcd), Justification::centred, true, 0.02f);
    const auto dim = station::readable(ui::colours::textDim, station::screen());
    station::write(g, "REPEATS", at({986.0f, 40.0f, 90.0f, 22.0f}), 15.0f * s, dim, Justification::centredLeft);
    station::write(g, juce::String(live.repeats), at({1070.0f, 28.0f, 78.0f, 46.0f}), 31.0f * s, lamp(), Justification::centredRight, true, 0.0f);

    // Four figures on a mechanical counter; zeros in front are dim.
    const auto figures = counter(live.lost);
    const auto ink = station::readable(ui::colours::lcdText, ui::colours::lcd);
    float x = 943.0f;
    bool leading = true;
    for (int i = 0; i < figures.length(); ++i) {
        const auto figure = figures.substring(i, i + 1);
        if (figure == ".") {
            g.setColour(ink);
            g.fillEllipse(at(around({x + 2.0f, 577.0f}, 3.2f)));
            x += 10.0f;
            leading = false;
            continue;
        }
        leading = leading && figure == "0";
        const juce::Rectangle<float> cell(x, 526.0f, 46.0f, 56.0f);
        g.setColour(ui::colours::inset.interpolatedWith(station::screen(), station::darkTheme() ? 0.0f : 1.0f));
        g.fillRoundedRectangle(at(cell), 5.0f * s);
        station::write(g, figure, at(cell), 46.0f * s, leading ? ink.withMultipliedAlpha(0.3f) : ink, Justification::centred, true, 0.0f);
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRect(at({x, 553.5f, 46.0f, 1.2f}));
        x += 52.0f;
    }
    station::write(g, "SECONDS OF ECHO", at({932.0f, 600.0f, 230.0f, 22.0f}), 16.0f * s, ui::colours::textDim, Justification::centredLeft, false, 0.1f);
    station::paintWords(g, board, "Missing Time", tint, "Nobody remembers the last", figures.trimCharactersAtStart("0").startsWithChar('.') ? "0" + figures.trimCharactersAtStart("0") + " s"
                                                                                                                                   : figures.trimCharactersAtStart("0") + " s");
}

} // namespace alien::stock::missingtime
