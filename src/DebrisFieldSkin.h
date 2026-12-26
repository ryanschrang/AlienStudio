#pragma once
// Debris Field: the synth editor's Field Station page for struck sounds (Waveform::modal). Four pieces of wreckage choose
// the material, and the screen shows the tones the chosen one rings at when Audition C4 strikes it. The first part works
// those tones out as SynthEngine plays them (noteOn, tuneModes, modalSample, tuneFilter); the tests compare the two.
#include "FieldStationSynth.h"
#include "UiLocale.h"
#include <complex>

namespace alien::debrisfield {
namespace desk = synthstation;
namespace station = stock::station;

// ---- The tones of a struck material -----------------------------------------------------------
inline constexpr double middleC = 261.6255653005986, auditionVelocity = 0.65;   // what Audition C4 plays
struct Tone {
    double ratio{}, level{}, seconds{};   // times the note; amplitude as the mallet leaves it, filter included; time to fall to 1/e
    bool heard{};                         // the engine leaves out a tone at or past 0.45 of the sample rate
    bool operator==(const Tone&) const = default;
    double levelAfter(double time) const { return level * std::exp(-time / seconds); }
};
struct Tones {
    std::array<Tone, modal::modes> tone;
    int count{};
    bool operator==(const Tones&) const = default;
    double loudest() const {
        double top = 0.0;
        for (int i = 0; i < count; ++i) top = std::max(top, tone[static_cast<std::size_t>(i)].level);
        return top;
    }
};
// How many samples the mallet pushes for: a harder mallet or a harder hit is a shorter push, which reaches higher tones.
inline int strikeSamples(const Patch& patch, double velocity, double rate) {
    const double hard = std::clamp(patch.hardness * (0.6 + 0.4 * velocity) + 0.25 * velocity, 0.0, 1.0);
    return std::max(1, static_cast<int>(std::lround(rate * (0.004 - 0.0037 * hard))));
}
// What the voice's filter lets through at `hz`, at its set cutoff (a filter envelope or a modulation slot can move it).
inline double filterGain(const Patch& patch, double hz, double rate) {
    constexpr double pi = juce::MathConstants<double>::pi;
    const double cutoff = std::clamp(patch.cutoff, 20.0, rate * 0.45), c = 1.0 - std::exp(-2.0 * pi * cutoff / rate);
    const std::complex<double> one = c / (1.0 - (1.0 - c) * std::polar(1.0, -2.0 * pi * hz / rate));
    if (patch.resonance <= 0.0) return std::abs(one);
    const double k = 1.0 / (0.7071067811865476 * std::pow(12.0 / 0.7071067811865476, patch.resonance));
    const std::complex<double> s{0.0, std::tan(pi * hz / rate) / std::tan(pi * cutoff / rate)};
    return std::abs(one + std::min(1.0, 4.0 * patch.resonance) * (1.0 / (s * s + k * s + 1.0) - one));
}
inline Tones tonesOf(const Patch& patch, double note = middleC, double velocity = auditionVelocity, double rate = 48000.0) {
    constexpr double turn = juce::MathConstants<double>::twoPi;
    const auto& body = modal::materials[static_cast<std::size_t>(std::clamp(patch.material, 0, modal::materialCount - 1))];
    const int push = strikeSamples(patch, velocity, rate);
    Tones out;
    for (std::size_t i = 0; i < out.tone.size() && body.ratio[i] > 0.0; ++i) {
        auto& tone = out.tone[i];
        ++out.count;
        tone.ratio = body.ratio[i];
        tone.seconds = std::max(0.001, patch.ring / std::pow(tone.ratio, body.damping));
        const double step = tone.ratio * note / rate;
        tone.heard = step < 0.45;
        if (!tone.heard) continue;
        std::complex<double> reached;   // the push, as this tone's resonator gathers it while it already fades
        for (int n = 0; n < push; ++n)
            reached += (1.0 - std::cos(turn * (n + 0.5) / push)) / push * std::exp(-(push - 1 - n) / (tone.seconds * rate)) * std::polar(1.0, -turn * step * n);
        tone.level = body.amplitude[i] * std::abs(reached) * filterGain(patch, tone.ratio * note, rate);
    }
    return out;
}
// The screen's scale: decibels under the loudest tone, down to -60.
inline constexpr double lowestDb = -60.0;
inline float heightOf(double level, double loudest) {   // 0 to 1
    return level > 0.0 && loudest > 0.0 ? static_cast<float>(std::clamp(1.0 - 20.0 * std::log10(level / loudest) / lowestDb, 0.0, 1.0)) : 0.0f;
}
inline constexpr std::array<double, 3> later{0.1, 0.3, 1.0};   // seconds after the strike, for the fills under each peak

inline juce::String ratioText(double ratio) { return ui::utf8("\xc3\x97") + juce::String(ratio, 2).trimCharactersAtEnd("0").trimCharactersAtEnd("."); }
inline juce::String secondsText(double seconds) {   // three figures at most
    if (seconds < 0.00995) return juce::String(seconds * 1000.0, 1) + " ms";
    if (seconds < 0.9995) return juce::String(juce::roundToInt(seconds * 1000.0)) + " ms";
    return juce::String(seconds, seconds < 9.995 ? 2 : 1) + " s";
}

// ---- Where things are, in board units -------------------------------------------------------------
inline juce::Rectangle<float> pieceArea(int index) { return {22.0f + 398.0f * static_cast<float>(index % 2), 98.0f + 339.0f * static_cast<float>(index / 2), 386.0f, 327.0f}; }
inline juce::Rectangle<float> bayArea(int index) { return pieceArea(index).withTrimmedBottom(70.0f).withTrimmedTop(14.0f).reduced(14.0f, 0.0f); }
inline const juce::Rectangle<float> ringScreen{834.0f, 144.0f, 488.0f, 240.0f}, ringPlot{884.0f, 168.0f, 424.0f, 150.0f};
inline float ratioX(double ratio) {   // the same distance for every octave, with room for every material
    return ringPlot.getX() + ringPlot.getWidth() * static_cast<float>(std::log(ratio / 0.85) / std::log(16.0 / 0.85));
}

// ---- Colours ------------------------------------------------------------------------------------------
inline juce::Colour mainLamp() { return station::readable(ui::colours::accent, station::plate()); }
inline juce::Colour volumeLamp() { return station::readable(ui::colours::warning, station::plate()); }
inline juce::Colour pieceLight(int material) {   // on the dark of a bay or the screen
    switch (material) {
        case 0: return station::lit(ui::colours::warning);
        case 1: return juce::Colour(0xffc9d6e6);
        case 2: return station::lit(ui::colours::accent);
        default: return station::lit(ui::colours::solo);
    }
}

// ---- The wreckage: small solid shapes, turned and lit -------------------------------------------------
struct Spot { float x{}, y{}, z{}; };   // y points down, z towards the viewer
inline Spot operator+(Spot a, Spot b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Spot operator-(Spot a, Spot b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Spot operator*(Spot a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Spot a, Spot b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Spot cross(Spot a, Spot b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Spot unit(Spot a) { const float l = std::sqrt(dot(a, a)); return l > 1.0e-6f ? a * (1.0f / l) : Spot{0.0f, 0.0f, 1.0f}; }
inline Spot turned(Spot p, float yaw, float pitch, float roll) {
    p = {p.x * std::cos(yaw) + p.z * std::sin(yaw), p.y, p.z * std::cos(yaw) - p.x * std::sin(yaw)};
    p = {p.x, p.y * std::cos(pitch) - p.z * std::sin(pitch), p.y * std::sin(pitch) + p.z * std::cos(pitch)};
    return {p.x * std::cos(roll) - p.y * std::sin(roll), p.x * std::sin(roll) + p.y * std::cos(roll), p.z};
}
struct Facet { std::array<Spot, 4> at; float tint; int part; };   // `part` is which stuff it is made of
using Ring = std::vector<Spot>;
struct Solid {
    std::vector<Facet> facets;
    // Covers the way from ring to ring. `tint(along, around)` below 0 leaves a hole.
    template <typename Tint> void cover(const std::vector<Ring>& rings, int part, Tint&& tint) {
        for (std::size_t i = 0; i + 1 < rings.size(); ++i)
            for (std::size_t j = 0; j < rings[i].size(); ++j) {
                const std::size_t next = (j + 1) % rings[i].size();
                if (const float t = tint(i, j); t >= 0.0f) facets.push_back({{rings[i][j], rings[i][next], rings[i + 1][next], rings[i + 1][j]}, t, part});
            }
    }
    void close(const Ring& ring, int part, float tint, Spot push = {}) {   // the end of a bar
        Spot middle = push;
        for (const auto& p : ring) middle = middle + p * (1.0f / static_cast<float>(ring.size()));
        for (std::size_t j = 0; j < ring.size(); ++j) facets.push_back({{ring[j], ring[(j + 1) % ring.size()], middle, middle}, tint, part});
    }
    void turn(float yaw, float pitch, float roll, Spot move = {}) { for (auto& f : facets) for (auto& p : f.at) p = turned(p, yaw, pitch, roll) + move; }
    void finish() {   // far parts first
        const auto depth = [](const Facet& f) { return f.at[0].z + f.at[1].z + f.at[2].z + f.at[3].z; };
        std::stable_sort(facets.begin(), facets.end(), [&](const Facet& a, const Facet& b) { return depth(a) < depth(b); });
    }
};

inline Solid woodenBar() {   // a beam, broken off at one end
    juce::Random random(3);
    constexpr int sides = 24, along = 8;
    std::vector<Ring> rings(along + 1);
    std::array<float, sides> grain{}, start{}, end{};
    for (std::size_t j = 0; j < sides; ++j) { grain[j] = 0.78f + 0.4f * random.nextFloat(); start[j] = 5.0f * random.nextFloat(); end[j] = 46.0f * random.nextFloat() - 6.0f; }
    for (std::size_t i = 0; i < rings.size(); ++i)
        for (std::size_t j = 0; j < sides; ++j) {
            const float t = static_cast<float>(j % 6) / 6.0f * 2.0f - 1.0f, part = static_cast<float>(i) / along;
            const std::array<juce::Point<float>, 4> edge{{{t, -1.0f}, {1.0f, t}, {-t, 1.0f}, {-1.0f, -t}}};
            const auto at = edge[j / 6];
            const float x = -122.0f + 214.0f * part + (i == 0 ? start[j] : i == along ? end[j] : 0.0f), worn = 1.0f + 0.025f * std::sin(5.0f * part + static_cast<float>(j));
            rings[i].push_back({x, at.y * 29.0f * worn, at.x * 41.0f * worn});
        }
    Solid beam;
    beam.cover(rings, 0, [&](std::size_t, std::size_t j) { return grain[j]; });
    beam.close(rings.front(), 1, 0.95f);
    beam.close(rings.back(), 1, 1.12f, {-16.0f, 0.0f, 0.0f});
    beam.turn(0.62f, 0.52f, -0.16f, {4.0f, 0.0f, 0.0f});
    beam.finish();
    return beam;
}
inline Solid metalBar() {   // a flat bar, twisted and torn
    juce::Random random(11);
    constexpr int sides = 16, along = 60;
    std::vector<Ring> rings(along + 1);
    std::array<float, sides> tornA{}, tornB{};
    for (std::size_t j = 0; j < sides; ++j) { tornA[j] = 16.0f * random.nextFloat(); tornB[j] = 16.0f * random.nextFloat(); }
    for (std::size_t i = 0; i < rings.size(); ++i) {
        const float part = static_cast<float>(i) / along, twist = 0.35f + 2.5f * part, bend = 15.0f * std::sin(5.2f * part - 0.8f);
        for (std::size_t j = 0; j < sides; ++j) {
            const float a = juce::MathConstants<float>::twoPi * static_cast<float>(j) / sides, c = std::cos(a), s = std::sin(a);
            const float wide = 39.0f * std::copysign(std::pow(std::abs(c), 0.45f), c), thick = 8.0f * std::copysign(std::pow(std::abs(s), 0.45f), s);
            rings[i].push_back({-132.0f + 264.0f * part + (i == 0 ? tornA[j] : i == along ? -tornB[j] : 0.0f),
                                wide * std::sin(twist) + thick * std::cos(twist) + bend, wide * std::cos(twist) - thick * std::sin(twist)});
        }
    }
    Solid bar;
    bar.cover(rings, 0, [](std::size_t, std::size_t) { return 1.0f; });
    bar.close(rings.front(), 0, 0.6f);
    bar.close(rings.back(), 0, 0.6f);
    bar.turn(0.3f, 0.35f, -0.2f);
    bar.finish();
    return bar;
}
inline Solid glassShards() {   // one long splinter and two small ones
    Solid all;
    juce::Random random(29);
    const auto shard = [&](float length, float thick, int sides, float yaw, float pitch, float roll, Spot at) {
        const std::array<std::pair<float, float>, 4> shape{{{-0.5f, 0.05f}, {-0.2f, 0.8f}, {0.24f, 1.0f}, {0.5f, 0.16f}}};
        std::vector<Ring> rings;
        for (const auto& [x, r] : shape) {
            Ring ring;
            for (int j = 0; j < sides; ++j) {
                const float a = juce::MathConstants<float>::twoPi * static_cast<float>(j) / static_cast<float>(sides), size = r * thick * (0.75f + 0.45f * random.nextFloat());
                ring.push_back({length * (x + (r > 0.3f ? 0.12f * (random.nextFloat() - 0.5f) : 0.0f)), size * std::sin(a), 0.62f * size * std::cos(a)});
            }
            rings.push_back(ring);
        }
        Solid one;
        one.cover(rings, 0, [&](std::size_t, std::size_t) { return 0.8f + 0.4f * random.nextFloat(); });
        one.close(rings.front(), 0, 1.0f);
        one.close(rings.back(), 0, 1.0f);
        one.turn(yaw, pitch, roll, at);
        all.facets.insert(all.facets.end(), one.facets.begin(), one.facets.end());
    };
    shard(246.0f, 58.0f, 6, 0.25f, 0.4f, -0.42f, {-4.0f, 2.0f, 0.0f});
    shard(92.0f, 21.0f, 5, -0.4f, 0.7f, 0.75f, {88.0f, 62.0f, 40.0f});
    shard(66.0f, 17.0f, 5, 0.5f, 0.2f, -1.15f, {-104.0f, -46.0f, -40.0f});
    all.finish();
    return all;
}
inline Solid membrane() {   // a skin on its hoop, caught in a wave and torn at the edge
    constexpr int around = 64, out = 12;
    constexpr float radius = 116.0f, tearAt = 5.55f, whole = juce::MathConstants<float>::twoPi;
    const auto fromTear = [&](float a) { const float d = std::abs(a - tearAt); return std::min(d, whole - d); };
    std::vector<Ring> skin(out + 1), hoop(9);
    for (std::size_t j = 0; j < around; ++j) {
        const float a = whole * static_cast<float>(j) / around;
        for (std::size_t i = 0; i < skin.size(); ++i) {
            const float r = static_cast<float>(i) / out, curl = 30.0f * r * r * std::exp(-fromTear(a) * fromTear(a) / 0.09f);
            skin[i].push_back({radius * 0.97f * r * std::cos(a), -12.0f * std::cos(8.2f * r) * (1.0f - 0.7f * r * r) - curl, radius * 0.97f * r * std::sin(a)});
        }
        for (std::size_t i = 0; i < hoop.size(); ++i) {
            const float b = whole * static_cast<float>(i) / 8.0f, r = radius + 6.0f * std::cos(b);
            hoop[i].push_back({r * std::cos(a), 9.0f * std::sin(b) + 4.0f, r * std::sin(a)});
        }
    }
    Solid drum;
    drum.cover(skin, 0, [&](std::size_t i, std::size_t j) {
        const float r = (static_cast<float>(i) + 0.5f) / out, open = 0.3f * (r - 0.42f) / 0.58f;
        return r > 0.42f && fromTear(whole * (static_cast<float>(j) + 0.5f) / around) < open ? -1.0f : 1.0f;
    });
    drum.cover(hoop, 1, [](std::size_t, std::size_t j) { return j % 8 == 0 ? 1.5f : 1.0f; });
    drum.turn(0.0f, 0.82f, -0.14f);
    drum.finish();
    return drum;
}
inline const Solid& piece(int material) {
    static const std::array<Solid, 4> all{woodenBar(), metalBar(), glassShards(), membrane()};
    static_assert(modal::materialCount == 4, "a new material needs its own piece of wreckage");
    return all[static_cast<std::size_t>(material)];
}
// What light from the upper left makes of a facet that faces `normal`.
inline juce::Colour shaded(int material, const Facet& f, Spot normal) {
    static const Spot light = unit({-0.42f, -0.72f, 0.56f}), half = unit({-0.42f, -0.72f, 1.56f});
    const float falls = std::max(0.0f, dot(normal, light)), shine = std::pow(std::max(0.0f, dot(normal, half)), 26.0f);
    const auto black = juce::Colours::black, white = juce::Colours::white;
    const auto lamp = pieceLight(material);
    const auto metal = [&](float dim) {
        const float bands = 0.5f + 0.5f * std::cos(6.4f * normal.y + 2.2f * normal.x + 0.5f);
        return station::mixed(station::mixed(juce::Colour(0xff1b222d), juce::Colour(0xffdbe4ef), juce::jlimit(0.0f, 1.0f, (0.1f + 0.4f * bands + 0.42f * falls) * dim)), white, 0.8f * shine);
    };
    if (material == 1) return metal(f.tint);
    if (material == 2) {
        const auto ice = station::mixed(lamp, white, juce::jlimit(0.0f, 0.95f, 0.12f + 0.45f * falls * f.tint + 0.8f * shine));
        return ice.withAlpha(juce::jlimit(0.0f, 1.0f, 0.12f + 0.42f * falls * f.tint + 0.5f * shine));
    }
    if (material == 3 && f.part == 1) return metal(0.75f * f.tint);
    auto base = material == 0 ? station::mixed(juce::Colour(f.part == 1 ? 0xffe0ad72 : 0xffa9703c), lamp, 0.12f) : lamp;
    if (material == 0) base = base.withMultipliedBrightness(juce::jmin(1.4f, f.tint));
    const float amount = 0.2f + 0.86f * falls;
    return station::mixed(station::mixed(black, base, juce::jmin(1.0f, amount)), white, (material == 3 ? 0.55f : 0.18f) * shine);
}
inline void paintPiece(juce::Graphics& g, int material, juce::Point<float> centre, bool chosen) {
    const auto behind = station::screen();
    const auto dimmed = [&](juce::Colour c) { return chosen ? c : station::mixed(c, behind.withAlpha(c.getFloatAlpha()), 0.34f); };
    for (const auto& f : piece(material).facets) {
        auto normal = unit(cross(f.at[2] - f.at[0], f.at[3] - f.at[1]));
        if (normal.z < 0.0f) normal = normal * -1.0f;
        juce::Path p;
        for (std::size_t i = 0; i < f.at.size(); ++i) {
            const float nearness = 1.0f + f.at[i].z / 1100.0f;
            const auto at = centre.translated(f.at[i].x * nearness, f.at[i].y * nearness);
            if (i == 0) p.startNewSubPath(at); else p.lineTo(at);
        }
        p.closeSubPath();
        const auto colour = dimmed(shaded(material, f, normal));
        g.setColour(colour);
        g.fillPath(p);
        if (material == 2) g.setColour(dimmed(station::mixed(pieceLight(material), juce::Colours::white, 0.55f)).withAlpha(chosen ? 0.6f : 0.4f));
        g.strokePath(p, juce::PathStrokeType(material == 2 ? 1.1f : 0.8f, juce::PathStrokeType::curved));
    }
}

// ---- The page --------------------------------------------------------------------------------------------
class Page final : public desk::Page {
public:
    juce::String name() const override { return "Debris Field"; }
    juce::Colour lamp() const override { return mainLamp(); }
    const std::vector<desk::Part>& parts() const override {
        using desk::Kind;
        static const std::vector<desk::Part> all{
            {"material", Kind::list, {}, {1152.0f, 107.0f, 170.0f, 30.0f}, mainLamp},
            {"hardness", Kind::knob, "Hardness", {866.0f, 446.0f, 200.0f, 182.0f}, mainLamp},
            {"ring", Kind::knob, "Ring time", {1090.0f, 446.0f, 200.0f, 182.0f}, mainLamp},
            {"cutoff", Kind::knob, "Cutoff", {830.0f, 640.0f, 120.0f, 118.0f}, mainLamp},
            {"resonance", Kind::knob, "Resonance", {954.0f, 640.0f, 120.0f, 118.0f}, mainLamp},
            {"attack", Kind::knob, "Attack", {1078.0f, 640.0f, 120.0f, 118.0f}, volumeLamp},
            {"release", Kind::knob, "Release", {1202.0f, 640.0f, 120.0f, 118.0f}, volumeLamp}};
        return all;
    }

    void follow(desk::Desk& on, const Patch& patch) override {
        const int chosen = std::clamp(patch.material, 0, modal::materialCount - 1);
        const auto next = tonesOf(patch);
        if (chosen != material) for (const int i : {chosen, material}) on.redraw(pieceArea(i));
        if (chosen != material || next != tones) on.redraw(ringScreen);
        material = chosen; tones = next;
    }
    // A click on a piece chooses it in the Material list, which stays the control itself: the keyboard, a screen reader and
    // the sound all go through the list.
    bool pointed(desk::Desk& on, juce::Point<float> at, bool pressed) override {
        int over = -1;
        for (int i = 0; i < modal::materialCount; ++i) if (pieceArea(i).contains(at)) over = i;
        if (over != under) for (const int i : {over, under}) if (i >= 0) on.redraw(pieceArea(i));
        under = over;
        if (pressed && over >= 0) {
            auto& list = on.part<juce::ComboBox>("material");
            if (list.isShowing()) list.grabKeyboardFocus();   // so that the arrow keys go on from here
            list.setSelectedItemIndex(over, juce::sendNotificationSync);
        }
        return over >= 0;
    }

    void paintStill(juce::Graphics& g) const override {
        using namespace ui::colours;
        const auto main = mainLamp();
        for (int i = 0; i < modal::materialCount; ++i) {
            station::paintPlate(g, station::cut(pieceArea(i), 16.0f));
            paintBay(g, i, false);
            paintName(g, i, false);
        }
        desk::paintPanel(g, {818.0f, 98.0f, 520.0f, 302.0f}, locale::tr(locale::Id::synthHowItRings), main, 1140.0f);
        desk::paintPanel(g, {818.0f, 412.0f, 520.0f, 352.0f}, locale::tr(locale::Id::synthStrike), main, 1322.0f);
        g.setColour(station::groove());
        g.fillRect(834.0f, 632.0f, 488.0f, 3.0f);
        g.setColour(station::sheen(0.1f));
        g.fillRect(834.0f, 635.0f, 488.0f, 1.0f);
        paintScale(g);
        paintFoot(g);
    }
    void paintLive(juce::Graphics& g) const override {
        if (g.clipRegionIntersects(pieceArea(material).getSmallestIntegerContainer())) {
            station::paintPlate(g, station::cut(pieceArea(material), 16.0f));
            paintBay(g, material, true);
            paintName(g, material, true);
        }
        if (under >= 0 && under != material) {
            g.setColour(pieceLight(under).withAlpha(0.6f));
            g.strokePath(station::cut(bayArea(under), 14.0f), juce::PathStrokeType(2.0f));
        }
        if (g.clipRegionIntersects(ringScreen.getSmallestIntegerContainer())) paintTones(g);
    }

private:
    int material{0}, under{-1};
    Tones tones;

    static void paintBay(juce::Graphics& g, int index, bool chosen) {
        const auto bay = bayArea(index);
        const auto window = station::cut(bay, 14.0f);
        const auto light = pieceLight(index);
        g.setColour(station::screen());
        g.fillPath(window);
        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(window);
            juce::Random random(1947 + index);
            for (int i = 0; i < 46; ++i) {
                const float x = bay.getX() + bay.getWidth() * random.nextFloat(), y = bay.getY() + bay.getHeight() * random.nextFloat(), size = 1.0f + 1.4f * random.nextFloat();
                g.setColour(juce::Colours::white.withAlpha(0.12f + 0.4f * random.nextFloat()));
                g.fillEllipse(x, y, size, size);
            }
            const auto middle = bay.getCentre();
            if (chosen) {
                juce::ColourGradient halo(light.withAlpha(0.42f), middle.x, middle.y, light.withAlpha(0.0f), middle.x + 205.0f, middle.y, true);
                halo.addColour(0.5, light.withAlpha(0.16f));
                g.setGradientFill(halo);
                g.fillRect(bay);
            }
            for (int i = 0; i < 9; ++i) {   // splinters round the piece
                const float a = juce::MathConstants<float>::twoPi * (static_cast<float>(i) + random.nextFloat()) / 9.0f, reach = 0.8f + 0.18f * random.nextFloat(), size = 2.5f + 5.0f * random.nextFloat();
                const juce::Point<float> at{middle.x + 165.0f * reach * std::cos(a), middle.y + 108.0f * reach * std::sin(a)};
                juce::Path chip;
                for (int k = 0; k < 3; ++k) {
                    const auto corner = at.getPointOnCircumference(size * (0.6f + 0.8f * random.nextFloat()), a + 2.1f * static_cast<float>(k));
                    if (k == 0) chip.startNewSubPath(corner); else chip.lineTo(corner);
                }
                chip.closeSubPath();
                g.setColour(station::mixed(station::screen(), light, chosen ? 0.75f : 0.4f));
                g.fillPath(chip);
            }
            paintPiece(g, index, middle, chosen);
        }
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.strokePath(window, juce::PathStrokeType(4.0f));
        if (chosen) station::glow(g, window, light, 0.06f, 16.0f);
        g.setColour(chosen ? light : ui::colours::lineStrong.withAlpha(0.8f));
        g.strokePath(window, juce::PathStrokeType(chosen ? 2.4f : 1.4f));
    }
    static void paintName(juce::Graphics& g, int index, bool chosen) {
        const auto row = pieceArea(index).withTrimmedTop(257.0f).reduced(20.0f, 0.0f);
        const auto light = pieceLight(index);
        const auto& body = modal::materials[static_cast<std::size_t>(index)];
        const auto lamp = juce::Rectangle<float>(13.0f, 13.0f).withCentre({row.getX() + 9.0f, row.getCentreY()});
        g.setColour(station::screen());
        g.fillEllipse(lamp.expanded(3.0f));
        if (chosen) {
            juce::Path spot;
            spot.addEllipse(lamp);
            station::glow(g, spot, light, 0.09f, 14.0f);
        }
        g.setColour(chosen ? light : station::mixed(station::screen(), light, 0.3f));
        g.fillEllipse(lamp);
        const auto count = std::count_if(body.ratio.begin(), body.ratio.end(), [](double ratio) { return ratio > 0.0; });
        const auto words = chosen ? station::readable(light, station::plate()) : ui::colours::textDim;
        station::write(g, juce::String(body.name).toUpperCase(), row.withTrimmedLeft(30.0f), 24.0f, ui::colours::text, juce::Justification::centredLeft, true, 0.06f);
        station::write(g, juce::String(count) + " " + locale::tr(locale::Id::synthTones).toUpperCase(), row, 18.0f, words, juce::Justification::centredRight, false, 0.08f);
    }

    static float levelY(float height) { return ringPlot.getBottom() - ringPlot.getHeight() * height; }
    static void paintScale(juce::Graphics& g) {
        station::paintReadout(g, ringScreen, 12.0f);
        for (int db = 0; db >= static_cast<int>(lowestDb); db -= 20) {
            const float y = levelY(heightOf(std::pow(10.0, db / 20.0), 1.0));
            g.setColour(juce::Colours::white.withAlpha(db == static_cast<int>(lowestDb) ? 0.24f : 0.1f));
            g.fillRect(ringPlot.getX(), y - 0.5f, ringPlot.getWidth(), 1.0f);
            station::write(g, db == 0 ? juce::String("0 dB") : station::decibels(db, 0), {ringScreen.getX() + 2.0f, y - 9.0f, 42.0f, 18.0f}, 15.0f, desk::PartLook::faint(), juce::Justification::centredRight, false, 0.02f);
        }
        station::write(g, locale::tr(locale::Id::synthAtMiddleC).toUpperCase(), {ringPlot.getX(), ringScreen.getY() + 3.0f, 190.0f, 18.0f}, 15.0f, desk::PartLook::faint(), juce::Justification::centredLeft, false, 0.06f);
    }
    static constexpr std::array<float, 4> fills{0.08f, 0.16f, 0.22f, 0.34f};   // as struck, then one more for each of `later`

    void paintTones(juce::Graphics& g) const {
        const auto light = pieceLight(material);
        const double top = tones.loudest();
        const auto faint = desk::PartLook::faint(), words = desk::PartLook::words();
        // The key to the fills, from the right.
        float right = ringPlot.getRight();
        const auto write = [&](const juce::String& text) {
            const float wide = juce::GlyphArrangement::getStringWidth(station::lettering(15.0f, false, 0.04f), text) + 4.0f;
            station::write(g, text, {right - wide, ringScreen.getY() + 3.0f, wide, 18.0f}, 15.0f, words, juce::Justification::centredRight, false, 0.04f);
            right -= wide + 5.0f;
        };
        write(locale::tr(locale::Id::synthLater));
        for (std::size_t i = later.size(); i-- > 0;) {
            write(i + 1 == later.size() ? desk::valueText(desk::Unit::seconds, later[i]) : juce::String(later[i], 1));
            float clear = 1.0f;
            for (std::size_t k = 0; k <= i + 1; ++k) clear *= 1.0f - fills[k];
            g.setColour(light.withAlpha(1.0f - clear));
            g.fillRect(right - 11.0f, ringScreen.getY() + 7.0f, 11.0f, 11.0f);
            right -= 22.0f;
        }
        // Each peak is as high as its tone is loud; the fills under it are what is left of it later.
        std::array<float, modal::modes> x{};
        const auto count = static_cast<std::size_t>(tones.count);
        for (std::size_t i = 0; i < count; ++i) x[i] = ratioX(tones.tone[i].ratio);
        for (std::size_t when = 0; when < fills.size(); ++when) {
            juce::Path line;
            for (float at = ringPlot.getX(); at <= ringPlot.getRight(); at += 1.0f) {
                float height = 0.0f;
                for (std::size_t i = 0; i < count; ++i) {
                    if (std::abs(at - x[i]) > 16.0f) continue;
                    const double level = when == 0 ? tones.tone[i].level : tones.tone[i].levelAfter(later[when - 1]);
                    const float away = (at - x[i]) / 3.3f;
                    height = std::max(height, heightOf(level, top) * std::exp(-0.5f * away * away));
                }
                if (at == ringPlot.getX()) line.startNewSubPath(at, levelY(height)); else line.lineTo(at, levelY(height));
            }
            auto area = line;
            area.lineTo(ringPlot.getRight(), ringPlot.getBottom());
            area.lineTo(ringPlot.getX(), ringPlot.getBottom());
            area.closeSubPath();
            g.setColour(light.withAlpha(fills[when]));
            g.fillPath(area);
            if (when == 0) {
                station::glow(g, line, light, 0.06f, 13.0f);
                g.setColour(light);
                g.strokePath(line, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
        // Under each peak, its pitch and how long it rings. Close peaks have their words spread out.
        const auto wordsAt = spread(x, count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto& tone = tones.tone[i];
            const bool shown = heightOf(tone.level, top) > 0.0f;
            const float floor = ringPlot.getBottom();
            juce::Path lead;
            lead.startNewSubPath(x[i], floor + 3.0f);
            lead.lineTo(x[i], floor + 6.0f);
            lead.lineTo(wordsAt[i], floor + 17.0f);
            g.setColour((shown ? light : faint).withAlpha(0.6f));
            g.strokePath(lead, juce::PathStrokeType(1.2f));
            const auto box = juce::Rectangle<float>(wordGap, 18.0f).withCentre({wordsAt[i], floor + 27.0f});
            station::write(g, ratioText(tone.ratio), box, 17.0f, shown ? light : faint, juce::Justification::centred, false, 0.0f);
            station::write(g, secondsText(tone.seconds), box.translated(0.0f, 18.0f), 16.0f, shown ? words : faint, juce::Justification::centred, false, 0.0f);
        }
    }
    static constexpr float wordGap = 58.0f;
    static std::array<float, modal::modes> spread(std::array<float, modal::modes> at, std::size_t count) {   // at least a gap apart, in order, inside the screen
        const float low = ringPlot.getX() + 8.0f, high = ringPlot.getRight() - 14.0f;
        for (std::size_t i = 0; i < count; ++i) at[i] = std::max(at[i], i == 0 ? low : at[i - 1] + wordGap);
        for (std::size_t i = count; i-- > 0;) at[i] = std::min(at[i], i + 1 == count ? high : at[i + 1] - wordGap);
        return at;
    }

    static void paintFoot(juce::Graphics& g) {
        using namespace ui::colours;
        for (const float s : {-1.0f, 1.0f})
            for (int i = 0; i < 4; ++i) {
                const float inner = 40.0f, outer = 150.0f - 10.0f * static_cast<float>(i), y = 794.0f + 9.0f * static_cast<float>(i), x = s > 0 ? 680.0f + inner : 680.0f - outer;
                g.setColour(station::groove());
                g.fillRect(x, y - 2.0f, outer - inner, 4.0f);
                g.setColour(station::sheen(0.08f));
                g.fillRect(x, y + 2.0f, outer - inner, 1.0f);
            }
        g.setColour(inset);
        g.fillEllipse(655.0f, 782.0f, 50.0f, 50.0f);
        g.setColour(lineStrong);
        g.drawEllipse(655.0f, 782.0f, 50.0f, 50.0f, 2.0f);
        station::paintHead(g, 680.0f, 806.0f, 0.36f, textDim, inset);
        for (const float x : {312.0f, 1048.0f}) station::paintScrew(g, x, 807.0f);
    }
};
} // namespace alien::debrisfield
