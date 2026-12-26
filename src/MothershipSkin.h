#pragma once
// Mothership: the synth editor's Field Station page for the sine, saw and square sounds. The underside of a saucer, with
// Cutoff as its core. Nothing here follows the sound that is playing, which this window is never told; the lights and
// curves show the settings. The rim lights are one note drawn round the hull, from its start at the top to its end at
// the foot: the volume envelope on the left and the filter envelope on the right.
#include "FieldStationSynth.h"

namespace alien::mothership {
namespace desk = synthstation;
namespace station = stock::station;

inline constexpr juce::Point<float> middle{680.0f, 471.0f};
inline constexpr float lightRing = 352.0f;   // how far the rim lights are from the middle
inline juce::Colour mainLamp() { return station::readable(ui::colours::accent, station::plate()); }
inline juce::Colour volumeLamp() { return station::readable(ui::colours::warning, station::plate()); }
inline juce::Colour filterLamp() { return station::readable(ui::colours::solo, station::plate()); }
inline juce::Colour asleep() { return ui::colours::textFaint; }

// One LFO's value at `phase` (0 to 1), as SynthEngine::lfoValue has it. Every note starts its LFOs at 0.
inline double lfoLevel(int shape, double phase) {
    if (shape == lfoshape::triangle) return phase < 0.25 ? 4.0 * phase : phase < 0.75 ? 2.0 - 4.0 * phase : 4.0 * phase - 4.0;
    if (shape == lfoshape::saw) return 2.0 * phase - 1.0;
    if (shape == lfoshape::square) return phase < 0.5 ? 1.0 : -1.0;
    return std::sin(juce::MathConstants<double>::twoPi * phase);
}
// An envelope through one note, held for 30 % of the picture after its decay (a real note is held for as long as you like).
struct Envelope {
    double attack, decay, sustain, release;
    double noteOff() const { return attack + decay + std::max(0.05, (attack + decay + release) * 3.0 / 7.0); }
    double span() const { return noteOff() + release; }
    double level(double seconds) const {
        if (seconds <= 0.0) return 0.0;
        if (seconds < attack) return seconds / attack;
        if (seconds < attack + decay) return 1.0 - (1.0 - sustain) * (seconds - attack) / decay;
        if (seconds < noteOff()) return sustain;
        return seconds < span() ? sustain * (span() - seconds) / release : 0.0;
    }
};
// Where the filter envelope takes the cutoff when it is fully open.
inline double reachHz(const Patch& patch) { return std::clamp(patch.cutoff * std::exp2(patch.filterEnv), 20.0, 20000.0); }

inline juce::Rectangle<float> lfoScreen(int index) { return {36.0f, 466.0f + 148.0f * static_cast<float>(index), 126.0f, 94.0f}; }

class Page final : public desk::Page {
public:
    // `sound` is the name on its small screen. Without one it is a sine, saw or square and says which; with one it is the
    // Voice page of another kind of sound, whose own controls are on the Sound page.
    explicit Page(juce::String sound = {}) : soundName(std::move(sound)) {}
    juce::String name() const override { return "Mothership"; }
    juce::String soundShown(Waveform wave) const {
        return soundName.isNotEmpty() ? soundName : wave == Waveform::sine ? "SINE" : wave == Waveform::saw ? "SAW" : "SQUARE";
    }
    // Where the sound's name and its layer's go: beside each other, or one above the other for a longer name.
    struct SoundWords { juce::Rectangle<float> sound, layer; float soundSize, layerSize; juce::Justification layerSide; };
    SoundWords soundWords() const {
        const auto room = soundScreen.reduced(16.0f, 0.0f);
        if (soundName.isEmpty()) return {room, room, 22.0f, 16.0f, juce::Justification::centredRight};
        return {room.withTrimmedTop(4.0f).withHeight(21.0f), room.withTrimmedTop(24.0f).withHeight(18.0f), 19.0f, 15.0f, juce::Justification::centredLeft};
    }
    juce::Colour lamp() const override { return mainLamp(); }
    const std::vector<desk::Part>& parts() const override {
        using desk::Kind;
        static const auto all = [] {
            std::vector<desk::Part> made;
            const auto onHull = [&](const char* key, const char* caption, float x, float y, juce::Colour (*lamp)()) {
                made.push_back({key, Kind::knob, caption, juce::Rectangle<float>(112.0f, 122.0f).withCentre(middle.translated(x, y)), lamp});
            };
            made.push_back({"cutoff", Kind::core, "Cutoff", juce::Rectangle<float>(2.0f * desk::CoreLook::reach, 2.0f * desk::CoreLook::reach).withCentre(middle), mainLamp});
            onHull("resonance", "Resonance", 0.0f, -254.0f, mainLamp);
            onHull("filterEnv", "Filter env", 0.0f, 254.0f, mainLamp);
            const std::array<const char*, 4> names{"Attack", "Decay", "Sustain", "Release"}, volume{"attack", "decay", "sustain", "release"},
                filter{"filterAttack", "filterDecay", "filterSustain", "filterRelease"};
            const std::array<juce::Point<float>, 4> at{{{200.0f, -159.0f}, {252.0f, -34.0f}, {236.0f, 92.0f}, {118.0f, 222.0f}}};
            for (std::size_t i = 0; i < 4; ++i) {
                onHull(volume[i], names[i], -at[i].x, at[i].y, volumeLamp);
                onHull(filter[i], names[i], at[i].x, at[i].y, filterLamp);
            }
            const auto four = [&](float x, float y, float h, std::array<std::pair<const char*, const char*>, 4> knobs) {
                for (std::size_t i = 0; i < 4; ++i)
                    made.push_back({knobs[i].first, Kind::knob, knobs[i].second, {x + (i % 2 ? 124.0f : 0.0f), y + (i / 2 ? h + 8.0f : 0.0f), 116.0f, h}, mainLamp});
            };
            made.push_back({"layerWave", Kind::list, {}, {186.0f, 107.0f, 92.0f, 30.0f}, mainLamp});
            four(36.0f, 146.0f, 126.0f, {{{"layerSemitones", "Pitch"}, {"layerDetune", "Detune"}, {"layerMix", "Mix"}, {"layerPressure", "Pressure"}}});
            four(1084.0f, 466.0f, 138.0f, {{{"fxDrive", "Drive"}, {"fxCrush", "Bit crush"}, {"fxChorus", "Chorus"}, {"fxChorusRate", "Rate"}}});
            for (int i = 0; i < 2; ++i) {
                const juce::String number(i + 1);
                const auto screen = lfoScreen(i);
                made.push_back({"lfo" + number + "Shape", Kind::list, {}, {screen.getX(), screen.getBottom() + 8.0f, screen.getWidth(), 30.0f}, mainLamp});
                made.push_back({"lfo" + number + "Rate", Kind::knob, "Rate " + number, {170.0f, screen.getY() - 2.0f, 110.0f, 136.0f}, mainLamp});
            }
            for (int i = 0; i < 4; ++i) {
                const juce::String number(i + 1);
                const float y = slotTop(i);
                made.push_back({"modSource" + number, Kind::list, {}, {1084.0f, y, 108.0f, 30.0f}, mainLamp});
                made.push_back({"modTarget" + number, Kind::list, {}, {1208.0f, y, 118.0f, 30.0f}, mainLamp});
                made.push_back({"modAmount" + number, Kind::amount, {}, {1084.0f, y + 33.0f, 242.0f, 26.0f}, mainLamp});
            }
            return made;
        }();
        return all;
    }

    void follow(desk::Desk& on, const Patch& patch) override {
        const bool layered = patch.layerWave != layerwave::off, filtering = desk::filterEnvelopeWorks(patch);
        for (const char* key : {"layerSemitones", "layerDetune", "layerMix", "layerPressure"}) on.sleep(key, !layered);
        for (const char* key : {"filterAttack", "filterDecay", "filterSustain", "filterRelease"}) on.sleep(key, !filtering);
        on.sleep("fxChorusRate", patch.fxChorus <= 0.0);
        State next;
        next.wave = patch.waveform; next.layer = patch.layerWave;
        for (int i = 0; i < 4; ++i) {
            const juce::String number(i + 1);
            next.slots[static_cast<std::size_t>(i)] = desk::slotWorks(patch, i);
            for (const char* key : {"modSource", "modTarget", "modAmount"}) on.sleep(key + number, !next.slots[static_cast<std::size_t>(i)]);
        }
        for (int i = 0; i < 2; ++i) {
            const auto prefix = "lfo" + juce::String(i + 1);
            next.lfos[static_cast<std::size_t>(i)] = {i == 0 ? patch.lfo1Shape : patch.lfo2Shape, desk::lfoWorks(patch, i + 1)};
            on.sleep(prefix + "Rate", !next.lfos[static_cast<std::size_t>(i)].second);
            on.sleep(prefix + "Shape", !next.lfos[static_cast<std::size_t>(i)].second);
        }
        const Envelope volume{patch.attack, patch.decay, patch.sustain, patch.release}, filter{patch.filterAttack, patch.filterDecay, patch.filterSustain, patch.filterRelease};
        for (std::size_t i = 0; i < perSide; ++i) {
            const double part = (static_cast<double>(i) + 0.5) / static_cast<double>(perSide);
            next.lights[0][i] = static_cast<float>(volume.level(part * volume.span()));
            next.lights[1][i] = filtering ? static_cast<float>(filter.level(part * filter.span())) : 0.0f;
        }
        next.cutoffAngle = on.angleFor("cutoff", std::clamp(patch.cutoff, 20.0, 20000.0));
        next.reachAngle = on.angleFor("cutoff", reachHz(patch));

        for (std::size_t side = 0; side < 2; ++side)
            for (std::size_t i = 0; i < perSide; ++i)
                if (next.lights[side][i] != now.lights[side][i]) on.redraw(juce::Rectangle<float>(52.0f, 52.0f).withCentre(lightAt(side, i)));
        for (int i = 0; i < 2; ++i) if (next.lfos[static_cast<std::size_t>(i)] != now.lfos[static_cast<std::size_t>(i)]) on.redraw(lfoScreen(i));
        for (int i = 0; i < 4; ++i) if (next.slots[static_cast<std::size_t>(i)] != now.slots[static_cast<std::size_t>(i)]) on.redraw({1190.0f, slotTop(i), 20.0f, 30.0f});
        if (next.cutoffAngle != now.cutoffAngle || next.reachAngle != now.reachAngle) on.redraw(juce::Rectangle<float>(332.0f, 332.0f).withCentre(middle));
        if (next.wave != now.wave || next.layer != now.layer) on.redraw(soundScreen);
        now = next;
    }

    void paintStill(juce::Graphics& g) const override {
        const auto main = mainLamp();
        desk::paintPanel(g, {22.0f, 98.0f, 268.0f, 320.0f}, "Second layer", main, 0.0f);
        desk::paintPanel(g, {22.0f, 428.0f, 268.0f, 336.0f}, "LFO 1 and 2", main, 274.0f);
        desk::paintPanel(g, {1070.0f, 98.0f, 268.0f, 320.0f}, "Modulation", main, 1322.0f);
        desk::paintPanel(g, {1070.0f, 428.0f, 268.0f, 336.0f}, "Atmosphere", main, 1322.0f);
        station::paintReadout(g, soundScreen, 10.0f);
        for (int i = 0; i < 2; ++i) station::paintReadout(g, lfoScreen(i), 10.0f);
        paintSky(g);
        paintHull(g);
    }

    void paintLive(juce::Graphics& g) const override {
        static constexpr std::array<const char*, 4> layers{"NO LAYER", "SINE LAYER", "SAW LAYER", "SQUARE LAYER"};
        const auto words = desk::PartLook::words();
        const auto at = soundWords();
        station::write(g, soundShown(now.wave), at.sound, at.soundSize, station::lit(ui::colours::accent), juce::Justification::centredLeft, true, 0.1f);
        station::write(g, layers[static_cast<std::size_t>(juce::jlimit(0, 3, now.layer))], at.layer, at.layerSize, now.layer == 0 ? desk::PartLook::faint() : words, at.layerSide);

        for (int i = 0; i < 4; ++i) {   // a slot's arrow, from its source to its target
            const float y = slotTop(i) + 15.0f;
            juce::Path arrow;
            arrow.startNewSubPath(1195.0f, y); arrow.lineTo(1204.0f, y);
            arrow.startNewSubPath(1200.0f, y - 4.0f); arrow.lineTo(1204.5f, y); arrow.lineTo(1200.0f, y + 4.0f);
            g.setColour(now.slots[static_cast<std::size_t>(i)] ? mainLamp() : asleep());
            g.strokePath(arrow, juce::PathStrokeType(2.0f));
        }
        for (int i = 0; i < 2; ++i) paintLfo(g, lfoScreen(i), now.lfos[static_cast<std::size_t>(i)].first, now.lfos[static_cast<std::size_t>(i)].second);

        const std::array<juce::Colour, 2> lamps{station::lit(ui::colours::warning), station::lit(ui::colours::solo)};
        for (std::size_t side = 0; side < 2; ++side)
            for (std::size_t i = 0; i < perSide; ++i) {
                const float level = now.lights[side][i];
                if (level < 0.004f) continue;
                const auto light = lightShape(side, i);
                station::glow(g, light, lamps[side], 0.09f * level, 20.0f);
                g.setColour(lamps[side].withAlpha(0.12f + 0.88f * level));
                g.fillPath(light);
            }
        if (std::abs(now.reachAngle - now.cutoffAngle) > 0.004f) {
            juce::Path arc;
            arc.addCentredArc(middle.x, middle.y, reachRing, reachRing, 0.0f, now.cutoffAngle, now.reachAngle, true);
            station::glow(g, arc, lamps[1], 0.08f, 14.0f);
            g.setColour(lamps[1]);
            g.strokePath(arc, juce::PathStrokeType(4.0f));
            g.fillEllipse(juce::Rectangle<float>(11.0f, 11.0f).withCentre(middle.getPointOnCircumference(reachRing, now.reachAngle)));
        }
    }

private:
    static constexpr std::size_t perSide = 18;
    static constexpr float hull = 370.0f, belly = 336.0f, core = 164.0f, reachRing = 150.0f;
    static inline const juce::Rectangle<float> soundScreen{1078.0f, 28.0f, 236.0f, 46.0f}, bay{300.0f, 94.0f, 760.0f, 754.0f};
    struct State {
        std::array<std::array<float, perSide>, 2> lights{};
        std::array<std::pair<int, bool>, 2> lfos{};
        std::array<bool, 4> slots{};
        float cutoffAngle{}, reachAngle{};
        Waveform wave{Waveform::sine};
        int layer{};
    };
    State now;
    juce::String soundName;

    static float slotTop(int index) { return 140.0f + 68.0f * static_cast<float>(index); }
    static juce::Rectangle<float> disc(float r) { return juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre(middle); }
    static float lightAngle(std::size_t side, std::size_t i) {
        return (side == 0 ? -1.0f : 1.0f) * juce::MathConstants<float>::pi * (static_cast<float>(i) + 0.5f) / static_cast<float>(perSide);
    }
    static juce::Point<float> lightAt(std::size_t side, std::size_t i) { return middle.getPointOnCircumference(lightRing, lightAngle(side, i)); }
    static juce::Path lightShape(std::size_t side, std::size_t i) {
        juce::Path p;
        p.addRoundedRectangle(-13.0f, -5.5f, 26.0f, 11.0f, 5.5f);
        p.applyTransform(juce::AffineTransform::rotation(lightAngle(side, i)).translated(lightAt(side, i)));
        return p;
    }

    static void paintLfo(juce::Graphics& g, juce::Rectangle<float> r, int shape, bool works) {
        const auto inside = r.reduced(12.0f, 16.0f);
        g.setColour(juce::Colours::white.withAlpha(0.13f));
        g.fillRect(inside.getX(), inside.getCentreY() - 0.5f, inside.getWidth(), 1.0f);
        juce::Path wave;
        constexpr int steps = 240;
        for (int i = 0; i <= steps; ++i) {
            const double phase = static_cast<double>(i) / steps;
            const juce::Point<float> at{inside.getX() + inside.getWidth() * static_cast<float>(phase),
                                        inside.getCentreY() - inside.getHeight() * 0.5f * static_cast<float>(lfoLevel(shape, std::min(phase, 0.9999)))};
            if (i == 0) wave.startNewSubPath(at); else wave.lineTo(at);
        }
        const auto colour = works ? station::lit(ui::colours::accent) : desk::PartLook::faint().withAlpha(0.6f);
        if (works) station::glow(g, wave, colour, 0.06f, 12.0f);
        g.setColour(colour);
        g.strokePath(wave, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static void paintSky(juce::Graphics& g) {
        const auto window = station::cut(bay, 26.0f);
        g.setColour(station::screen());
        g.fillPath(window);
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(window);
        juce::Random random(1947);
        for (int i = 0; i < 150; ++i) {
            const float x = bay.getX() + bay.getWidth() * random.nextFloat(), y = bay.getY() + bay.getHeight() * random.nextFloat(), size = 1.0f + 1.6f * random.nextFloat();
            g.setColour(juce::Colours::white.withAlpha(0.15f + 0.5f * random.nextFloat()));
            g.fillEllipse(x, y, size, size);
        }
        const auto light = station::lit(ui::colours::accent);
        juce::ColourGradient halo(light.withAlpha(0.34f), middle.x, middle.y, light.withAlpha(0.0f), middle.x + 450.0f, middle.y, true);
        halo.addColour(hull / 450.0f, light.withAlpha(0.3f));
        g.setGradientFill(halo);
        g.fillEllipse(disc(450.0f));
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.strokePath(window, juce::PathStrokeType(5.0f));
    }

    static void paintHull(juce::Graphics& g) {
        using namespace ui::colours;
        const auto black = juce::Colours::black;
        const auto metal = station::plate(), light = station::lit(accent);
        const bool night = station::darkTheme();
        const auto ring = [&](float r, juce::Colour colour, float width) { g.setColour(colour); g.drawEllipse(disc(r), width); };
        // The rim, and the dark channel its lights are set in.
        g.setGradientFill(juce::ColourGradient(station::mixed(metal, juce::Colours::white, night ? 0.16f : 0.5f), middle.x, middle.y - hull,
                                               station::mixed(metal, black, night ? 0.5f : 0.3f), middle.x, middle.y + hull, false));
        g.fillEllipse(disc(hull));
        ring(hull, black.withAlpha(0.8f), 2.0f);
        ring(hull - 1.6f, station::sheen(0.3f), 1.2f);
        g.setColour(station::screen());
        g.fillEllipse(disc(lightRing + 13.0f));
        ring(lightRing + 13.0f, black, 1.6f);
        for (std::size_t side = 0; side < 2; ++side)
            for (std::size_t i = 0; i < perSide; ++i) {
                const auto socket = lightShape(side, i);
                g.setColour(station::mixed(station::screen(), juce::Colours::white, 0.09f));
                g.fillPath(socket);
                g.setColour(black.withAlpha(0.7f));
                g.strokePath(socket, juce::PathStrokeType(1.2f));
            }
        // The belly: turned metal in segments, lit from the core.
        g.setColour(black.withAlpha(0.5f));
        g.fillEllipse(disc(belly + 2.0f).translated(0.0f, 2.0f));
        g.setGradientFill(juce::ColourGradient(station::mixed(metal, juce::Colours::white, night ? 0.05f : 0.35f), middle.x, middle.y - belly,
                                               station::mixed(metal, black, night ? 0.3f : 0.1f), middle.x, middle.y + belly, false));
        g.fillEllipse(disc(belly));
        juce::ColourGradient spill(light.withAlpha(night ? 0.3f : 0.2f), middle.x, middle.y, light.withAlpha(0.0f), middle.x + 290.0f, middle.y, true);
        spill.addColour(core / 290.0f, light.withAlpha(night ? 0.24f : 0.16f));
        g.setGradientFill(spill);
        g.fillEllipse(disc(290.0f));
        for (float r = core + 14.0f; r < belly - 6.0f; r += 13.0f) ring(r, (static_cast<int>(r) % 2 ? black : juce::Colours::white).withAlpha(night ? 0.035f : 0.05f), 1.0f);
        for (const float s : {-1.0f, 1.0f})
            for (const float degrees : {14.0f, 67.0f, 97.0f, 131.0f, 166.0f}) {
                const float a = s * degrees * juce::MathConstants<float>::pi / 180.0f;
                const juce::Line<float> seam(middle.getPointOnCircumference(core + 6.0f, a), middle.getPointOnCircumference(belly - 2.0f, a));
                g.setColour(station::groove());
                g.drawLine(seam, 2.4f);
                g.setColour(station::sheen(0.1f));
                g.drawLine(juce::Line<float>(seam.getStart().translated(1.6f, 1.0f), seam.getEnd().translated(1.6f, 1.0f)), 1.0f);
            }
        ring(belly, black.withAlpha(0.7f), 2.0f);
        ring(belly - 1.8f, station::sheen(0.22f), 1.3f);
        for (const float s : {-1.0f, 1.0f})
            for (const float degrees : {40.0f, 97.0f, 131.0f}) {
                const auto at = middle.getPointOnCircumference(belly - 13.0f, s * degrees * juce::MathConstants<float>::pi / 180.0f);
                station::paintScrew(g, at.x, at.y);
            }
        const auto label = [&](const char* text, float x, juce::Colour colour) {
            station::write(g, text, juce::Rectangle<float>(120.0f, 22.0f).withCentre(middle.translated(x, -262.0f)), 17.0f, colour, juce::Justification::centred, true, 0.12f);
        };
        label("VOLUME", -122.0f, volumeLamp());
        label("FILTER", 122.0f, filterLamp());
        // The well the core sits in.
        g.setColour(station::groove());
        g.fillEllipse(disc(core + 5.0f));
        g.setGradientFill(juce::ColourGradient(station::mixed(station::screen(), black, 0.4f), middle.x, middle.y - core, station::mixed(station::screen(), light, 0.12f), middle.x, middle.y + core, false));
        g.fillEllipse(disc(core));
        juce::Path rim;
        rim.addEllipse(disc(core));
        station::glow(g, rim, light, 0.035f, 16.0f);
        ring(core, station::mixed(lineStrong, light, 0.35f), 2.0f);
    }
};
} // namespace alien::mothership
