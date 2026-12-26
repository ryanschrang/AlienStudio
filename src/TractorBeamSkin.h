#pragma once
// Tractor Beam: the synth editor's Field Station page for wavetable sounds. A saucer's beam holds one wave line for each
// frame of the table, the first at the foot, and a cow floats at the position being played: drag it to scan the table.
// Green is what is heard, the third lamp where the sweep takes it, and amber the frame being drawn in the harmonics
// screen. Nothing here follows the sound that is playing, which this window is never told; it shows the settings.
#include "FieldStationSynth.h"
#include "UiLocale.h"

namespace alien::tractorbeam {
namespace desk = synthstation;
namespace station = stock::station;

inline juce::Colour heardLamp() { return station::readable(ui::colours::accent, station::plate()); }
inline juce::Colour sweepLamp() { return station::readable(ui::colours::solo, station::plate()); }
inline juce::Colour drawLamp() { return station::readable(ui::colours::warning, station::plate()); }

// ---- What the synth does ------------------------------------------------------------------------------
// The table a note of `patch` reads, chosen as SynthEngine::noteOn chooses it.
struct Table {
    const float* data{};
    int frames{};
    bool own{};
    bool operator==(const Table&) const = default;
};
inline Table tableOf(const Patch& patch) {
    if (const auto* user = wavetable::userTables().get(patch.wtUser)) return {user->data.get(), user->frames, true};
    return {wavetable::tables().data.data(), wavetable::frames, false};
}
// The wave at `position`, in the copy that Audition's middle C reads (at 48 kHz: up to 64 harmonics).
inline double waveAt(const Table& table, double phase, double position) {
    static const int level = wavetable::levelFor(440.0 * std::exp2(-9.0 / 12.0) / 48000.0);
    return wavetable::readFrames(table.data, table.frames, phase, position, level);
}
inline double positionOf(int frames, int frame) { return frames > 1 ? static_cast<double>(frame) / (frames - 1) : 0.0; }
// How much of a frame (0 up) is in the wave at `position`.
inline double shareOf(int frames, double position, int frame) { return std::max(0.0, 1.0 - std::abs(std::clamp(position, 0.0, 1.0) * (frames - 1) - frame)); }
inline double sweepEnd(const Patch& patch) { return std::clamp(patch.wtPosition + patch.wtSweep, 0.0, 1.0); }
inline double settled(const Patch& patch) { return 3.0 * patch.wtTime; }   // the sweep slows down as it goes: 95 % of the way by then
struct Works { bool position, sweep, time; };
inline Works worksIn(const Patch& patch) {
    const bool scans = desk::wavetableScans(patch), moves = scans && sweepEnd(patch) != patch.wtPosition;
    return {scans, moves || (scans && patch.wtSweep == 0.0), moves};
}

// ---- What it is called ----------------------------------------------------------------------------------
using Words = std::pair<juce::String, juce::String>;   // a title and the line under it
inline juce::String say(locale::Id id, const juce::String& n = {}, const juce::String& m = {}) { return locale::tr(id).replace("{n}", n).replace("{m}", m); }
inline juce::String frameName(const Table& table, int frame) { return table.own ? juce::String(frame + 1) : juce::String(wavetable::frameNames[static_cast<std::size_t>(frame)]); }
inline Words heardWords(const Patch& patch) {
    const auto table = tableOf(patch);
    const double where = std::clamp(patch.wtPosition, 0.0, 1.0) * (table.frames - 1);
    const int nearest = juce::roundToInt(where), low = static_cast<int>(where);
    const auto same = desk::wavetableScans(patch) ? juce::String() : say(locale::Id::beamSame);
    if (std::abs(where - nearest) < 0.005) {   // the knob's steps can miss a frame by this much, which is under half a per cent
        const auto number = say(locale::Id::beamFrameOf, juce::String(nearest + 1), juce::String(table.frames));
        return table.own ? Words{number, same} : Words{frameName(table, nearest), number};
    }
    const int share = juce::roundToInt(100.0 * (where - low));
    return {say(locale::Id::beamBetween, juce::String(low + 1), juce::String(low + 2)),
            same.isNotEmpty() ? same : frameName(table, low) + ": " + juce::String(100 - share) + " %, " + frameName(table, low + 1) + ": " + juce::String(share) + " %"};
}
inline Words sweepWords(const Patch& patch) {
    if (!worksIn(patch).time) return {say(locale::Id::beamNoSweep), {}};
    const double end = sweepEnd(patch), wanted = patch.wtPosition + patch.wtSweep;
    const auto frame = juce::String(1.0 + end * (tableOf(patch).frames - 1), 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    return {say(wanted < -1.0e-9 || wanted > 1.0 + 1.0e-9 ? locale::Id::beamSweepEnd : locale::Id::beamSweepTo, frame), say(locale::Id::beamSweepTime, desk::valueText(desk::Unit::seconds, settled(patch)))};
}
inline juce::String tableWords(const Table& table) {
    return !table.own ? say(locale::Id::beamBuiltIn) : say(table.frames == 1 ? locale::Id::beamOwnOne : locale::Id::beamOwn, juce::String(table.frames));
}

// ---- Where things are, in board units ----------------------------------------------------------------------
inline const juce::Rectangle<float> scene{22.0f, 98.0f, 1316.0f, 422.0f}, heardScreen{1080.0f, 128.0f, 238.0f, 66.0f}, sweepScreen{1080.0f, 204.0f, 238.0f, 66.0f},
    tablePanel{888.0f, 530.0f, 450.0f, 234.0f}, cowRoom{620.0f, 140.0f, 220.0f, 330.0f};
inline constexpr float middle = 680.0f, hatch = 176.0f, ground = 488.0f, lowest = 462.0f, travel = 194.0f, scaleX = 950.0f;
inline constexpr float titleSize = 21.0f, detailSize = 16.0f, wordRoom = 214.0f, tableWordRoom = 200.0f;
inline float halfAt(float y) { return 60.0f + 154.0f * (y - hatch) / (ground - hatch); }   // half the beam's width
inline float waveY(double position) { return lowest - travel * static_cast<float>(position); }
// Above its wave and to the right, so that one of the two cycles drawn is always clear of it.
inline juce::Point<float> cowAt(double position) { return {middle + 0.45f * halfAt(waveY(position)), waveY(position) - 50.0f}; }

// ---- The cow --------------------------------------------------------------------------------------------------
inline void paintCow(juce::Graphics& g, juce::Point<float> at, float strength, bool held) {
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::rotation(-0.21f).translated(at));
    const auto hide = juce::Colour(0xffeef1f7), shadow = juce::Colour(0xff9aa6ba), dark = juce::Colour(0xff252b36), line = juce::Colour(0xff10141b);
    const auto rounded = [](float width) { return juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
    juce::Path limbs, tail, body, horns;
    for (const auto& [x, y, tx, ty] : std::initializer_list<std::array<float, 4>>{{-25, 10, -31, 31}, {-14, 12, -8, 32}, {15, 10, 27, 27}, {22, 6, 38, 17}}) { limbs.startNewSubPath(x, y); limbs.lineTo(tx, ty); }
    tail.startNewSubPath(-33.0f, -4.0f);
    tail.cubicTo(-47.0f, -4.0f, -42.0f, -22.0f, -54.0f, -23.0f);
    body.addRoundedRectangle(-37.0f, -17.0f, 68.0f, 34.0f, 15.0f);
    juce::Path head;
    head.addRoundedRectangle(24.0f, -30.0f, 24.0f, 24.0f, 8.0f);
    juce::Path muzzle;
    muzzle.addEllipse(39.0f, -23.0f, 17.0f, 14.0f);
    horns.startNewSubPath(28.0f, -28.0f); horns.lineTo(22.0f, -39.0f);
    horns.startNewSubPath(38.0f, -29.0f); horns.lineTo(41.0f, -40.0f);
    juce::Path whole;
    for (const auto* part : {&body, &head, &muzzle}) whole.addPath(*part);
    if (held) station::glow(g, whole, station::lit(ui::colours::accent), 0.12f * strength, 22.0f);
    // One dark outline behind everything keeps the cow clear of the waves on every theme.
    g.setColour(line.withAlpha(0.85f * strength));
    g.strokePath(limbs, rounded(11.0f)); g.strokePath(tail, rounded(6.0f)); g.strokePath(horns, rounded(6.5f)); g.strokePath(whole, rounded(3.4f));
    g.setColour(shadow.withAlpha(strength));
    g.strokePath(limbs, rounded(7.5f)); g.strokePath(tail, rounded(3.0f)); g.strokePath(horns, rounded(3.6f));
    g.setGradientFill(juce::ColourGradient(hide.withAlpha(strength), 0.0f, -17.0f, shadow.withAlpha(strength), 0.0f, 20.0f, false));
    g.fillPath(body);
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(body);
        g.setColour(dark.withAlpha(strength));
        g.fillEllipse(-38.0f, -14.0f, 25.0f, 21.0f);
        g.fillEllipse(-5.0f, -22.0f, 21.0f, 19.0f);
        g.fillEllipse(6.0f, 9.0f, 14.0f, 12.0f);
    }
    g.setColour(hide.withAlpha(strength));
    g.fillPath(head);
    g.setColour(juce::Colour(0xffff7fa6).withAlpha(strength));
    g.fillPath(muzzle);
    g.setColour(line.withAlpha(strength));
    g.fillEllipse(35.0f, -25.0f, 4.6f, 4.6f);
    g.fillEllipse(49.0f, -19.0f, 2.6f, 3.6f);
}
// The Position knob in another place: dragging, the wheel and a double-click all go to the knob, which plays and saves.
class Cow final : public juce::Component {
public:
    explicit Cow(juce::Slider& positionKnob) : position(positionKnob) {
        setName("Wavetable cow");
        setAccessible(false);   // the knob is already there to be read out
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }
    bool hitTest(int x, int y) override {
        const auto from = onBoard({static_cast<float>(x), static_cast<float>(y)}) - cowAt(position.getValue());
        return std::abs(from.x) < 48.0f && std::abs(from.y) < 36.0f;
    }
    void paint(juce::Graphics& g) override {
        g.addTransform(juce::AffineTransform::translation(-cowRoom.getX(), -cowRoom.getY()).scaled(unit()));
        paintCow(g, cowAt(position.getValue()), getProperties()["asleep"] ? 0.45f : 1.0f, isMouseOverOrDragging());
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override { grabbed = position.getValue(); }
    void mouseDrag(const juce::MouseEvent& e) override {
        position.setValue(grabbed + static_cast<double>(e.mouseDownPosition.y - e.position.y) / static_cast<double>(travel * unit()), juce::sendNotificationSync);
    }
    void mouseUp(const juce::MouseEvent&) override { repaint(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override { knob().mouseDoubleClick(e.getEventRelativeTo(&position)); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override { knob().mouseWheelMove(e.getEventRelativeTo(&position), wheel); }

private:
    juce::Component& knob() { return position; }
    float unit() const { return static_cast<float>(getWidth()) / cowRoom.getWidth(); }
    juce::Point<float> onBoard(juce::Point<float> here) const { return here / unit() + cowRoom.getPosition(); }
    juce::Slider& position;
    double grabbed{};
};

// The harmonics of the frame being drawn. `area` is where HarmonicBars::draw reads the mouse. Unlit, they are a first
// sketch for a table of your own, and not what is heard.
template <typename Levels> void paintBars(juce::Graphics& g, juce::Rectangle<float> all, juce::Rectangle<float> area, const Levels& levels, bool asleep) {
    station::paintReadout(g, all.reduced(1.0f), 5.0f);
    const float width = area.getWidth() / static_cast<float>(levels.size());
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    for (int i = 1; i < 4; ++i) g.fillRect(area.getX(), area.getY() + area.getHeight() * 0.25f * static_cast<float>(i), area.getWidth(), 1.0f);
    for (std::size_t h = 8; h < levels.size(); h += 8) g.fillRect(area.getX() + width * static_cast<float>(h), area.getY(), 1.0f, area.getHeight());
    const auto lamp = asleep ? desk::PartLook::faint().withAlpha(0.6f) : station::lit(ui::colours::warning);
    g.setGradientFill(juce::ColourGradient(station::mixed(lamp, juce::Colours::white, asleep ? 0.0f : 0.3f), 0.0f, area.getY(), lamp, 0.0f, area.getBottom(), false));
    for (std::size_t h = 0; h < levels.size(); ++h) {
        const float height = area.getHeight() * levels[h];
        if (height > 0.0f) g.fillRect(area.getX() + width * static_cast<float>(h) + 0.5f, area.getBottom() - height, std::max(1.0f, width - 1.0f), height);
    }
    if (asleep) station::write(g, say(locale::Id::beamDrawHint), area.withTrimmedLeft(width * 3.0f), area.getHeight() * 0.17f, desk::PartLook::words(), juce::Justification::centred, false, 0.03f);
}

// ---- The page ----------------------------------------------------------------------------------------------------
class Page final : public desk::Page {
public:
    juce::String name() const override { return "Tractor Beam"; }
    juce::Colour lamp() const override { return heardLamp(); }
    const std::vector<desk::Part>& parts() const override {
        using desk::Kind;
        static const auto all = [] {
            std::vector<desk::Part> made;
            const auto knob = [&](const char* key, const char* caption, float x, juce::Colour (*lamp)()) { made.push_back({key, Kind::knob, caption, {x, 584.0f, 112.0f, 160.0f}, lamp}); };
            knob("wtPosition", "Position", 35.0f, heardLamp);
            knob("wtSweep", "Sweep", 151.0f, sweepLamp);
            knob("wtTime", "Sweep time", 267.0f, sweepLamp);
            knob("cutoff", "Cutoff", 404.0f, heardLamp);
            knob("resonance", "Resonance", 520.0f, heardLamp);
            knob("attack", "Attack", 648.0f, heardLamp);
            knob("release", "Release", 764.0f, heardLamp);
            made.push_back({"cow", Kind::list, {}, cowRoom, heardLamp});
            made.push_back({"tableBars", Kind::list, {}, {904.0f, 570.0f, 418.0f, 104.0f}, drawLamp});
            made.push_back({"tableFrame", Kind::amount, {}, {974.0f, 680.0f, 348.0f, 28.0f}, drawLamp});
            float x = 902.0f;
            for (const auto& [key, width] : std::initializer_list<std::pair<const char*, float>>{{"tableImport", 130.0f}, {"tableBuiltIn", 90.0f}, {"tableAdd", 104.0f}, {"tableRemove", 86.0f}}) {
                made.push_back({key, Kind::list, {}, {x, 713.0f, width, 40.0f}, drawLamp});
                x += width + 4.0f;
            }
            return made;
        }();
        return all;
    }

    void follow(desk::Desk& on, const Patch& patch) override {
        const auto works = worksIn(patch);
        State next;
        next.table = tableOf(patch);
        next.position = std::clamp(patch.wtPosition, 0.0, 1.0);
        next.end = works.time ? sweepEnd(patch) : next.position;
        next.drawing = next.table.own ? std::clamp(juce::roundToInt(on.part<juce::Slider>("tableFrame").getValue()), 1, next.table.frames) : 0;
        next.scans = works.position;
        next.heard = heardWords(patch); next.sweep = sweepWords(patch);
        on.sleep("wtPosition", !works.position); on.sleep("cow", !works.position);
        on.sleep("wtSweep", !works.sweep); on.sleep("wtTime", !works.time);
        on.sleep("tableBars", !next.table.own); on.sleep("tableFrame", next.table.frames < 2 || !next.table.own);
        if (next == now) return;
        if (next.table != now.table) {
            lines.clear();
            for (int f = 0; f < next.table.frames; ++f) lines.push_back(lineAt(next.table, positionOf(next.table.frames, f)));
            on.redraw(tablePanel);
        }
        if (next.table != now.table || next.position != now.position) heardLine = lineAt(next.table, next.position);
        on.redraw(scene);
        now = next;
    }

    void paintStill(juce::Graphics& g) const override {
        const auto left = station::lit(ui::colours::accent), right = station::lit(ui::colours::solo);
        station::paintDisplay(g, scene, left, right, [&] { paintNight(g); paintBeam(g); paintSaucer(g); });
        station::paintReadout(g, heardScreen); station::paintReadout(g, sweepScreen);
        desk::paintPanel(g, {22.0f, 530.0f, 370.0f, 234.0f}, "Scan", heardLamp(), 376.0f);
        desk::paintPanel(g, {400.0f, 530.0f, 236.0f, 234.0f}, "Filter", heardLamp(), 620.0f);
        desk::paintPanel(g, {644.0f, 530.0f, 236.0f, 234.0f}, "Volume", heardLamp(), 864.0f);
        desk::paintPanel(g, tablePanel, "64 harmonics", drawLamp(), 0.0f);
    }

    void paintLive(juce::Graphics& g) const override {
        if (g.clipRegionIntersects(tablePanel.toNearestInt())) {
            station::write(g, tableWords(now.table), {tablePanel.getRight() - 16.0f - tableWordRoom, 543.0f, tableWordRoom, 22.0f}, detailSize, ui::colours::text, juce::Justification::centredRight, false, 0.03f);
            station::write(g, say(locale::Id::beamFrame).toUpperCase(), {904.0f, 684.0f, 68.0f, 20.0f}, 16.0f, now.drawing > 0 ? drawLamp() : ui::colours::textFaint, juce::Justification::centredLeft, false, 0.06f);
        }
        if (g.clipRegionIntersects(scene.toNearestInt())) paintScan(g);
    }

private:
    struct State {
        Table table;
        double position{}, end{};
        int drawing{};   // the frame shown in the harmonics screen, 1 up, or 0 while the built-in table plays
        bool scans{};
        Words heard, sweep;
        bool operator==(const State&) const = default;
    };
    State now;
    std::vector<juce::Path> lines;
    juce::Path heardLine;

    // Two cycles across the beam, as tall as the room between two frames allows.
    static juce::Path lineAt(const Table& table, double position) {
        const float y = waveY(position), half = halfAt(y) - 9.0f, tall = juce::jmin(15.0f, table.frames > 1 ? 0.37f * travel / static_cast<float>(table.frames - 1) : 15.0f);
        juce::Path line;
        constexpr int steps = 512;
        for (int i = 0; i <= steps; ++i) {
            const double phase = 2.0 * i / steps;
            const juce::Point<float> at{middle + half * (2.0f * static_cast<float>(i) / steps - 1.0f), y - tall * static_cast<float>(waveAt(table, phase - std::floor(phase), position))};
            if (i == 0) line.startNewSubPath(at); else line.lineTo(at);
        }
        return line;
    }
    static void dots(juce::Graphics& g, float from, float to, float y, juce::Colour colour) {
        g.setColour(colour);
        for (float x = from; x < to; x += 9.0f) g.fillEllipse(x, y - 1.3f, 2.6f, 2.6f);
    }

    void paintScan(juce::Graphics& g) const {
        const auto light = station::lit(ui::colours::accent), amber = station::lit(ui::colours::warning), third = station::lit(ui::colours::solo);
        const auto bright = station::mixed(light, juce::Colours::white, 0.75f);
        const auto pen = [](float width) { return juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
        const int frames = now.table.frames;
        const float y = waveY(now.position), end = waveY(now.end);
        // The hull's lights: one for each frame, as bright as its share in what is heard.
        for (int f = 0; f < frames; ++f) {
            const float x = 158.0f * (2.0f * (static_cast<float>(f) + 0.5f) / static_cast<float>(frames) - 1.0f), share = static_cast<float>(shareOf(frames, now.position, f));
            const auto lamp = juce::Rectangle<float>(11.0f, 9.0f).withCentre({middle + x, 151.0f + 9.0f * (1.0f - x * x / 36100.0f)});
            g.setColour(juce::Colours::black.withAlpha(0.7f));
            g.fillEllipse(lamp.expanded(1.6f));
            juce::Path bulb;
            bulb.addEllipse(lamp);
            if (share > 0.01f) station::glow(g, bulb, light, 0.13f * share, 18.0f);
            g.setColour(station::mixed(station::mixed(station::screen(), light, 0.28f), bright, share));
            g.fillPath(bulb);
        }
        // The table's frames, and the one being drawn.
        for (int f = 0; f < frames; ++f) {
            const auto& line = lines[static_cast<std::size_t>(f)];
            const bool drawing = f + 1 == now.drawing;
            if (drawing) station::glow(g, line, amber, 0.05f, 12.0f);
            g.setColour(drawing ? amber : light.withAlpha(0.62f));
            g.strokePath(line, pen(drawing ? 2.4f : 1.7f));
        }
        if (now.drawing > 0) {
            const float at = waveY(positionOf(frames, now.drawing - 1)), edge = middle - halfAt(at);
            dots(g, 392.0f, edge - 6.0f, at, amber);
            station::write(g, say(locale::Id::beamDrawing, juce::String(now.drawing)).toUpperCase(), {214.0f, at - 11.0f, 170.0f, 22.0f}, 17.0f, amber, juce::Justification::centredRight, true, 0.06f);
        }
        station::glow(g, heardLine, bright, 0.07f, 16.0f);
        g.setColour(bright);
        g.strokePath(heardLine, pen(2.8f));

        // The scale: a mark for each frame, where the position is, and where the sweep takes it.
        const auto quiet = desk::PartLook::faint();
        g.setColour(quiet);
        g.fillRect(scaleX - 1.0f, waveY(1.0) - 14.0f, 2.0f, travel + 28.0f);
        for (int f = 0; f < frames; ++f) {
            const float at = waveY(positionOf(frames, f)), share = static_cast<float>(shareOf(frames, now.position, f));
            const auto colour = station::mixed(quiet, bright, share);
            g.setColour(quiet);
            g.fillRect(scaleX - 7.0f, at - 1.0f, 14.0f, 2.0f);
            station::write(g, juce::String(f + 1), {scaleX + 18.0f, at - 11.0f, 22.0f, 22.0f}, 18.0f, colour, juce::Justification::centredLeft, true, 0.0f);
            if (!now.table.own) station::write(g, frameName(now.table, f), {scaleX + 40.0f, at - 11.0f, 88.0f, 22.0f}, 17.0f, colour, juce::Justification::centredLeft, false, 0.04f);
        }
        dots(g, middle + halfAt(y) + 6.0f, scaleX - 14.0f, y, light);
        if (now.end != now.position) {
            const float way = end < y ? -1.0f : 1.0f, x = scaleX - 16.0f;
            juce::Path arrow;
            arrow.startNewSubPath(x, y); arrow.lineTo(x, end);
            const float barb = juce::jmin(9.0f, std::abs(end - y));
            arrow.startNewSubPath(x - 6.0f, end - way * barb); arrow.lineTo(x, end); arrow.lineTo(x + 6.0f, end - way * barb);
            station::glow(g, arrow, third, 0.07f, 12.0f);
            g.setColour(third);
            g.strokePath(arrow, pen(2.6f));
            g.drawEllipse(juce::Rectangle<float>(11.0f, 11.0f).withCentre({scaleX, end}), 2.2f);
        }
        juce::Path marker;
        marker.addEllipse(juce::Rectangle<float>(17.0f, 17.0f).withCentre({scaleX, y}));
        station::glow(g, marker, light, 0.09f, 16.0f);
        g.setColour(now.scans ? light : quiet);
        g.fillPath(marker);
        g.setColour(juce::Colours::white);
        g.fillEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre({scaleX, y}));

        const auto screenful = [&](juce::Rectangle<float> r, const Words& words, juce::Colour colour) {
            const auto inside = r.withSizeKeepingCentre(wordRoom, r.getHeight());
            const bool two = words.second.isNotEmpty();
            station::write(g, words.first.toUpperCase(), inside.withHeight(two ? 36.0f : r.getHeight()).translated(0.0f, two ? 3.0f : 0.0f), titleSize, colour, juce::Justification::centredLeft, true, 0.03f);
            if (two) station::write(g, words.second, inside.withTrimmedTop(36.0f).withHeight(22.0f), detailSize, desk::PartLook::words(), juce::Justification::centredLeft, false, 0.03f);
        };
        screenful(heardScreen, now.heard, light);
        screenful(sweepScreen, now.sweep, now.end != now.position ? third : quiet);
        station::write(g, say(locale::Id::beamDrag), {heardScreen.getX() + 12.0f, 278.0f, wordRoom, 22.0f}, detailSize, desk::PartLook::words(), juce::Justification::centredLeft, false, 0.03f);
    }

    // ---- Decoration: the night, the beam's light and the saucer
    static void paintNight(juce::Graphics& g) {
        const auto light = station::lit(ui::colours::accent), night = station::screen();
        juce::Random random(1897);
        for (int i = 0; i < 170; ++i) {
            const float x = scene.getX() + scene.getWidth() * random.nextFloat(), y = scene.getY() + 330.0f * random.nextFloat(), size = 1.0f + 1.7f * random.nextFloat();
            g.setColour(juce::Colours::white.withAlpha(0.12f + 0.5f * random.nextFloat()));
            g.fillEllipse(x, y, size, size);
        }
        // A ringed planet: the ring's far half behind it, the near half in front.
        const juce::Point<float> planet{166.0f, 214.0f};
        const auto ring = [&](bool front) {
            juce::Path half;
            half.addCentredArc(planet.x, planet.y, 104.0f, 22.0f, -0.32f, juce::MathConstants<float>::halfPi * (front ? 1.0f : 3.0f), juce::MathConstants<float>::halfPi * (front ? 3.0f : 5.0f), true);
            g.setColour(station::mixed(night, juce::Colours::white, front ? 0.5f : 0.28f));
            g.strokePath(half, juce::PathStrokeType(4.0f));
        };
        ring(false);
        g.setGradientFill(juce::ColourGradient(station::mixed(night, juce::Colours::white, 0.34f), planet.x + 34.0f, planet.y - 40.0f, station::mixed(night, juce::Colours::white, 0.04f), planet.x - 44.0f, planet.y + 48.0f, true));
        g.fillEllipse(juce::Rectangle<float>(124.0f, 124.0f).withCentre(planet));
        ring(true);
        for (int layer = 0; layer < 2; ++layer) {   // hills
            juce::Path hill;
            const float base = layer == 0 ? 424.0f : 462.0f;
            hill.startNewSubPath(scene.getX(), scene.getBottom());
            for (float x = scene.getX(); x <= scene.getRight(); x += 6.0f)
                hill.lineTo(x, base + (layer == 0 ? 15.0f * std::sin(x * 0.0083f + 1.0f) + 6.0f * std::sin(x * 0.021f) : 9.0f * std::sin(x * 0.0061f + 3.0f)));
            hill.lineTo(scene.getRight(), scene.getBottom());
            hill.closeSubPath();
            g.setGradientFill(juce::ColourGradient(station::mixed(night, light, layer == 0 ? 0.12f : 0.09f), middle, base, station::mixed(night, juce::Colours::black, 0.3f), scene.getX() - 200.0f, base, true));
            g.fillPath(hill);
            g.setColour(station::mixed(night, juce::Colours::white, layer == 0 ? 0.16f : 0.26f));
            g.strokePath(hill, juce::PathStrokeType(1.4f));
        }
    }
    static void paintBeam(juce::Graphics& g) {
        const auto light = station::lit(ui::colours::accent);
        juce::ColourGradient pool(light.withAlpha(0.42f), middle, ground, light.withAlpha(0.0f), middle + 330.0f, ground, true);
        {
            juce::Graphics::ScopedSaveState state(g);
            g.addTransform(juce::AffineTransform::scale(1.0f, 0.12f, middle, ground));
            g.setGradientFill(pool);
            g.fillEllipse(juce::Rectangle<float>(660.0f, 660.0f).withCentre({middle, ground}));
        }
        const auto cone = [](float wider) {
            juce::Path p;
            p.addQuadrilateral(middle - 60.0f - wider * 0.3f, hatch, middle + 60.0f + wider * 0.3f, hatch, middle + 214.0f + wider, ground, middle - 214.0f - wider, ground);
            return p;
        };
        for (const float wider : {30.0f, 15.0f, 0.0f}) {
            const float strength = wider == 0.0f ? 1.0f : 0.16f;
            g.setGradientFill(juce::ColourGradient(light.withAlpha(0.42f * strength), 0.0f, hatch, light.withAlpha(0.13f * strength), 0.0f, ground, false));
            g.fillPath(cone(wider));
        }
        g.setColour(light.withAlpha(0.5f));
        g.strokePath(cone(0.0f), juce::PathStrokeType(1.3f));
        g.setColour(light.withAlpha(0.2f));
        g.fillEllipse(juce::Rectangle<float>(428.0f, 24.0f).withCentre({middle, ground}));
    }
    static void paintSaucer(juce::Graphics& g) {
        const auto light = station::lit(ui::colours::accent), black = juce::Colours::black;
        const auto metal = station::darkTheme() ? station::plate() : station::mixed(station::plate(), black, 0.45f);
        juce::Path dome;
        dome.addCentredArc(middle, 143.0f, 68.0f, 33.0f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        dome.closeSubPath();
        station::shade(g, dome, station::mixed(light, juce::Colours::white, 0.3f), station::mixed(station::screen(), light, 0.35f));
        g.setColour(juce::Colours::white.withAlpha(0.7f));
        juce::Path shine;
        shine.addCentredArc(middle, 143.0f, 56.0f, 24.0f, 0.0f, -1.15f, -0.45f, true);
        g.strokePath(shine, juce::PathStrokeType(3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path hull;
        hull.startNewSubPath(middle - 206.0f, 152.0f);
        hull.quadraticTo(middle, 116.0f, middle + 206.0f, 152.0f);
        hull.quadraticTo(middle, 200.0f, middle - 206.0f, 152.0f);
        hull.closeSubPath();
        station::paintPlate(g, hull, station::mixed(metal, juce::Colours::white, 0.3f), station::mixed(metal, black, 0.55f));
        for (const float x : {-170.0f, 170.0f, -92.0f, 92.0f}) {   // seams over the top of the hull
            g.setColour(black.withAlpha(0.35f));
            const float top = 134.0f + 18.0f * x * x / 42436.0f;
            g.drawLine(middle + x * 0.94f, top + 1.0f, middle + x, top + 11.0f, 1.4f);
        }
        juce::Path door;
        door.addEllipse(juce::Rectangle<float>(124.0f, 13.0f).withCentre({middle, hatch}));
        station::glow(g, door, light, 0.09f, 26.0f);
        g.setColour(station::mixed(light, juce::Colours::white, 0.35f));
        g.fillPath(door);
    }
};
} // namespace alien::tractorbeam
