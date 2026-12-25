#pragma once
// Hollow Moon: the Reverb's Field Station face. A moon cut open over a small city, with the room inside as big as Size.
// Under it is the reverb of one click, worked out from the reverb's own filters. Original vector artwork.
#include "FieldStation.h"

namespace alien::stock::hollowmoon {

// ---- How the reverb dies away --------------------------------------------------------------
// The Reverb is eight loops (JUCE's Reverb): each time round, the sound is turned down by Size and loses treble to Damping.
// This adds up what is left of a click in all eight, over the whole range of pitch. Times are in seconds after the click.
class Decay {
public:
    Decay() : Decay(0.5, 0.5, 10.0) {}
    Decay(double size, double damping, double preDelayMs) : wait(preDelayMs * 0.001) {
        const double feedback = 0.7 + 0.28 * std::clamp(size, 0.0, 1.0), damp = 0.4 * std::clamp(damping, 0.0, 1.0);
        for (std::size_t i = 0; i < pitches; ++i) {   // closer together in the bass, which lasts longest
            const double u = (static_cast<double>(i) + 0.5) / static_cast<double>(pitches);
            weight[i] = 2.0 * u / static_cast<double>(pitches);
            loss[i] = std::log(feedback * feedback * (1.0 - damp) * (1.0 - damp) / (1.0 - 2.0 * damp * std::cos(juce::MathConstants<double>::pi * u * u) + damp * damp));
        }
        loudest = energy(loops.back());
        double low = loops.back(), high = 30.0;
        for (int i = 0; i < 40; ++i) (energy((low + high) * 0.5) > loudest * 1.0e-6 ? low : high) = (low + high) * 0.5;
        gone = wait + smear + high;
    }
    double begins() const noexcept { return wait + loops.front(); }   // the first sound back from the walls
    double ringsFor() const noexcept { return gone; }                 // until it is 60 dB below its loudest
    double levelDb(double seconds) const {                            // 0 is its loudest
        if (seconds < begins()) return -200.0;
        return 10.0 * std::log10(energy(std::max(loops.back(), seconds - wait - smear)) / loudest + 1.0e-20);
    }
private:
    static constexpr std::size_t pitches = 48;
    static constexpr double smear = 0.0354;   // the four filters after the loops hold the sound back by this much on average
    static constexpr std::array<double, 8> loops{1116 / 44100.0, 1188 / 44100.0, 1277 / 44100.0, 1356 / 44100.0, 1422 / 44100.0, 1491 / 44100.0, 1557 / 44100.0, 1617 / 44100.0};
    double energy(double t) const {
        double sum = 0;
        for (const double loop : loops) {
            const double rounds = std::max(0.0, t / loop - 1.0);
            for (std::size_t i = 0; i < pitches; ++i) sum += weight[i] * std::exp(rounds * loss[i]) / loop;
        }
        return sum;
    }
    std::array<double, pitches> weight{}, loss{};
    double wait{}, loudest{}, gone{};
};

inline juce::String seconds(double time) { return juce::String(time, time < 0.995 ? 2 : 1) + " s"; }
struct Axis { double span{}, step{}; };   // the trace's length and the time between two marks
inline Axis axisFor(double time) {
    for (const auto& axis : {Axis{0.5, 0.1}, Axis{1.0, 0.2}, Axis{2.0, 0.5}, Axis{3.0, 0.5}, Axis{5.0, 1.0}, Axis{8.0, 1.0}, Axis{10.0, 2.0}})
        if (time * 1.04 <= axis.span) return axis;
    return {15.0, 2.0};
}

// ---- Places on the board --------------------------------------------------------------------
inline const juce::Rectangle<float> display{28.0f, 104.0f, 720.0f, 364.0f}, glass = display.reduced(8.0f), trace{28.0f, 486.0f, 1144.0f, 146.0f}, plot{94.0f, 523.0f, 1000.0f, 76.0f},
    readout{972.0f, 24.0f, 186.0f, 54.0f}, hintArea{554.0f, 160.0f, 182.0f, 44.0f};
inline const std::array<juce::Rectangle<float>, 2> readoutWordAreas{juce::Rectangle<float>{986.0f, 31.0f, 64.0f, 20.0f}, juce::Rectangle<float>{986.0f, 50.0f, 64.0f, 20.0f}};
inline constexpr std::array<const char*, 2> readoutWords{"RINGS", "FOR"}, hint{"DRAG THE WALL", "TO CHANGE SIZE"};
inline constexpr float readoutWordSize = 15.0f, hintSize = 15.5f;

// The moon is a ball cut open by a slanted plane, and the hollow a smaller ball with the same middle: both edges
// are a half circle on the right and a half ellipse, `cut` as wide, on the left.
inline const juce::Point<float> moon{350.0f, 286.0f};
inline constexpr float radius = 160.0f, cut = 0.42f;
inline float reachFor(double size) { return 0.36f + 0.54f * static_cast<float>(std::clamp(size, 0.0, 1.0)); }   // the hollow's radius as a part of the moon's
inline double sizeFor(float reach) { return std::clamp((static_cast<double>(reach) - 0.36) / 0.54, 0.0, 1.0); }
// The reach whose wall goes through a point.
inline float gauge(juce::Point<float> p) {
    const auto from = p - moon;
    return std::hypot(from.x < 0.0f ? from.x / cut : from.x, from.y) / radius;
}
inline juce::Point<float> handleFor(double size) { return moon.getPointOnCircumference(radius * reachFor(size), juce::degreesToRadians(56.0f)); }
inline juce::Point<float> lightFor(double size) { return moon.translated((1.0f - cut) * 0.5f * radius * reachFor(size), -0.12f * radius * reachFor(size)); }
inline juce::Path hollowPath(float reach) {
    const float r = radius * reach, pi = juce::MathConstants<float>::pi;
    juce::Path p;
    p.addCentredArc(moon.x, moon.y, r, r, 0.0f, 0.0f, pi, true);
    p.addCentredArc(moon.x, moon.y, r * cut, r, 0.0f, pi, 2.0f * pi, false);
    p.closeSubPath();
    return p;
}

// ---- The city: its windows are the Mix ----------------------------------------------------------
struct Tower { float x, width, height; int across, down; };
inline constexpr std::array<Tower, 7> towers{{{-78.0f, 20.0f, 34.0f, 2, 3}, {-55.0f, 21.0f, 56.0f, 2, 5}, {-31.0f, 23.0f, 42.0f, 2, 3}, {-5.0f, 22.0f, 76.0f, 2, 7},
                                             {20.0f, 21.0f, 50.0f, 2, 4}, {44.0f, 23.0f, 62.0f, 2, 5}, {70.0f, 19.0f, 32.0f, 2, 3}}};
inline constexpr int windowCount = [] { int n = 0; for (const auto& tower : towers) n += tower.across * tower.down; return n; }();
inline int litWindows(double mix) { return juce::jlimit(0, windowCount, static_cast<int>(std::ceil(std::clamp(mix, 0.0, 1.0) * windowCount - 1.0e-4))); }
// The order in which the windows light: scattered over the city, and always the same.
inline const std::array<int, windowCount>& lightingOrder() {
    static const auto order = [] {
        std::array<int, windowCount> places{};
        for (int i = 0; i < windowCount; ++i) places[static_cast<std::size_t>(i)] = i;
        juce::Random random(1969);
        for (int i = windowCount; --i > 0;) std::swap(places[static_cast<std::size_t>(i)], places[static_cast<std::size_t>(random.nextInt(i + 1))]);
        return places;
    }();
    return order;
}

// ---- The rings: sound leaving the light ------------------------------------------------------------
inline constexpr float ringGap = 15.0f;
inline constexpr double ringSeconds = 0.1;   // each ring is this much later than the one inside it
inline float ringWidth(double width) { return 0.3f + 0.7f * static_cast<float>(std::clamp(width, 0.0, 1.0)); }
inline float brightnessFor(double db) { return static_cast<float>(juce::jlimit(0.0, 1.0, 1.0 + db / 60.0)); }

// ---- Colour --------------------------------------------------------------------------------------
// Moonlight lies between the theme's blue and its red on the colour wheel: violet in most themes.
inline juce::Colour moonlight() {
    const auto from = ui::colours::solo, to = ui::colours::danger;
    float turn = to.getHue() - from.getHue();
    turn -= std::round(turn);   // the short way round
    return station::readable(from.withHue(from.getHue() + 0.36f * turn), station::plate());   // withHue wraps by itself
}
inline juce::Colour light() { return station::lit(moonlight()); }
inline juce::Colour cool() { return station::lit(ui::colours::accent); }
inline juce::Colour warm() { return station::lit(ui::colours::warning); }
inline juce::Colour rock(float amount) { return station::mixed(station::screen(), station::mixed(juce::Colours::white, light(), 0.16f), amount); }   // the scene is dark on every theme
inline juce::Rectangle<float> around(juce::Point<float> centre, float r) { return juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre(centre); }

// ---- The still picture ------------------------------------------------------------------------------
inline void paintSky(juce::Graphics& g) {
    g.setGradientFill(juce::ColourGradient(station::mixed(station::screen(), light(), 0.16f), moon.x, moon.y, station::screen(), moon.x + 430.0f, moon.y, true));
    g.fillRect(glass);
    juce::Random random(20);
    for (int i = 0; i < 130; ++i) {
        const juce::Point<float> at(glass.getX() + random.nextFloat() * glass.getWidth(), glass.getY() + random.nextFloat() * glass.getHeight());
        const float r = 0.6f + 0.9f * random.nextFloat();
        g.setColour(juce::Colours::white.withAlpha(0.12f + 0.55f * random.nextFloat()));
        g.fillEllipse(around(at, r));
    }
    // The Earth, half lit.
    const juce::Point<float> earth(108.0f, 190.0f);
    juce::Path ball, day;
    ball.addEllipse(around(earth, 25.0f));
    station::glow(g, ball, cool(), 0.04f, 26.0f);
    g.setColour(station::mixed(station::screen(), cool(), 0.18f));
    g.fillPath(ball);
    day.addCentredArc(earth.x, earth.y, 25.0f, 25.0f, 0.6f, 0.0f, juce::MathConstants<float>::pi, true);
    day.addCentredArc(earth.x, earth.y, 9.0f, 25.0f, 0.6f, juce::MathConstants<float>::pi, 0.0f, false);
    day.closeSubPath();
    g.setColour(station::mixed(cool(), juce::Colours::white, 0.2f));
    g.fillPath(day);
}
inline void paintMoon(juce::Graphics& g) {
    juce::Path ball;
    ball.addEllipse(around(moon, radius));
    station::glow(g, ball, light(), 0.045f, 62.0f);
    g.setGradientFill(juce::ColourGradient(rock(0.80f), moon.x - 74.0f, moon.y - 66.0f, rock(0.30f), moon.x - 40.0f, moon.y + 190.0f, true));
    g.fillPath(ball);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(ball);
        for (const auto& [x, y, r] : std::initializer_list<std::array<float, 3>>{{-118.0f, -50.0f, 24.0f}, {-68.0f, -98.0f, 13.0f}, {-110.0f, -102.0f, 7.0f}, {-138.0f, 2.0f, 6.0f}, {-128.0f, 32.0f, 13.0f},
                                                                                 {-88.0f, 14.0f, 9.0f}, {-90.0f, 82.0f, 21.0f}, {-54.0f, 128.0f, 11.0f}, {-108.0f, 118.0f, 6.0f}, {-82.0f, -26.0f, 5.0f}}) {
            const auto at = moon.translated(x, y);
            const float squash = juce::jmax(0.45f, std::sqrt(juce::jmax(0.0f, 1.0f - (x * x) / (radius * radius))));   // rounder towards the middle of the ball
            const auto crater = juce::Rectangle<float>(2.0f * r * squash, 2.0f * r).withCentre(at);
            g.setColour(rock(0.92f));
            g.fillEllipse(crater.translated(1.2f, 1.8f));
            g.setGradientFill(juce::ColourGradient(rock(0.30f), at.x, at.y - r, rock(0.56f), at.x, at.y + r, false));
            g.fillEllipse(crater);
        }
    }
    // The cut: bare rock, with a bright edge.
    const auto face = hollowPath(1.0f);
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.strokePath(face, juce::PathStrokeType(7.0f));
    station::shade(g, face, rock(0.40f), rock(0.17f));
    g.setColour(rock(0.95f));
    g.strokePath(face, juce::PathStrokeType(2.2f));
}

// Everything that does not move, in board coordinates.
inline void paintStill(juce::Graphics& g, const juce::String& effectName) {
    using station::Corners;
    const auto tint = moonlight();
    station::paintBody(g, effectName, "Hollow Moon", tint);
    station::paintDisplay(g, display, light(), cool(), [&] { paintSky(g); paintMoon(g); });
    station::paintDisplay(g, trace, light(), cool(), [&] {
        g.setColour(juce::Colours::white.withAlpha(0.16f));
        g.fillRect(plot.getX(), plot.getCentreY() - 0.6f, plot.getWidth(), 1.2f);
    });
    const juce::Rectangle<float> room(766.0f, 98.0f, 416.0f, 376.0f);
    station::paintPlate(g, station::cut(room, Corners{22.0f, 10.0f, 10.0f, 10.0f}));
    station::paintHeading(g, "Room", 794.0f, 123.0f, 1150.0f, tint);
    g.setColour(station::groove());
    g.fillRect(784.0f, 330.0f, 380.0f, 2.0f);
    g.setColour(station::sheen(0.07f));
    g.fillRect(784.0f, 332.0f, 380.0f, 1.0f);
    station::paintReadout(g, readout, 9.0f);
    station::paintHead(g, 56.0f, 678.0f, 0.34f, ui::colours::accent, station::screen());
    for (const auto& [x, y] : std::initializer_list<std::pair<float, float>>{{1170.0f, 111.0f}, {778.0f, 462.0f}, {1170.0f, 462.0f}}) station::paintScrew(g, x, y);
}

// ---- What moves ------------------------------------------------------------------------------------
struct Settings {
    double size{0.5}, damping{0.5}, width{1.0}, preDelayMs{10.0}, mix{0.25};
    bool operator==(const Settings&) const = default;
};

inline void paintCity(juce::Graphics& g, juce::Rectangle<float> hollow, float floor, double size, double mix) {
    const float grown = 0.55f + 0.45f * static_cast<float>(size), middle = hollow.getCentreX() - 2.0f;
    const auto dark = station::mixed(station::screen(), juce::Colours::black, 0.55f);
    std::array<bool, windowCount> lit{};
    for (int i = 0; i < litWindows(mix); ++i) lit[static_cast<std::size_t>(lightingOrder()[static_cast<std::size_t>(i)])] = true;
    g.setColour(dark);
    g.fillRect(hollow.withTop(floor));
    std::size_t window = 0;
    for (const auto& tower : towers) {
        const juce::Rectangle<float> r(middle + tower.x * grown, floor - tower.height * grown, tower.width * grown, tower.height * grown + 1.0f);
        g.setColour(dark);
        g.fillRect(r);
        const float across = r.getWidth() / static_cast<float>(tower.across), down = (r.getHeight() - 3.0f * grown) / static_cast<float>(tower.down);
        for (int row = 0; row < tower.down; ++row)
            for (int column = 0; column < tower.across; ++column, ++window) {
                const auto pane = juce::Rectangle<float>(5.0f * grown, 5.0f * grown).withCentre({r.getX() + across * (static_cast<float>(column) + 0.5f), r.getY() + 2.0f * grown + down * (static_cast<float>(row) + 0.5f)});
                if (lit[window]) { g.setColour(warm().withAlpha(0.22f)); g.fillRect(pane.expanded(2.0f * grown)); }
                g.setColour(lit[window] ? warm() : station::mixed(dark, light(), 0.20f));
                g.fillRect(pane);
            }
    }
}

// The room inside the moon, in board coordinates. `held`: the wall is being dragged or the pointer is on it.
inline void paintHollow(juce::Graphics& g, const Settings& now, const Decay& decay, bool held) {
    const float reach = reachFor(now.size), r = radius * reach;
    const auto hollow = hollowPath(reach);
    const auto source = lightFor(now.size);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(hollow);
        juce::ColourGradient air(station::mixed(station::screen(), light(), 0.78f), source.x, source.y, station::mixed(station::screen(), light(), 0.10f), source.x + r * 1.05f, source.y, true);
        air.addColour(0.45, station::mixed(station::screen(), light(), 0.42f));
        g.setGradientFill(air);
        g.fillPath(hollow);
        for (int i = 1; static_cast<float>(i) * ringGap * ringWidth(now.width) < 1.5f * r && i < 48; ++i) {
            const float bright = brightnessFor(decay.levelDb(decay.begins() + ringSeconds * i)), across = ringGap * static_cast<float>(i);
            if (bright <= 0.0f) break;
            g.setColour(station::mixed(light(), juce::Colours::white, 0.6f).withAlpha(0.9f * bright));
            g.drawEllipse(juce::Rectangle<float>(2.0f * across * ringWidth(now.width), 2.0f * across).withCentre(source), 1.8f);
        }
        const float core = 0.22f * r;
        g.setGradientFill(juce::ColourGradient(juce::Colours::white, source.x, source.y, juce::Colours::white.withAlpha(0.0f), source.x + core, source.y, true));
        g.fillEllipse(around(source, core));
        g.setColour(juce::Colours::white);
        g.fillEllipse(around(source, 0.055f * r + 2.0f));
        paintCity(g, hollow.getBounds(), moon.y + 0.62f * r, now.size, now.mix);
        g.setColour(juce::Colours::black.withAlpha(0.35f));   // the wall's own shadow
        g.strokePath(hollow, juce::PathStrokeType(9.0f));
    }
    if (held) station::glow(g, hollow, light(), 0.10f, 16.0f);
    g.setColour(held ? station::mixed(light(), juce::Colours::white, 0.45f) : light());
    g.strokePath(hollow, juce::PathStrokeType(2.4f));

    const auto handle = handleFor(now.size);
    g.setColour(rock(0.75f));
    g.drawLine({handle, {hintArea.getX() - 10.0f, hintArea.getCentreY()}}, 1.4f);
    juce::Path bead;
    bead.addEllipse(around(handle, 9.0f));
    station::glow(g, bead, light(), held ? 0.16f : 0.08f, 18.0f);
    g.setColour(juce::Colours::white);
    g.fillPath(bead);
    g.setColour(light());
    g.strokePath(bead, juce::PathStrokeType(4.0f));
}

// The trace and the words round the screens, in window coordinates.
inline void paintLive(juce::Graphics& g, const station::Board& board, const Decay& decay) {
    using juce::Justification;
    const float s = board.scale;
    const auto at = [&](juce::Rectangle<float> r) { return r * s; };
    const auto axis = axisFor(decay.ringsFor());
    const auto x = [&](double time) { return plot.getX() + static_cast<float>(time / axis.span) * plot.getWidth(); };
    const auto dim = station::readable(ui::colours::textDim, station::screen());

    // One bar every five units, as tall as the reverb is loud: the middle line is 60 dB down.
    juce::RectangleList<float> bars;
    for (float left = x(decay.begins()); left < x(decay.ringsFor()); left += 5.0f) {
        const float half = 0.5f * plot.getHeight() * brightnessFor(decay.levelDb((left - plot.getX()) / plot.getWidth() * axis.span));
        bars.addWithoutMerging(at({left, plot.getCentreY() - half, 3.0f, 2.0f * half}));
    }
    const auto wave = bars.toPath();
    station::glow(g, wave, light(), 0.03f, 9.0f * s);
    g.setGradientFill(juce::ColourGradient(station::mixed(light(), juce::Colours::white, 0.35f), x(0.0) * s, 0.0f, light(), x(decay.ringsFor()) * s, 0.0f, false));
    g.fillPath(wave);

    for (double time = axis.step; time < axis.span + 1.0e-6; time += axis.step) {
        g.setColour(juce::Colours::white.withAlpha(0.13f));
        g.fillRect(at({x(time) - 0.6f, plot.getY(), 1.2f, plot.getHeight()}));
        station::write(g, juce::String(time, axis.step < 1.0 ? 1 : 0) + " s", at({x(time) - 40.0f, plot.getBottom() + 3.0f, 80.0f, 18.0f}), 14.5f * s, dim, Justification::centred, false, 0.02f);
    }
    const float top = plot.getY() - 22.0f, end = x(decay.ringsFor());
    g.setColour(warm());
    g.fillRect(at({x(0.0) - 1.2f, top, 2.4f, plot.getBottom() - top}));
    station::write(g, "SOUND", at({x(0.0) + 8.0f, top - 1.0f, 100.0f, 18.0f}), 15.0f * s, warm(), Justification::centredLeft);
    g.setColour(cool());
    g.fillRect(at({end - 1.0f, top, 2.0f, plot.getBottom() - top}));
    station::write(g, "60 dB DOWN", at({end - 158.0f, top - 1.0f, 150.0f, 18.0f}), 15.0f * s, cool(), Justification::centredRight);

    for (std::size_t i = 0; i < readoutWords.size(); ++i) station::write(g, readoutWords[i], at(readoutWordAreas[i]), readoutWordSize * s, dim, Justification::centredLeft);
    station::write(g, seconds(decay.ringsFor()), at({1040.0f, 28.0f, 108.0f, 46.0f}), 31.0f * s, light(), Justification::centredRight, true, 0.0f);
    station::paintWords(g, board, "Hollow Moon", moonlight(), "The walls answer after", juce::String(juce::roundToInt(decay.begins() * 1000.0)) + " ms");
}
inline void paintHint(juce::Graphics& g, const station::Board& board) {
    const auto half = hintArea.withHeight(hintArea.getHeight() * 0.5f);
    station::write(g, hint[0], half * board.scale, hintSize * board.scale, rock(1.0f), juce::Justification::centredLeft, true);
    station::write(g, hint[1], half.translated(0.0f, half.getHeight()) * board.scale, hintSize * board.scale, station::readable(ui::colours::textDim, station::screen()), juce::Justification::centredLeft);
}

} // namespace alien::stock::hollowmoon
