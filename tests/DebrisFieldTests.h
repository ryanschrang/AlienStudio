#pragma once
// Debris Field (DebrisFieldSkin.h): the tones on its screen are compared with the sound the synth makes, and its window
// with the standard one.
#include "SynthSkinTests.h"

namespace debristest {
using alien::Patch;
using alien::Waveform;
using synthskin::rate;
namespace desk = alien::synthstation;
namespace field = alien::debrisfield;
namespace station = alien::stock::station;

static Patch struck(int material, double hardness = 0.8, double ring = 2.0) {
    auto p = alien::presets[static_cast<std::size_t>(synthskin::firstOf(Waveform::modal))];
    p.attack = p.decay = 0.0; p.sustain = 1.0; p.cutoff = 20000.0; p.resonance = 0.0;
    p.material = material; p.hardness = hardness; p.ring = ring;
    return p;
}
static std::vector<double> strike(const Patch& patch, int length, int note = 60, double velocity = field::auditionVelocity, int held = 1 << 30) {
    auto engine = std::make_unique<alien::SynthEngine>();
    engine->prepare(rate);
    engine->setPatch(patch);
    engine->noteOn(note, static_cast<float>(velocity));
    std::vector<double> out;
    for (int i = 0; i < length; ++i) {
        if (i == held) engine->noteOff(note);
        out.push_back(static_cast<double>(engine->nextSample()) * 8.0 / velocity);   // one voice is an eighth of the mix
    }
    return out;
}
struct Heard { std::array<double, alien::modal::modes> level{}; double unexplained{}; };
// The level of each fading tone in `sound` as sample `from` starts, by least squares over `length` samples, and the
// share of the sound that no such tone explains (which is large if a pitch or a ring time is wrong).
static Heard listen(const std::vector<double>& sound, const field::Tones& tones, double note, int from, int length) {
    const int n = 2 * tones.count;
    const auto wave = [&](int k, double i) {
        const auto& tone = tones.tone[static_cast<std::size_t>(k / 2)];
        const double a = juce::MathConstants<double>::twoPi * tone.ratio * note / rate * i;
        return std::exp(-i / (tone.seconds * rate)) * (k % 2 ? std::sin(a) : std::cos(a));
    };
    std::vector<std::vector<double>> m(static_cast<std::size_t>(n), std::vector<double>(static_cast<std::size_t>(n) + 1, 0.0));
    std::vector<double> v(static_cast<std::size_t>(n));
    for (int i = 0; i < length; ++i) {
        for (int k = 0; k < n; ++k) v[static_cast<std::size_t>(k)] = wave(k, i);
        for (std::size_t a = 0; a < v.size(); ++a) {
            for (std::size_t b = 0; b < v.size(); ++b) m[a][b] += v[a] * v[b];
            m[a][v.size()] += v[a] * sound[static_cast<std::size_t>(from + i)];
        }
    }
    for (std::size_t a = 0; a < v.size(); ++a) {   // Gauss-Jordan
        std::size_t best = a;
        for (std::size_t r = a + 1; r < v.size(); ++r) if (std::abs(m[r][a]) > std::abs(m[best][a])) best = r;
        std::swap(m[a], m[best]);
        for (std::size_t r = 0; r < v.size(); ++r) {
            if (r == a) continue;
            const double f = m[r][a] / m[a][a];
            for (std::size_t c = a; c <= v.size(); ++c) m[r][c] -= f * m[a][c];
        }
    }
    for (std::size_t a = 0; a < v.size(); ++a) v[a] = m[a][v.size()] / m[a][a];
    Heard out;
    for (int k = 0; k < tones.count; ++k) out.level[static_cast<std::size_t>(k)] = std::hypot(v[static_cast<std::size_t>(2 * k)], v[static_cast<std::size_t>(2 * k + 1)]);
    double all = 0, rest = 0;
    for (int i = 0; i < length; ++i) {
        double made = 0;
        for (int k = 0; k < n; ++k) made += v[static_cast<std::size_t>(k)] * wave(k, i);
        const double real = sound[static_cast<std::size_t>(from + i)];
        all += real * real; rest += (real - made) * (real - made);
    }
    out.unexplained = std::sqrt(rest / all);
    return out;
}
static double decibels(double a, double b) { return 20.0 * std::log10(a / b); }

static void soundChecks() {
    // Every peak: its pitch, its height and its ring time, for each material and from the softest to the hardest mallet.
    for (int material = 0; material < alien::modal::materialCount; ++material)
        for (const double hardness : {0.0, 0.5, 1.0}) {
            const auto patch = struck(material, hardness);
            const auto tones = field::tonesOf(patch);
            const auto& body = alien::modal::materials[static_cast<std::size_t>(material)];
            require(tones.count == std::count_if(body.ratio.begin(), body.ratio.end(), [](double r) { return r > 0.0; }), "a peak for every tone of the material");
            const auto sound = strike(patch, 24000);
            const int end = field::strikeSamples(patch, field::auditionVelocity, rate) - 1;
            const auto heard = listen(sound, tones, field::middleC, end, 4800), after = listen(sound, tones, field::middleC, end + 14400, 4800);
            require(heard.unexplained < 0.002 && after.unexplained < 0.002, "a struck sound is the tones on the screen and nothing else");
            for (std::size_t i = 0; i < static_cast<std::size_t>(tones.count); ++i) {
                const auto& tone = tones.tone[i];
                if (field::heightOf(tone.level, tones.loudest()) > 0.0f) require(std::abs(decibels(heard.level[i], tone.level)) < 0.2, "a peak is as high as its tone is loud when the mallet leaves it");
                if (field::heightOf(tone.levelAfter(0.3), tones.loudest()) > 0.0f) require(std::abs(decibels(after.level[i], tone.levelAfter(0.3))) < 0.2, "and its fill as high as the tone still is 0.3 s later");
            }
        }
    // The filter is in the picture too.
    for (const auto& [cutoff, resonance] : std::initializer_list<std::pair<double, double>>{{16000.0, 0.0}, {900.0, 0.0}, {900.0, 0.1}, {1500.0, 0.5}, {700.0, 1.0}})
        for (const int material : {2, 3}) {
            auto patch = struck(material);
            patch.cutoff = cutoff; patch.resonance = resonance;
            const auto tones = field::tonesOf(patch);
            const int end = field::strikeSamples(patch, field::auditionVelocity, rate) - 1, wait = 4800;   // the filter's own ringing has gone by then
            const auto heard = listen(strike(patch, end + wait + 4800), tones, field::middleC, end + wait, 4800);
            for (std::size_t i = 0; i < static_cast<std::size_t>(tones.count); ++i)
                if (field::heightOf(tones.tone[i].level, tones.loudest()) > 0.0f) require(std::abs(decibels(heard.level[i], tones.tone[i].levelAfter(0.1))) < 0.4, "Cutoff and Resonance change the peaks as they change the tones");
        }
    // What the knobs do, in the words of the manual.
    const auto part = [](const Patch& p, std::size_t i) { const auto t = field::tonesOf(p); return t.tone[i].level / t.tone[0].level; };
    require(part(struck(2, 1.0), 4) > 10.0 * part(struck(2, 0.0), 4), "a harder strike brings out the higher tones");
    require(field::strikeSamples(struck(0, 0.5), 1.0, rate) < field::strikeSamples(struck(0, 0.5), 0.3, rate), "and so does a harder hit on the key");
    const auto glass = field::tonesOf(struck(2, 0.8, 2.0));
    require(std::abs(glass.tone[0].seconds - 2.0) < 1.0e-12 && glass.tone[4].seconds < 0.4, "Ring time is the lowest tone's, and higher tones die sooner");
    // The push is a whole number of samples, so tones that are all but silent differ with the sample rate; no others do.
    for (const double hardness : {0.0, 0.5, 0.8, 1.0})
        for (const auto rates : {44100.0, 96000.0}) {
            const auto here = field::tonesOf(struck(2, hardness)), there = field::tonesOf(struck(2, hardness), field::middleC, field::auditionVelocity, rates);
            for (std::size_t i = 0; i < 5; ++i) require(decibels(here.tone[i].level, here.loudest()) < -45.0 || std::abs(decibels(there.tone[i].level, here.tone[i].level)) < 1.0, "the picture holds at other sample rates");
        }
    // A tone too high for the sample rate is left out by the engine, not folded back.
    const double high = 440.0 * std::exp2((100 - 69) / 12.0);
    const auto cut = field::tonesOf(struck(2, 1.0), high);
    require(cut.tone[2].heard && !cut.tone[3].heard && !cut.tone[4].heard && cut.tone[4].level == 0.0, "a very high note loses its highest tones");
    const auto played = listen(strike(struck(2, 1.0), 9600, 100), cut, high, 200, 4800);
    if (played.level[3] >= 1.0e-3 || played.level[4] >= 1.0e-3) std::cerr << "heard " << played.level[0] << ' ' << played.level[3] << ' ' << played.level[4] << '\n';
    require(played.level[3] < 1.0e-3 && played.level[4] < 1.0e-3 && played.level[0] > 0.1, "in the sound as in the figures");
    for (int material = 0; material < alien::modal::materialCount; ++material)
        for (const auto& tone : field::tonesOf(struck(material)).tone) require(tone.ratio == 0.0 || tone.heard, "at middle C every tone plays");
    // Holding the key and letting go.
    const auto loudness = [](const std::vector<double>& s, int from, int to) { double top = 0; for (int i = from; i < to; ++i) top = std::max(top, std::abs(s[static_cast<std::size_t>(i)])); return top; };
    auto damped = struck(1, 0.5, 3.0);
    damped.release = 0.1;
    const auto held = strike(damped, 48000), let = strike(damped, 48000, 60, field::auditionVelocity, 9600);
    require(loudness(held, 47000, 48000) > 0.5 * loudness(held, 0, 9600) && loudness(let, 14500, 48000) == 0.0, "a held note rings on, and letting go damps it within the Release time");
}

static juce::MouseEvent mouse(juce::Component& on, juce::Point<float> at, bool pressed) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), at, pressed ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &on, &on, now, at, now, 1, false};
}

static void windowChecks() {
    namespace ui = alien::ui;
    require(field::ratioText(1.0) == ui::utf8("\xc3\x97") + "1" && field::ratioText(5.40).endsWith("5.4") && field::ratioText(13.34).endsWith("13.34") && field::ratioText(10.0).endsWith("10"), "a tone's pitch reads as times the note");
    require(field::secondsText(2.0) == "2.00 s" && field::secondsText(0.3512) == "351 ms" && field::secondsText(0.0042) == "4.2 ms" && field::secondsText(10.0) == "10.0 s", "and its ring time in at most three figures");
    for (const auto& body : alien::modal::materials)
        for (const double ratio : body.ratio) require(ratio == 0.0 || field::ringPlot.reduced(10.0f, 0.0f).contains(field::ratioX(ratio), field::ringPlot.getCentreY()), "every material fits the screen's scale");

    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto preset = synthskin::factory(synthskin::firstOf(Waveform::modal), "Test");
    preset.patch.material = 2; preset.patch.resonance = 0.15;
    ui::stationFaces = false;
    alien::SynthPatchEditor standard(preset, {}, {}, {});
    require(standard.desk() == nullptr, "the standard window opens unless Field Station is on");
    ui::stationFaces = true;
    Patch heard{}; bool retriggered = false; int auditions = 0; alien::user_synth::Preset saved;
    {
        alien::SynthPatchEditor editor(preset, [&](Patch p, bool again) { heard = p; retriggered = again; ++auditions; }, [&](alien::user_synth::Preset p) { saved = std::move(p); return true; }, {});
        require(editor.desk() != nullptr, "a struck sound opens as Debris Field when Field Station is on");
        const auto before = synthskin::controlsOf(standard), controls = synthskin::controlsOf(editor);
        for (const char* name : {"Material", "Strike hardness", "Ring time (s)", "Cutoff (Hz)", "Filter resonance", "Attack (s)", "Release (s)", "Preset name", "Audition C4", "Save preset"})
            require(controls.count(name) == 1, "the page has its controls under the names they always had");
        for (const auto& [name, control] : controls) {
            const auto was = before.find(name);
            if (name == "Sound" || name == "Voice") continue;   // the page switch
            require(was != before.end(), "and no control the standard window lacks");
            if (auto* slider = dynamic_cast<juce::Slider*>(control)) {
                auto& other = dynamic_cast<juce::Slider&>(*was->second);
                require(slider->getRange() == other.getRange() && slider->getInterval() == other.getInterval() && slider->getSkewFactor() == other.getSkewFactor() && slider->getValue() == other.getValue()
                            && slider->getTooltip() == other.getTooltip(), "a knob keeps its range, step, curve, value and tooltip");
            } else if (auto* box = dynamic_cast<juce::ComboBox*>(control)) {
                auto& other = dynamic_cast<juce::ComboBox&>(*was->second);
                require(box->getNumItems() == other.getNumItems() && box->getSelectedId() == other.getSelectedId() && box->getTooltip() == other.getTooltip(), "a list keeps its choices");
            }
        }
        synthskin::layoutChecks(editor);
        // Between them the two pages have every control of the standard window, each the very same control on both.
        editor.desk()->turnTo(1);
        const auto voice = synthskin::controlsOf(editor);
        for (const auto& [name, control] : before) {
            const auto own = controls.find(name), other = voice.find(name);
            if (own == controls.end() && other == voice.end()) std::cerr << name << '\n';
            require(own != controls.end() || other != voice.end(), "every control of the standard window is on one of the two pages");
            require(own == controls.end() || other == voice.end() || own->second == other->second, "a control on both is one control");
        }
        for (const char* name : {"Material", "Strike hardness", "Ring time (s)"}) require(voice.count(name) == 0, "what only a struck sound has is on its own page");
        synthskin::layoutChecks(editor);
        editor.mouseDown(mouse(editor, field::pieceArea(0).getCentre(), true));
        require(auditions == 0, "the wreckage cannot be clicked from the other page");
        editor.desk()->turnTo(0);
        require(synthskin::controlsOf(editor) == controls, "and back again");
        const auto knob = [&](const char* name) -> juce::Slider& { return dynamic_cast<juce::Slider&>(*controls.at(name)); };
        auto& list = dynamic_cast<juce::ComboBox&>(*controls.at("Material"));
        const auto shot = [&] { return editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f); };
        const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
            const auto r = part.toNearestInt();
            for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
            return false;
        };
        auto last = shot();
        const int stills = editor.desk()->stillsDrawn();
        const auto changes = [&](juce::Rectangle<float> part) { const auto now = shot(); const bool did = differs(last, now, part); return did; };

        for (const auto& [name, field, again] : std::initializer_list<std::tuple<const char*, double Patch::*, bool>>{{"Strike hardness", &Patch::hardness, true}, {"Ring time (s)", &Patch::ring, true},
                 {"Cutoff (Hz)", &Patch::cutoff, false}, {"Filter resonance", &Patch::resonance, false}, {"Attack (s)", &Patch::attack, true}, {"Release (s)", &Patch::release, true}}) {
            last = shot();
            const double wanted = knob(name).getMinimum() + 0.0625 * (knob(name).getMaximum() - knob(name).getMinimum());
            const double was = knob(name).getValue();
            knob(name).setValue(wanted, juce::sendNotificationSync);
            require(std::abs(heard.*field - wanted) <= knob(name).getInterval() && retriggered == again, "a knob auditions its own setting");
            const bool volume = juce::String(name).startsWith("Attack") || juce::String(name).startsWith("Release");
            if (changes(field::ringScreen) == volume) std::cerr << name << ": was " << was << ", now " << wanted << '\n';
            require(changes(field::ringScreen) == !volume, "the screen follows what changes the tones, and only that");
            require(!changes(field::pieceArea(0)), "and the wreckage stays as it is");
        }
        knob("Ring time (s)").setValue(knob("Ring time (s)").getValueFromText("350 ms"), juce::sendNotificationSync);
        require(std::abs(heard.ring - 0.35) < 1.0e-9, "a typed value works");
        knob("Strike hardness").setValue(knob("Strike hardness").getValueFromText("74 %"), juce::sendNotificationSync);
        require(std::abs(heard.hardness - 0.74) < 1.0e-9, "with its unit");

        // Choosing a material: by the pieces, by the list and by the keyboard.
        const int counted = auditions;
        for (const int i : {0, 1, 3, 2}) {
            last = shot();
            editor.mouseDown(mouse(editor, field::pieceArea(i).getCentre(), true));
            require(heard.material == i && retriggered && list.getSelectedItemIndex() == i, "a click on a piece chooses it, in the list and in the sound");
            require(changes(field::pieceArea(i)) && changes(field::ringScreen), "it lights up and the screen shows its tones");
        }
        require(auditions == counted + 4, "each choice is heard once");
        editor.mouseDown(mouse(editor, {680.0f, 800.0f}, true));
        editor.mouseDown(mouse(editor, field::ringScreen.getCentre(), true));
        require(auditions == counted + 4 && heard.material == 2, "a click elsewhere chooses nothing");
        last = shot();
        list.setSelectedId(1, juce::sendNotificationSync);
        require(heard.material == 0 && changes(field::pieceArea(0)) && changes(field::pieceArea(2)) && !changes(field::pieceArea(3)), "the list lights its piece and puts the last one out");
        require(list.getWantsKeyboardFocus() && list.isEnabled() && list.keyPressed(juce::KeyPress(juce::KeyPress::downKey)), "the list can be used from the keyboard");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);   // a list tells of a key press a moment later
        require(heard.material == 1 && changes(field::pieceArea(1)), "whose arrow keys step through the materials");
        editor.mouseMove(mouse(editor, field::pieceArea(3).getCentre(), false));
        require(editor.getMouseCursor() == juce::MouseCursor(juce::MouseCursor::PointingHandCursor) && heard.material == 1, "a piece shows that it can be clicked");
        editor.mouseMove(mouse(editor, field::ringScreen.getCentre(), false));
        require(editor.getMouseCursor() == juce::MouseCursor(juce::MouseCursor::NormalCursor), "and the screen that it cannot");
        editor.setSize(952, 602);
        shot();
        editor.mouseDown(mouse(editor, field::pieceArea(3).getCentre() * 0.7f, true));
        require(heard.material == 3, "also in the smallest window");
        editor.setSize(1360, 860);
        shot();
        require(editor.desk()->stillsDrawn() == stills + 2, "the metal is drawn again for a new size only, not for a setting");

        clickButton(dynamic_cast<juce::Button&>(*controls.at("Save preset")));
        require(saved.name == "Test" && saved.patch.material == 3 && std::abs(saved.patch.ring - 0.35) < 1.0e-9 && std::abs(saved.patch.hardness - 0.74) < 1.0e-9, "Save keeps every edit");

        const std::vector<std::pair<const char*, ui::Palette>> themes{{"graphite", ui::graphitePalette()}, {"midnight", ui::midnightPalette()}, {"nebula", ui::nebulaPalette()},
            {"roswell", ui::roswellPalette()}, {"oled", ui::deepSpaceOledPalette()}, {"analog", ui::analog1984Palette()}, {"outrun", ui::outrunSynthwavePalette()},
            {"frost", ui::frostStudioPalette()}, {"light", ui::lightPalette()}};
        const auto wear = [&](const ui::Palette& palette) { ui::applyPalette(palette); look.applyCurrentColours(); editor.sendLookAndFeelChange(); };
        const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR");   // pictures for a person to look at
        const auto keep = [&](const juce::String& name) {
            if (directory == nullptr) return;
            juce::File(directory).createDirectory();
            juce::FileOutputStream out(juce::File(directory).getChildFile("debris-" + name + ".png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(shot(), out);
        };
        const auto choose = [&](int material, double hardness, double ring, double cutoff, double resonance) {
            list.setSelectedItemIndex(material, juce::sendNotificationSync);
            knob("Strike hardness").setValue(hardness, juce::sendNotificationSync); knob("Ring time (s)").setValue(ring, juce::sendNotificationSync);
            knob("Cutoff (Hz)").setValue(cutoff, juce::sendNotificationSync); knob("Filter resonance").setValue(resonance, juce::sendNotificationSync);
        };
        choose(2, 0.74, 2.4, 6000.0, 0.15);
        knob("Attack (s)").setValue(0.0, juce::sendNotificationSync); knob("Release (s)").setValue(1.1, juce::sendNotificationSync);
        for (const auto& [name, palette] : themes) {
            wear(palette);
            require(station::KnobLook::lampOf(knob("Strike hardness")) == field::mainLamp() && station::KnobLook::lampOf(knob("Release (s)")) == field::volumeLamp(), "the knobs take the theme's colours");
            for (int i = 0; i < alien::modal::materialCount; ++i) require(ui::contrastRatio(field::pieceLight(i), station::screen()) >= 4.4, "each piece's light can be read on the dark screen");
            keep(name);
            editor.desk()->turnTo(1); keep(juce::String(name) + "-voice"); editor.desk()->turnTo(0);
        }
        if (directory != nullptr) {
            for (const auto& [name, palette] : themes)
                if (std::string_view(name) == "graphite" || std::string_view(name) == "light")
                    for (const int i : {0, 1, 3}) { wear(palette); choose(i, 0.6, 0.8, 16000.0, 0.0); keep(juce::String(name) + "-" + juce::String(i)); }
            wear(ui::graphitePalette());
            editor.setSize(952, 602); keep("small");
            editor.desk()->turnTo(1); keep("small-voice"); editor.desk()->turnTo(0);
            wear(ui::frostStudioPalette()); keep("small-frost");
            wear(ui::graphitePalette()); editor.setSize(1360, 860);
            choose(3, 1.0, 10.0, 20000.0, 1.0); keep("highest");
            choose(0, 0.0, 0.01, 20.0, 0.0); keep("lowest");
            choose(2, 0.8, 2.0, 1400.0, 1.0); keep("resonant");
            alien::locale::setLanguage(alien::locale::Language::spanish);
            alien::SynthPatchEditor spanish(preset, {}, {}, {});
            spanish.setSize(1360, 860);
            juce::FileOutputStream out(juce::File(directory).getChildFile("debris-spanish.png"));
            out.setPosition(0); out.truncate();
            juce::PNGImageFormat().writeImageToStream(spanish.createComponentSnapshot(spanish.getLocalBounds(), true, 1.0f), out);
            alien::locale::setLanguage(alien::locale::Language::english);
        }
        wear(ui::graphitePalette());
    }
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

// The window under a real pointer: what lies on top at each place gets the mouse, as in the app.
static void mouseChecks() {
    alien::ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    alien::ui::stationFaces = true;
    {
        auto preset = synthskin::factory(synthskin::firstOf(Waveform::modal), "Test");
        preset.patch.material = 2;
        alien::SynthPatchEditor editor(preset, {}, {}, {});
        editor.setTopLeftPosition(juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.getPosition());
        editor.addToDesktop(0);
        editor.setVisible(true);
        editor.setAlwaysOnTop(true);   // as in synthskin::mouseChecks
        const auto controls = synthskin::controlsOf(editor);
        auto& list = dynamic_cast<juce::ComboBox&>(*controls.at("Material"));
        auto time = juce::Time::currentTimeMillis();
        const auto move = [&](juce::Point<float> at, bool down) {
            editor.getPeer()->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, at, down ? juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys(), 0.0f, 0.0f, time += 100);
        };
        for (const int i : {0, 1, 3, 2}) {
            const auto at = field::pieceArea(i).getCentre() * (static_cast<float>(editor.getWidth()) / 1360.0f);
            time += 5000;
            require(editor.contains(at), "no other program's window covers the test's");
            move(at, false); move(at, true); move(at, false);
            require(list.getSelectedItemIndex() == i, "a real click on a piece chooses it");
        }
        for (const char* name : {"Strike hardness", "Ring time (s)", "Cutoff (Hz)", "Filter resonance", "Attack (s)", "Release (s)"}) {
            auto& knob = dynamic_cast<juce::Slider&>(*controls.at(name));
            knob.setValue(knob.proportionOfLengthToValue(0.3), juce::dontSendNotification);
            const double before = knob.getValue();
            const auto centre = editor.getLocalPoint(&knob, knob.getLocalBounds().toFloat().getCentre());
            time += 5000;
            move(centre, false);
            for (int up = 0; up <= 40; up += 10) move(centre.translated(0.0f, static_cast<float>(-up)), true);
            move(centre.translated(0.0f, -40.0f), false);
            require(knob.getValue() > before, "every knob turns from its very centre");
        }
    }
    alien::ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void checks() {
    soundChecks();
    windowChecks();
    mouseChecks();
    std::cout << "PASS: Debris Field shows the tones the synth plays, and its pieces choose the material\n";
}
} // namespace debristest
