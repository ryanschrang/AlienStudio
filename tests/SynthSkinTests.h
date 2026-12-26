#pragma once
// The synth editor's Field Station pages (FieldStationSynth.h). Each page's picture is compared with sound the synth makes.
#include "PresetBrowser.h"
#include <cmath>
#include <map>

namespace synthskin {
using alien::Patch;
using alien::Waveform;
namespace desk = alien::synthstation;
namespace ship = alien::mothership;
namespace station = alien::stock::station;
constexpr double rate = 48000.0;

static alien::user_synth::Preset factory(int index, const juce::String& name = {}) { return {name, index, alien::presets[static_cast<std::size_t>(index)]}; }
static int firstOf(Waveform wave) {
    int i = 0;
    while (alien::presets[static_cast<std::size_t>(i)].waveform != wave) ++i;
    return i;
}
// One note of the real engine: middle C, let go after `held` samples.
static std::vector<double> play(const Patch& patch, int length, int held = 1 << 30, int wheel = 0) {
    auto engine = std::make_unique<alien::SynthEngine>();
    engine->prepare(rate);
    engine->setPatch(patch);
    engine->setModulation(0, wheel);
    engine->noteOn(60, 1.0f);
    std::vector<double> out;
    for (int i = 0; i < length; ++i) {
        if (i == held) engine->noteOff(60);
        out.push_back(static_cast<double>(engine->nextSample()));
    }
    return out;
}
static bool sameSound(const Patch& a, const Patch& b, int wheel = 0) {
    const auto one = play(a, 9600, 4800, wheel), two = play(b, 9600, 4800, wheel);
    for (std::size_t i = 0; i < one.size(); ++i) if (std::abs(one[i] - two[i]) > 1.0e-7) return false;
    return true;
}
// A plain tone held at one level, so that whatever moves its level can be read off sample by sample.
static Patch steady() {
    Patch p{Waveform::sine, 0.0, 0.0, 1.0, 0.0, 20000.0};
    return p;
}
template <typename Expected> static bool levelFollows(const std::vector<double>& sound, const std::vector<double>& plain, Expected&& expected, double tolerance) {
    double top = 0;
    int compared = 0;
    for (const double v : plain) top = std::max(top, std::abs(v));
    for (std::size_t i = 0; i < sound.size(); ++i) {
        if (std::abs(plain[i]) < 0.3 * top) continue;
        const double wanted = expected(static_cast<double>(i));
        if (wanted < -1.0e6) continue;   // too close to a jump to call
        ++compared;
        if (std::abs(sound[i] / plain[i] - wanted) > tolerance) return false;
    }
    return compared > 1000;
}

static void soundChecks() {
    // The LFO screens: one cycle from the start of the note, in the engine's own direction.
    const auto plain = play(steady(), 9600);
    for (int shape = 0; shape < alien::lfoshape::count; ++shape) {
        auto moving = steady();
        moving.lfo1Shape = shape; moving.lfo1Rate = 5.0;   // one cycle in 9600 samples
        moving.modSource1 = alien::modsource::lfo1; moving.modTarget1 = alien::modtarget::level; moving.modAmount1 = 0.5;
        require(levelFollows(play(moving, 9600), plain, [&](double i) {
            const double phase = i / 9600.0;
            if (std::min({phase, std::abs(phase - 0.5), 1.0 - phase}) < 0.001) return -1.0e9;
            return 1.0 + 0.5 * ship::lfoLevel(shape, phase);
        }, 0.002), "an LFO's screen draws the shape the synth makes, from the start of a note");
    }
    // The rim lights: the envelope's level through a note.
    for (const auto& [a, d, s, r] : std::initializer_list<std::array<double, 4>>{{0.05, 0.1, 0.4, 0.2}, {0.0, 0.05, 1.0, 0.1}, {0.02, 0.08, 0.0, 0.1}}) {
        auto shaped = steady();
        shaped.attack = a; shaped.decay = d; shaped.sustain = s; shaped.release = r;
        const ship::Envelope line{a, d, s, r};
        const int length = static_cast<int>(line.span() * rate), held = static_cast<int>(line.noteOff() * rate);
        require(levelFollows(play(shaped, length, held), play(steady(), length), [&](double i) { return line.level((i + 1.0) / rate); }, 0.01),
                "the rim lights show the level a note has, from its start to its end");
        require(line.level(0.0) == 0.0 && line.level(line.span()) < 1.0e-9 && line.noteOff() > a + d, "which begins and ends in silence and is held for a while");
    }
    require(ship::Envelope{0, 0, 1, 0}.span() > 0.0, "an envelope without times still has something to draw");
    // The line round Cutoff: where the filter envelope takes the cutoff.
    for (const double octaves : {2.0, -1.5}) {
        auto swept = factory(0).patch;
        swept.attack = swept.decay = 0.0; swept.sustain = 1.0; swept.cutoff = 900.0;
        swept.filterEnv = octaves; swept.filterAttack = swept.filterDecay = 0.0; swept.filterSustain = 1.0;
        auto moved = swept;
        moved.filterEnv = 0.0; moved.cutoff = ship::reachHz(swept);
        const auto one = play(swept, 9600), two = play(moved, 9600);
        double apart = 0;
        for (std::size_t i = 4800; i < one.size(); ++i) apart = std::max(apart, std::abs(one[i] - two[i]));
        require(apart < 1.0e-5, "the filter envelope opens the filter as far as its line says");
        require(!sameSound(swept, [&] { auto off = swept; off.filterEnv = 0.0; return off; }()), "which can be heard");
    }
    // What the window shows as doing nothing does nothing, and what it shows as working can be heard.
    const auto slotIsHonest = [](Patch p, int source, int target) {
        auto with = p;
        with.modSource1 = source; with.modTarget1 = target; with.modAmount1 = 0.5;
        return desk::slotWorks(with, 0) == !sameSound(with, p, 100);
    };
    for (const auto wave : {Waveform::sine, Waveform::saw, Waveform::square})
        for (int source = 0; source < alien::modsource::count; ++source)
            for (int target = 0; target < alien::modtarget::count; ++target)
                require(slotIsHonest(factory(firstOf(wave)).patch, source, target), "a modulation slot is lit when it changes the sound, and only then");
    for (const auto wave : {Waveform::fm, Waveform::wavetable, Waveform::operators, Waveform::pulse, Waveform::unison, Waveform::additive, Waveform::modal})
        for (const int target : {alien::modtarget::timbre, alien::modtarget::pulseWidth}) {
            auto p = factory(firstOf(wave)).patch;
            p.pwmDepth = 0.0; p.pulseWidth = 0.25;
            require(slotIsHonest(p, alien::modsource::velocity, target), "also for the other sounds' own targets");
        }
    auto p = factory(0).patch;
    p.modSource1 = alien::modsource::velocity; p.modTarget1 = alien::modtarget::level;
    require(!desk::slotWorks(p, 0), "a slot without an amount does nothing");
    const auto differs = [](Patch from, double Patch::* field, double value) { auto to = from; to.*field = value; return !sameSound(from, to); };
    p = factory(0).patch;
    require(!desk::filterEnvelopeWorks(p) && !differs(p, &Patch::filterAttack, 0.05), "with Filter env at 0 the filter envelope is unlit and silent");
    p.filterEnv = 1.0;
    require(desk::filterEnvelopeWorks(p) && differs(p, &Patch::filterAttack, 0.05), "and lit once it opens the filter");
    p.filterEnv = 0.0; p.modSource2 = alien::modsource::filterEnv; p.modTarget2 = alien::modtarget::pitch; p.modAmount2 = 0.3;
    require(desk::filterEnvelopeWorks(p) && differs(p, &Patch::filterAttack, 0.05), "or once a modulation slot uses it");
    require(!desk::lfoWorks(p, 1) && !differs(p, &Patch::lfo1Rate, 9.0), "an LFO that no slot uses is unlit and silent");
    p.modSource2 = alien::modsource::lfo1;
    require(desk::lfoWorks(p, 1) && !desk::lfoWorks(p, 2) && differs(p, &Patch::lfo1Rate, 9.0) && !differs(p, &Patch::lfo2Rate, 9.0), "and lit once one does");
    p = factory(0).patch;
    p.layerWave = 0;
    for (const auto field : {&Patch::layerSemitones, &Patch::layerDetune, &Patch::layerMix, &Patch::layerPressure})
        require(!differs(p, field, 0.7), "with Layer wave Off the layer's knobs change nothing");
    require(!differs(p, &Patch::fxChorusRate, 3.0), "nor does Chorus rate without Chorus");
}

static void unitChecks() {
    using desk::Unit;
    const auto dash = alien::ui::utf8("\xe2\x80\x93");
    for (const auto& [unit, value, text] : std::initializer_list<std::tuple<Unit, double, juce::String>>{
             {Unit::seconds, 0.012, "12 ms"}, {Unit::seconds, 0.0, "0 ms"}, {Unit::seconds, 1.25, "1.25 s"}, {Unit::seconds, 10.0, "10 s"}, {Unit::hertz, 725.0, "725 Hz"},
             {Unit::hertz, 2400.0, "2.4 kHz"}, {Unit::hertz, 12345.0, "12.345 kHz"}, {Unit::hertz, 0.05, "0.05 Hz"}, {Unit::percent, 0.7, "70 %"}, {Unit::percent, 0.705, "70.5 %"},
             {Unit::semitones, 12.0, "+12 st"}, {Unit::semitones, -7.25, dash + "7.25 st"}, {Unit::cents, 0.0, "0 ct"}, {Unit::octaves, 1.8, "+1.8 oct"}, {Unit::signedPercent, -0.25, dash + "25 %"}})
        require(desk::valueText(unit, value) == text && std::abs(desk::typedValue(unit, text, value, 0.0) - value) < 1.0e-9, "a value reads with its unit and can be typed back");
    const auto typed = [](Unit unit, const char* text, double shown, double lowest, double wanted) { return std::abs(desk::typedValue(unit, text, shown, lowest) - wanted) < 1.0e-9; };
    require(typed(Unit::seconds, "0.02", 0.012, 0, 0.02) && typed(Unit::seconds, "20", 0.012, 0, 0.02) && typed(Unit::seconds, "5", 0.012, 0, 0.005) && typed(Unit::seconds, "5", 2.0, 0, 5.0)
                && typed(Unit::seconds, "1.5 s", 0.012, 0, 1.5) && typed(Unit::seconds, "300ms", 2.0, 0, 0.3), "times can be typed with or without a unit");
    require(typed(Unit::hertz, "2400", 725, 20, 2400) && typed(Unit::hertz, "3", 2400, 20, 3000) && typed(Unit::hertz, "2.4k", 725, 20, 2400) && typed(Unit::hertz, "3", 4, 0.05, 3), "frequencies too");
    require(typed(Unit::percent, "70", 0.1, 0, 0.7) && typed(Unit::percent, "0.7", 0.1, 0, 0.7) && typed(Unit::percent, "0.7 %", 0.1, 0, 0.007) && typed(Unit::signedPercent, "-25", 0.1, -1, -0.25), "and amounts");
    require(typed(Unit::seconds, "soon", 0.012, 0, 0.012), "words change nothing");
}

using Named = std::map<juce::String, juce::Component*>;
static Named controlsOf(alien::SynthPatchEditor& editor) {
    Named found;
    for (auto* child : editor.getChildren()) {
        if (!child->isVisible() || dynamic_cast<juce::Label*>(child) != nullptr) continue;
        const auto* button = dynamic_cast<juce::TextButton*>(child);
        found[button != nullptr ? button->getButtonText() : child->getName()] = child;
    }
    return found;
}

// Every control of the standard window is in the skinned one, and works the same.
static void sameControls(const alien::user_synth::Preset& preset) {
    alien::ui::stationFaces = false;
    alien::SynthPatchEditor standard(preset, {}, {}, {});
    require(standard.desk() == nullptr && standard.getWidth() == 460, "the standard window opens unless Field Station is on");
    alien::ui::stationFaces = true;
    alien::SynthPatchEditor skinned(preset, {}, {}, {});
    alien::ui::stationFaces = false;
    require(skinned.desk() != nullptr, "a sine, saw or square opens as Mothership when Field Station is on");
    const auto before = controlsOf(standard), after = controlsOf(skinned);
    require(before.size() == after.size() && before.size() == 39, "the skin has every control of the standard window and no others");
    for (const auto& [name, control] : before) {
        const auto found = after.find(name);
        require(found != after.end(), "under the same name");
        if (auto* slider = dynamic_cast<juce::Slider*>(control)) {
            auto* other = dynamic_cast<juce::Slider*>(found->second);
            require(other != nullptr && other->getMinimum() == slider->getMinimum() && other->getMaximum() == slider->getMaximum() && other->getInterval() == slider->getInterval()
                        && other->getSkewFactor() == slider->getSkewFactor() && other->getValue() == slider->getValue() && other->getTooltip() == slider->getTooltip(),
                    "a knob keeps its range, step, curve, value and tooltip");
            require(std::abs(other->getValueFromText(other->getTextFromValue(other->getMaximum())) - other->getMaximum()) < 1.0e-6
                        && std::abs(other->getValueFromText(other->getTextFromValue(other->getMinimum())) - other->getMinimum()) < 1.0e-6, "and both ends can be typed");
        } else if (auto* box = dynamic_cast<juce::ComboBox*>(control)) {
            auto* other = dynamic_cast<juce::ComboBox*>(found->second);
            require(other != nullptr && other->getNumItems() == box->getNumItems() && other->getSelectedId() == box->getSelectedId() && other->getTooltip() == box->getTooltip(), "a list keeps its choices");
        }
    }
}

static void layoutChecks(alien::SynthPatchEditor& editor) {
    for (const float scale : {1.0f, desk::DeskBoard::smallestScale}) {
        const auto size = desk::DeskBoard::sizeFor(scale);
        editor.setSize(size.x, size.y);
        const auto controls = controlsOf(editor);
        for (const auto& [name, control] : controls) {
            const auto r = control->getBounds();
            require(editor.getLocalBounds().contains(r) && r.getWidth() >= 40 && r.getHeight() >= 18, "a control is inside the window and large enough");
            for (const auto& [otherName, other] : controls) require(other == control || !r.intersects(other->getBounds()), "controls do not overlap");
            if (auto* slider = dynamic_cast<juce::Slider*>(control)) {
                const juce::Label* value = nullptr;
                for (auto* child : slider->getChildren()) if (auto* label = dynamic_cast<juce::Label*>(child)) value = label;
                require(value != nullptr, "a knob shows its value");
                for (const double v : {slider->getMinimum(), slider->getMaximum(), slider->getMinimum() + 0.777 * (slider->getMaximum() - slider->getMinimum())}) {
                    const auto text = slider->getTextFromValue(std::round(v / slider->getInterval()) * slider->getInterval());
                    if (juce::GlyphArrangement::getStringWidth(value->getFont(), text) > static_cast<float>(value->getWidth())) std::cerr << name << ": " << text << '\n';
                    require(juce::GlyphArrangement::getStringWidth(value->getFont(), text) <= static_cast<float>(value->getWidth()), "every value fits under its knob");
                }
                if (slider->isRotary() && name != "Cutoff (Hz)") {
                    const auto font = station::lettering(station::KnobLook::nameSize(static_cast<float>(r.getWidth()), static_cast<float>(r.getHeight() - slider->getTextBoxHeight())));
                    if (juce::GlyphArrangement::getStringWidth(font, station::KnobLook::nameOf(*slider).toUpperCase()) > static_cast<float>(r.getWidth())) std::cerr << name << '\n';
                    require(juce::GlyphArrangement::getStringWidth(font, station::KnobLook::nameOf(*slider).toUpperCase()) <= static_cast<float>(r.getWidth()), "a knob's whole name is shown");
                }
            } else if (auto* box = dynamic_cast<juce::ComboBox*>(control)) {
                for (auto* child : box->getChildren())
                    if (auto* label = dynamic_cast<juce::Label*>(child))
                        for (int i = 0; i < box->getNumItems(); ++i) {
                            const float room = static_cast<float>(label->getWidth() - label->getBorderSize().getLeftAndRight());
                            if (juce::GlyphArrangement::getStringWidth(label->getFont(), box->getItemText(i)) > room) std::cerr << name << ": " << box->getItemText(i) << '\n';
                            require(juce::GlyphArrangement::getStringWidth(label->getFont(), box->getItemText(i)) <= room, "every choice fits in its list");
                        }
            }
        }
    }
    editor.setSize(1360, 860);
}

static void windowChecks() {
    namespace ui = alien::ui;
    // It opens at full size where it fits, shrinks on smaller screens, and never so far that words are lost.
    require(desk::DeskBoard::scaleFor({0, 0, 1920, 1040}) == 1.0f && desk::DeskBoard::scaleFor({0, 0, 300, 200}) == desk::DeskBoard::smallestScale, "full size on a 1920 x 1080 screen");
    for (const auto screen : {juce::Rectangle<int>(0, 0, 1366, 728), juce::Rectangle<int>(0, 0, 1280, 680), juce::Rectangle<int>(0, 0, 1024, 728)}) {
        const auto size = desk::DeskBoard::sizeFor(desk::DeskBoard::scaleFor(screen));
        require(size.x <= screen.getWidth() && size.y + 40 <= screen.getHeight(), "the window and its title bar fit a small screen");
    }
    for (const auto wave : {Waveform::sine, Waveform::saw, Waveform::square}) sameControls(factory(firstOf(wave), "Test"));
    ui::stationFaces = true;
    for (const auto wave : {Waveform::pulse, Waveform::unison, Waveform::fm, Waveform::additive, Waveform::string, Waveform::drum, Waveform::operators, Waveform::wavetable, Waveform::modal}) {
        alien::SynthPatchEditor other(factory(firstOf(wave)), {}, {}, {});
        require(other.desk() == nullptr, "a sound without a skin keeps the standard window");
    }

    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    Patch heard{}; bool retriggered = false, stopped = false; int auditions = 0; alien::user_synth::Preset saved;
    {
        auto preset = factory(0);
        preset.patch.layerWave = 0;
        alien::SynthPatchEditor editor(preset, [&](Patch patch, bool retrigger) { heard = patch; retriggered = retrigger; ++auditions; },
                                       [&](alien::user_synth::Preset p) { saved = std::move(p); return true; }, [&] { stopped = true; });
        layoutChecks(editor);
        auto controls = controlsOf(editor);
        const auto knob = [&](const char* name) -> juce::Slider& { return dynamic_cast<juce::Slider&>(*controls.at(name)); };
        const auto list = [&](const char* name) -> juce::ComboBox& { return dynamic_cast<juce::ComboBox&>(*controls.at(name)); };
        const auto ring = [&](const char* name) { return station::KnobLook::lampOf(knob(name)); };
        const auto shot = [&](float scale = 1.0f) { return editor.createComponentSnapshot(editor.getLocalBounds(), true, scale); };
        const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
            const auto r = part.toNearestInt();
            for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
            return false;
        };
        shot();
        const int stills = editor.desk()->stillsDrawn();

        // Every control reaches the sound, and restarts the note where the standard window does.
        for (const auto& control : alien::user_synth::controls) {
            if (control.scope != alien::user_synth::ControlScope::common) continue;
            const double middle = control.min + 0.25 * (control.max - control.min);
            knob(control.label).setValue(middle, juce::sendNotificationSync);
            require(std::abs(heard.*control.field - middle) <= control.step && retriggered == control.retrigger, "a knob auditions its own setting");
        }
        knob("Attack (s)").setValue(knob("Attack (s)").getValueFromText("20 ms"), juce::sendNotificationSync);
        require(std::abs(heard.attack - 0.02) < 1.0e-9, "a typed value works");
        clickButton(dynamic_cast<juce::Button&>(*controls.at("Audition C4")));
        require(retriggered && heard.attack == 0.02, "Audition C4 plays the sound being edited");

        // What does nothing is unlit.
        const auto asleep = ship::asleep();
        require(list("Layer wave").getSelectedId() == 1, "the layer starts off");
        for (const char* name : {"Layer pitch (semitones)", "Layer detune (cents)", "Layer mix", "Layer pressure"}) require(ring(name) == asleep && knob(name).isEnabled(), "without a layer its knobs are unlit but still work");
        list("Layer wave").setSelectedId(4, juce::sendNotificationSync);
        require(heard.layerWave == 3 && retriggered && ring("Layer mix") != asleep, "choosing a wave lights them");
        require(ring("Mod 1 amount") == asleep && ring("LFO 1 rate (Hz)") == asleep, "an empty slot and an unused LFO are unlit");
        const auto unused = shot();
        list("Mod 1 source").setSelectedId(2, juce::sendNotificationSync);
        require(ring("Mod 1 amount") == asleep, "also with only a source");
        list("Mod 1 target").setSelectedId(3, juce::sendNotificationSync);
        require(heard.modSource1 == 1 && heard.modTarget1 == 2 && ring("Mod 1 amount") != asleep && ring("LFO 1 rate (Hz)") != asleep && ring("LFO 2 rate (Hz)") == asleep, "a slot with source, target and amount lights, and its LFO with it");
        const auto used = shot();
        require(differs(unused, used, ship::lfoScreen(0)) && !differs(unused, used, ship::lfoScreen(1)), "and so does that LFO's screen");
        list("Mod 1 target").setSelectedId(7, juce::sendNotificationSync);
        require(ring("Mod 1 amount") == asleep, "a saw has no pulse width, so that slot is unlit");
        list("Mod 1 target").setSelectedId(3, juce::sendNotificationSync);
        for (int shape = 2; shape <= 4; ++shape) {
            const auto before = shot();
            list("LFO 1 shape").setSelectedId(shape, juce::sendNotificationSync);
            require(differs(before, shot(), ship::lfoScreen(0)), "an LFO's screen follows its shape");
        }
        knob("Filter env (octaves)").setValue(0.0, juce::sendNotificationSync);
        require(ring("Filter attack (s)") == asleep && ring("Attack (s)") != asleep, "without Filter env the filter's envelope is unlit");
        knob("Filter env (octaves)").setValue(2.0, juce::sendNotificationSync);
        require(ring("Filter attack (s)") != asleep, "and lights with it");
        const auto rim = juce::Rectangle<float>(ship::middle.x - ship::lightRing - 8.0f, ship::middle.y - 60.0f, 16.0f, 120.0f), otherRim = rim.withX(ship::middle.x + ship::lightRing - 8.0f);
        const auto held = shot();
        knob("Sustain").setValue(0.9, juce::sendNotificationSync);
        const auto louder = shot();
        require(differs(held, louder, rim) && !differs(held, louder, otherRim), "the left rim lights follow the volume envelope");
        knob("Filter sustain").setValue(0.9, juce::sendNotificationSync);
        require(differs(louder, shot(), otherRim), "and the right ones the filter envelope");
        require(editor.desk()->stillsDrawn() == stills, "the metal is not drawn again for a setting");

        // Saving.
        auto& save = dynamic_cast<juce::Button&>(*controls.at("Save preset"));
        const auto status = [&] { return editor.desk()->part<juce::Label>("status").getText(); };
        clickButton(save);
        require(saved.name.isEmpty() && status() == "Enter a preset name." && editor.desk()->part<juce::Label>("status").isVisible(), "a preset needs a name, and the window says so");
        dynamic_cast<juce::TextEditor&>(*controls.at("Preset name")).setText("Skinned saw", false);
        clickButton(save);
        require(saved.name == "Skinned saw" && saved.patch.attack == 0.02 && saved.patch.layerWave == 3 && saved.patch.modTarget1 == 2 && status() == "Preset saved.", "Save keeps every edit");

        // Themes, also while the window is open.
        const auto metal = [&] { return shot().getPixelAt(12, 440); };
        const auto graphite = metal();
        const std::vector<std::pair<const char*, ui::Palette>> themes{{"graphite", ui::graphitePalette()}, {"midnight", ui::midnightPalette()}, {"nebula", ui::nebulaPalette()},
            {"roswell", ui::roswellPalette()}, {"oled", ui::deepSpaceOledPalette()}, {"analog", ui::analog1984Palette()}, {"outrun", ui::outrunSynthwavePalette()},
            {"frost", ui::frostStudioPalette()}, {"light", ui::lightPalette()}};
        const auto wear = [&](const ui::Palette& palette) { ui::applyPalette(palette); look.applyCurrentColours(); editor.sendLookAndFeelChange(); };
        for (const auto& [name, palette] : themes) {
            wear(palette);
            require(ring("Attack (s)") == ship::volumeLamp() && ring("Filter attack (s)") == ship::filterLamp() && ring("Cutoff (Hz)") == ship::mainLamp(), "the knobs take the theme's colours");
            for (const auto lamp : {ship::volumeLamp(), ship::filterLamp(), ship::mainLamp()}) require(ui::contrastRatio(lamp, station::plate()) >= 4.4, "which stand out from the metal");
            require(name == std::string_view("graphite") || metal() != graphite, "and so does the metal");
        }
        if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
            juce::File(directory).createDirectory();
            const auto keep = [&](const juce::String& name) {
                juce::FileOutputStream out(juce::File(directory).getChildFile("mothership-" + name + ".png"));
                out.setPosition(0); out.truncate();
                juce::PNGImageFormat().writeImageToStream(shot(), out);
            };
            const auto choose = [&](std::initializer_list<std::pair<const char*, double>> values) {
                for (const auto& [name, value] : values) {
                    if (auto* slider = dynamic_cast<juce::Slider*>(controls.at(name))) slider->setValue(value, juce::sendNotificationSync);
                    else list(name).setSelectedId(static_cast<int>(value), juce::sendNotificationSync);
                }
            };
            choose({{"Attack (s)", 0.012}, {"Decay (s)", 0.34}, {"Sustain", 0.7}, {"Release (s)", 0.62}, {"Cutoff (Hz)", 2400}, {"Filter resonance", 0.45}, {"Filter env (octaves)", 1.8},
                    {"Filter attack (s)", 0.25}, {"Filter decay (s)", 0.48}, {"Filter sustain", 0.3}, {"Filter release (s)", 0.5}, {"Layer wave", 4}, {"Layer pitch (semitones)", 12},
                    {"Layer detune (cents)", 7}, {"Layer mix", 0.35}, {"Layer pressure", 0}, {"LFO 1 shape", 1}, {"LFO 1 rate (Hz)", 4}, {"LFO 2 shape", 2}, {"LFO 2 rate (Hz)", 0.4},
                    {"Mod 1 source", 2}, {"Mod 1 target", 2}, {"Mod 1 amount", 0.06}, {"Mod 2 source", 3}, {"Mod 2 target", 3}, {"Mod 2 amount", 0.42}, {"Mod 3 source", 5}, {"Mod 3 target", 4},
                    {"Mod 3 amount", 0.6}, {"Mod 4 source", 6}, {"Mod 4 target", 6}, {"Mod 4 amount", -0.25}, {"Drive", 0.28}, {"Bit crush", 0}, {"Chorus", 0.55}, {"Chorus rate (Hz)", 0.7}});
            for (const auto& [name, palette] : themes) { wear(palette); keep(name); }
            wear(ui::graphitePalette());
            const auto small = desk::DeskBoard::sizeFor(desk::DeskBoard::smallestScale);
            editor.setSize(small.x, small.y); keep("small");
            wear(ui::frostStudioPalette()); keep("small-frost");
            wear(ui::graphitePalette()); editor.setSize(1360, 860);
            for (const auto& [name, control] : controls) if (auto* slider = dynamic_cast<juce::Slider*>(control)) slider->setValue(slider->getMaximum(), juce::sendNotificationSync);
            choose({{"LFO 1 shape", 3}, {"LFO 2 shape", 4}});
            keep("highest");
            for (const auto& [name, control] : controls) if (auto* slider = dynamic_cast<juce::Slider*>(control)) slider->setValue(slider->getMinimum(), juce::sendNotificationSync);
            keep("lowest");
            for (const auto wave : {Waveform::sine, Waveform::saw, Waveform::square}) {
                alien::SynthPatchEditor fresh(factory(firstOf(wave)), {}, {}, {});
                fresh.setSize(1360, 860);
                juce::FileOutputStream out(juce::File(directory).getChildFile("mothership-new-" + juce::String(static_cast<int>(wave)) + ".png"));
                out.setPosition(0); out.truncate();
                juce::PNGImageFormat().writeImageToStream(fresh.createComponentSnapshot(fresh.getLocalBounds(), true, 1.0f), out);
            }
        }
        wear(ui::graphitePalette());
    }
    require(stopped && auditions > 0, "closing the window stops the note");
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// The big knob, turned and typed into with the mouse itself: a real window finds what is under the pointer.
static void mouseChecks() {
    alien::ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    alien::ui::stationFaces = true;
    {
        alien::SynthPatchEditor editor(factory(0), {}, {}, {});
        editor.setTopLeftPosition(juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.getPosition());
        editor.addToDesktop(0);
        editor.setVisible(true);
        editor.setAlwaysOnTop(true);   // Windows gives the mouse to whichever window is in front, so another program's must not cover this one
        auto& knob = dynamic_cast<juce::Slider&>(*controlsOf(editor).at("Cutoff (Hz)"));
        juce::Label* number = nullptr;
        for (auto* child : knob.getChildren()) if (auto* label = dynamic_cast<juce::Label*>(child)) number = label;
        require(number != nullptr, "the big knob has its number");
        auto time = juce::Time::currentTimeMillis();
        const auto mouse = [&](juce::Point<int> at, bool down) {
            editor.getPeer()->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, editor.getLocalPoint(&knob, at).toFloat(),
                                               down ? juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(), 0.0f, 0.0f, time += 100);
        };
        const auto drag = [&](juce::Point<int> from) {
            knob.setValue(1000.0, juce::dontSendNotification);
            time += 5000;   // never a double click
            mouse(from, false);
            for (int up = 0; up <= 40; up += 10) mouse(from.translated(0, -up), true);
            mouse(from.translated(0, -40), false);
            return knob.getValue();
        };
        const auto centre = knob.getLocalBounds().getCentre(), digits = number->getBounds().getCentre(), metal = centre.translated(0, -knob.getHeight() * 28 / 100);
        require(knob.getComponentAt(metal) == &knob && knob.getComponentAt(digits) == number, "the number lies on the knob");
        require(editor.contains(editor.getLocalPoint(&knob, metal).toFloat()), "no other program's window covers the test's");
        const double turned = drag(metal);
        require(turned > 1100.0, "a drag up the metal turns the big knob up");
        require(drag(centre) == turned, "and one from its very centre by as much");
        require(drag(digits) == turned && !number->isBeingEdited(), "and one that starts on its number");
        time += 5000;
        mouse(digits, false); mouse(digits, true); mouse(digits, false);
        require(number->isBeingEdited() && knob.getValue() == turned, "a click on the number opens it for typing");
        number->getCurrentTextEditor()->setText("500 Hz", false);
        number->hideEditor(false);
        require(knob.getValue() == 500.0, "and what is typed is used");
    }
    alien::ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// The window as the preset browser opens it, frame and all, with the browser close to the top of the screen.
static void dialogChecks() {
    alien::ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    alien::ui::stationFaces = true;
    {
        juce::Component root;
        alien::PresetBrowser browser;
        root.setBounds(juce::Rectangle<int>(500, 260).withPosition(juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.getPosition().translated(10, 10)));
        browser.setBounds(root.getLocalBounds());
        root.addAndMakeVisible(browser);
        root.addToDesktop(0);
        root.setVisible(true);
        juce::TextEditor* search = nullptr; juce::Button* edit = nullptr;
        for (auto* child : browser.getChildren()) {
            if (child->getName() == "Factory preset search") search = dynamic_cast<juce::TextEditor*>(child);
            if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getButtonText() == "Edit synth...") edit = button;
        }
        require(search != nullptr && edit != nullptr, "the browser can search and edit");
        for (const auto wave : {Waveform::saw, Waveform::fm}) {
            search->setText(alien::presetNames[static_cast<std::size_t>(firstOf(wave))], false);
            search->onTextChange();
            clickButton(*edit);
            juce::DialogWindow* window = nullptr;
            for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
                if (auto* w = dynamic_cast<juce::DialogWindow*>(juce::TopLevelWindow::getTopLevelWindow(i)); w != nullptr && w->getName() == "Edit synth") window = w;
            require(window != nullptr && window->getPeer() != nullptr, "Edit synth opens its window");
            auto* content = window->getContentComponent();
            if (auto* view = dynamic_cast<juce::Viewport*>(content)) content = view->getViewedComponent();
            require((dynamic_cast<alien::SynthPatchEditor&>(*content).desk() != nullptr) == (wave == Waveform::saw), "one with a face and one without");
            const auto frame = window->getPeer()->getFrameSizeIfPresent();
            require(frame && frame->getTop() > 0, "with a title bar of its own");
            const auto whole = frame->addedTo(window->getScreenBounds()), screen = window->getParentMonitorArea();
            std::cout << "  Edit synth window " << whole.toString() << " on screen " << screen.toString() << '\n';
            require(whole.getY() >= screen.getY() && whole.getX() >= screen.getX() && whole.getRight() <= screen.getRight(), "the whole title bar is on the screen");
            require(whole.getHeight() > screen.getHeight() || whole.getBottom() <= screen.getBottom(), "and so is the foot, where it fits");
            window->exitModalState(0);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
        }
    }
    alien::ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void checks() {
    soundChecks();
    unitChecks();
    windowChecks();
    mouseChecks();
    dialogChecks();
    std::cout << "PASS: Mothership shows what the synth does and keeps every control of the standard window\n";
}
} // namespace synthskin
