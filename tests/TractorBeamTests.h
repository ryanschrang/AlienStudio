#pragma once
// Tractor Beam, the wavetable page of the synth editor (TractorBeamSkin.h). Its waves, sweep and grey parts are compared
// with sound the synth makes.
#include "SynthSkinTests.h"

namespace beamskin {
using namespace synthskin;
namespace beam = alien::tractorbeam;
namespace wt = alien::wavetable;

// A table of the user's own: every frame has the first harmonic and one more, a different one in each.
static int ownTable(int frames, bool allTheSame = false) {
    wt::Harmonics h{};
    for (int f = 0; f < frames; ++f) {
        h[static_cast<std::size_t>(f * wt::userHarmonics)] = 1.0f;
        h[static_cast<std::size_t>(f * wt::userHarmonics + 1 + (allTheSame ? 0 : 2 * f))] = 0.7f;
    }
    return wt::userTables().add(h, frames);
}
static Patch scan(int table, double position, double sweep = 0.0, double time = 0.1) {
    auto p = steady();
    p.waveform = Waveform::wavetable;
    p.wtUser = table; p.wtPosition = position; p.wtSweep = sweep; p.wtTime = time;
    return p;
}
// Whether a note of `patch` is the wave the picture draws, read at `positionAt` and sent through the voice's filter.
template <typename Position> static bool playsPicture(const Patch& patch, Position&& positionAt, double tolerance = 1.0e-5) {
    const auto sound = play(patch, 24000);
    const auto table = beam::tableOf(patch);
    const double step = 440.0 * std::exp2(-9.0 / 12.0) / rate, smooth = 1.0 - std::exp(-juce::MathConstants<double>::twoPi * patch.cutoff / rate);
    std::vector<double> drawn;
    double phase = 0, filtered = 0, both = 0, own = 0;
    for (std::size_t i = 0; i < sound.size(); ++i) {
        filtered += smooth * (beam::waveAt(table, phase, positionAt(static_cast<double>(i) / rate)) - filtered);
        drawn.push_back(filtered);
        phase += step; if (phase >= 1.0) phase -= 1.0;
        if (i >= 480) { both += sound[i] * filtered; own += filtered * filtered; }
    }
    const double gain = both / own;   // how loud the synth plays, the same for every wave
    double apart = 0;
    for (std::size_t i = 480; i < sound.size(); ++i) apart = std::max(apart, std::abs(sound[i] - gain * drawn[i]));
    return gain > 0.01 && apart < tolerance;
}

static void soundChecks() {
    const int one = ownTable(1), eight = ownTable(8), same = ownTable(3, true);
    require(one != 0 && eight != 0 && same != 0, "the test's tables fit");
    require(beam::tableOf(scan(0, 0)).frames == 5 && !beam::tableOf(scan(0, 0)).own && beam::tableOf(scan(eight, 0)).frames == 8 && beam::tableOf(scan(eight, 0)).own
                && beam::tableOf(scan(one, 0)).frames == 1, "there are as many waves as the table has frames");
    for (const int table : {0, one, eight})
        for (const double at : {0.0, 0.1, 0.25, 0.437, 0.75, 1.0})
            require(playsPicture(scan(table, at), [&](double) { return at; }), "the bright line is the wave a note has at that position");
    require(!playsPicture(scan(0, 0.437), [](double) { return 0.5; }) && !playsPicture(scan(eight, 0.437), [](double) { return 0.5; }), "and not the wave of another position");

    // The lights on the hull: how much of each frame is in what is heard.
    for (const int slot : {0, one, eight}) {
        const auto table = beam::tableOf(scan(slot, 0));
        for (const double at : {0.0, 0.31, 0.5, 0.88, 1.0}) {
            double sum = 0, mixed = 0;
            for (int f = 0; f < table.frames; ++f) {
                sum += beam::shareOf(table.frames, at, f);
                mixed += beam::shareOf(table.frames, at, f) * beam::waveAt(table, 0.137, beam::positionOf(table.frames, f));
            }
            require(std::abs(sum - 1.0) < 1.0e-9 && std::abs(mixed - beam::waveAt(table, 0.137, at)) < 1.0e-6, "the hull's lights are the shares of the frames in the wave that is heard");
        }
    }

    // The sweep: where it ends, and when it is 95 % of the way there.
    for (const auto& [at, sweep] : std::initializer_list<std::pair<double, double>>{{0.2, 0.5}, {0.8, -0.65}, {0.7, 0.9}, {0.3, -1.0}}) {
        const auto patch = scan(0, at, sweep, 0.08);
        const double end = beam::sweepEnd(patch), start = at;
        require(end >= 0.0 && end <= 1.0 && playsPicture(patch, [&](double t) { return end + (start - end) * std::exp(-t / 0.08); }), "the arrow ends where the sweep ends, at the last frame at most");
        const double settled = beam::settled(patch), reached = 1.0 - std::exp(-settled / 0.08);
        require(std::abs(reached - 0.95) < 0.001, "and the time beside it is when the sweep is 95 % of the way");
    }
    require(beam::sweepEnd(scan(0, 0.7, 0.9)) == 1.0 && beam::sweepEnd(scan(0, 0.3, -1.0)) == 0.0, "it stops at the ends of the table");

    // What the window shows as doing nothing does nothing, and what it shows as working can be heard.
    const auto differs = [](Patch from, double Patch::* field, double value) { auto to = from; to.*field = value; return !sameSound(from, to); };
    for (const int table : {0, one, eight, same})
        for (const auto& [at, sweep] : std::initializer_list<std::pair<double, double>>{{0.5, 0.0}, {0.5, 0.4}, {1.0, 0.4}, {0.0, -0.4}, {1.0, -0.4}}) {
            const auto patch = scan(table, at, sweep);
            const auto works = beam::worksIn(patch);
            require(works.position == (differs(patch, &Patch::wtPosition, 0.33) || differs(patch, &Patch::wtPosition, 0.71)), "Position and the cow are lit when they can be heard");
            require(works.sweep == (sweep == 0.0 ? works.position : differs(patch, &Patch::wtSweep, 0.0)), "Sweep is lit unless the table's end stops it at once");
            require(works.time == differs(patch, &Patch::wtTime, 0.02), "Sweep time is lit while there is a sweep");
        }
    for (const int table : {0, one, eight, same}) {
        auto patch = scan(table, 0.4);
        auto moved = patch;
        moved.modSource1 = alien::modsource::velocity; moved.modTarget1 = alien::modtarget::timbre; moved.modAmount1 = 0.5;
        require(desk::slotWorks(moved, 0) == !sameSound(moved, patch), "a Wave / FM slot is lit when the table has different waves to move through");
    }
}

static void wordChecks() {
    namespace locale = alien::locale;
    const int eight = ownTable(8), one = ownTable(1);
    const auto heard = [](int table, double at) { return beam::heardWords(scan(table, at)); };
    require(heard(0, 0.5).first == "Saw" && heard(0, 0.5).second == "Frame 3 of 5", "on a frame of the built-in table its name is shown");
    require(heard(0, 0.65).first == "Between 3 and 4" && heard(0, 0.65).second == "Saw: 40 %, Square: 60 %", "between two frames both are named, with their shares");
    require(heard(eight, 0.571).first == "Frame 5 of 8" && heard(eight, 0.0).first == "Frame 1 of 8" && heard(eight, 1.0).first == "Frame 8 of 8", "a table of your own has numbers");
    require(heard(eight, 0.64).first == "Between 5 and 6" && heard(eight, 0.64).second == "5: 52 %, 6: 48 %", "also between its frames");
    require(heard(one, 0.7).first == "Frame 1 of 1" && heard(one, 0.7).second == "Position changes nothing", "with one frame the position changes nothing");
    const auto sweep = [](double at, double by, double time) { return beam::sweepWords(scan(0, at, by, time)); };
    require(sweep(0.5, 0.0, 1.0).first == "No sweep" && sweep(0.5, 0.0, 1.0).second.isEmpty() && sweep(1.0, 0.5, 1.0).first == "No sweep", "no sweep is called that");
    require(sweep(0.25, 0.4, 0.4).first == "Sweeps to 3.6" && sweep(0.25, 0.4, 0.4).second == "95 % there after 1.2 s", "a sweep says where it goes and when it is nearly there");
    require(sweep(0.7, 0.9, 0.1).first == "Sweep stops at 5" && sweep(0.7, 0.9, 0.1).second == "95 % there after 300 ms", "and that it stops at the end of the table");
    for (const auto language : {locale::Language::english, locale::Language::spanish}) {
        locale::setLanguage(language);
        const auto fits = [](const juce::String& text, float height, bool bold, float room) {
            const float width = juce::GlyphArrangement::getStringWidth(station::lettering(height, bold, 0.03f), text);
            if (width > room) std::cerr << text << ": " << width << " of " << room << '\n';
            return width <= room;
        };
        require(fits(beam::say(locale::Id::beamDrag), beam::detailSize, false, beam::wordRoom) && fits(beam::say(locale::Id::beamFrame).toUpperCase(), 16.0f, false, 68.0f)
                    && fits(beam::say(locale::Id::beamDrawing, "8").toUpperCase(), 17.0f, true, 160.0f), "so do the picture's other words");
        for (const int table : {0, one, eight})
            for (int i = 0; i <= 100; ++i) {
                for (const auto& words : {heard(table, i / 100.0), beam::sweepWords(scan(table, 0.01 * i, 1.0, 3.333)), beam::sweepWords(scan(table, 0.01 * i, -0.123, 3.333))})
                    require(fits(words.first.toUpperCase(), beam::titleSize, true, beam::wordRoom) && fits(words.second, beam::detailSize, false, beam::wordRoom), "the words fit their screens in both languages");
                require(fits(beam::tableWords(beam::tableOf(scan(table, 0))), beam::detailSize, false, beam::tableWordRoom), "and beside the harmonics' heading");
            }
    }
    locale::setLanguage(locale::Language::english);
}

static juce::MouseEvent mouse(juce::Component& c, juce::Point<float> at, juce::Point<float> from, bool dragged, int clicks = 1) {
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, clicks, dragged);
}

static juce::Image shotOf(juce::Component& window) { return window.createComponentSnapshot(window.getLocalBounds(), true, 1.0f); }

static void windowChecks() {
    namespace ui = alien::ui;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const auto preset = factory(firstOf(Waveform::wavetable));
    ui::stationFaces = false;
    alien::SynthPatchEditor standard(preset, {}, {}, {});
    require(standard.desk() == nullptr && standard.getWidth() == 460, "the standard window opens unless Field Station is on");
    const auto before = controlsOf(standard);
    require(before.size() == 48, "the standard window has 48 controls");

    ui::stationFaces = true;
    Patch heard{}; bool retriggered = false; alien::user_synth::Preset saved;
    {
        alien::SynthPatchEditor editor(preset, [&](Patch patch, bool retrigger) { heard = patch; retriggered = retrigger; },
                                       [&](alien::user_synth::Preset p) { saved = std::move(p); return true; }, {});
        require(editor.desk() != nullptr, "a wavetable opens as Tractor Beam when Field Station is on");
        auto controls = controlsOf(editor);
        // The Sound and Voice pages have every control of the standard window between them.
        {
            alien::SynthPatchEditor other(preset, {}, {}, {});
            auto all = controlsOf(other);
            require(other.desk()->pageShown() == 0, "the window opens on the wavetable's own page");
            other.desk()->turnTo(1);
            require(other.desk()->pageShown() == 1, "and has the page all sounds share behind it");
            layoutChecks(other);
            for (const auto& [name, control] : controlsOf(other)) all[name] = control;
            require(all.erase("Wavetable cow") == 1 && all.erase("Sound") == 1 && all.erase("Voice") == 1 && all.size() == before.size(),
                    "no control of the standard window is left out, and only the cow and the page switch are new");
            for (const auto& [name, control] : before) {
                require(all.count(name) == 1, "each keeps its name");
                if (auto* slider = dynamic_cast<juce::Slider*>(control)) {
                    auto* mine = dynamic_cast<juce::Slider*>(all.at(name));
                    require(mine != nullptr && mine->getMinimum() == slider->getMinimum() && mine->getMaximum() == slider->getMaximum() && mine->getInterval() == slider->getInterval()
                                && mine->getSkewFactor() == slider->getSkewFactor() && mine->getValue() == slider->getValue() && mine->getTooltip() == slider->getTooltip(), "and its range, step, curve, value and tooltip");
                } else if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(control)) {
                    require(dynamic_cast<juce::SettableTooltipClient*>(all.at(name))->getTooltip() == client->getTooltip(), "buttons and lists keep their tooltips");
                }
            }
            other.desk()->turnTo(0);
            other.setSize(1360, 860);
            dynamic_cast<juce::Slider&>(*all.at("Wavetable sweep")).setValue(0.0, juce::sendNotificationSync);   // so that one knob is unlit
            const auto sound = shotOf(other);
            other.desk()->turnTo(1);
            other.desk()->turnTo(0);
            const auto again = shotOf(other);
            bool same = station::KnobLook::lampOf(dynamic_cast<juce::Slider&>(*all.at("Sweep time (s)"))) == ui::colours::textFaint;
            for (int y = 0; y < sound.getHeight() && same; ++y) for (int x = 0; x < sound.getWidth() && same; ++x) same = sound.getPixelAt(x, y) == again.getPixelAt(x, y);
            require(same, "turning to Voice and back gives the same picture, with the same knob unlit");
        }
        for (const char* name : {"Wavetable position", "Wavetable sweep", "Sweep time (s)", "Cutoff (Hz)", "Filter resonance", "Attack (s)", "Release (s)", "Wavetable cow", "Import WAV...", "Built-in",
                                 "Add frame", "Remove", "Wavetable frame", "Wavetable harmonics", "Preset name", "Audition C4", "Save preset", "Sound", "Voice"})
            require(controls.count(name) == 1, "the page has its own controls");
        require(controls.size() == 19, "and no others");

        // Layout: the same rules as the other page's.
        layoutChecks(editor);
        for (const float scale : {1.0f, desk::DeskBoard::smallestScale}) {
            const auto size = desk::DeskBoard::sizeFor(scale);
            editor.setSize(size.x, size.y);
            for (const char* name : {"Import WAV...", "Built-in", "Add frame", "Remove"}) {
                auto& button = dynamic_cast<juce::TextButton&>(*controls.at(name));
                const float width = juce::GlyphArrangement::getStringWidth(station::lettering(static_cast<float>(button.getHeight()) * 0.34f, true, 0.04f), button.getButtonText());
                if (width > static_cast<float>(button.getWidth()) - 6.0f) std::cerr << name << ": " << width << " of " << button.getWidth() << '\n';
                require(width <= static_cast<float>(button.getWidth()) - 6.0f, "a button's words fit on it");
            }
        }
        editor.setSize(1360, 860);

        const auto knob = [&](const char* name) -> juce::Slider& { return dynamic_cast<juce::Slider&>(*controls.at(name)); };
        const auto press = [&](const char* name) { clickButton(dynamic_cast<juce::Button&>(*controls.at(name))); };
        const auto ring = [&](const char* name) { return station::KnobLook::lampOf(knob(name)); };
        const auto shot = [&] { return shotOf(editor); };
        const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
            const auto r = part.toNearestInt();
            for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
            return false;
        };
        shot();
        const int stills = editor.desk()->stillsDrawn();
        const auto grey = ui::colours::textFaint;

        // The knobs reach the sound, and restart the note where the standard window does.
        for (const char* key : {"wtPosition", "wtSweep", "wtTime", "cutoff", "resonance", "attack", "release"}) {
            const auto& control = *alien::user_synth::controlFor(key);
            const double value = control.min + 0.25 * (control.max - control.min);
            knob(control.label).setValue(value, juce::sendNotificationSync);
            require(std::abs(heard.*control.field - value) <= control.step && retriggered == control.retrigger, "a knob auditions its own setting");
        }
        const auto typed = [&](const char* name, const char* text, double wanted) { return std::abs(knob(name).getValueFromText(text) - wanted) < 1.0e-9; };
        knob("Sweep time (s)").setValue(0.4, juce::dontSendNotification);
        require(knob("Wavetable position").getTextFromValue(0.57) == "57 %" && knob("Wavetable sweep").getTextFromValue(0.4) == "+40 %" && knob("Sweep time (s)").getTextFromValue(0.5) == "500 ms", "values have their units");
        require(typed("Wavetable position", "57 %", 0.57) && typed("Wavetable position", "57", 0.57) && typed("Wavetable sweep", "-40", -0.4) && typed("Sweep time (s)", "500 ms", 0.5) && typed("Sweep time (s)", "0.5", 0.5), "and can be typed with or without them");

        // The cow is the Position knob in another place.
        auto& position = knob("Wavetable position");
        auto& cow = *controls.at("Wavetable cow");
        position.setValue(0.5, juce::sendNotificationSync);
        const auto held = [&](double at) { return beam::cowAt(at) - cow.getPosition().toFloat(); };   // the window is at full size, so one unit is one pixel
        require(cow.hitTest(juce::roundToInt(held(0.5).x), juce::roundToInt(held(0.5).y)) && !cow.hitTest(juce::roundToInt(held(0.0).x), juce::roundToInt(held(0.0).y)), "the cow is where the position is, and only it can be held");
        const auto drag = [&](double from, float up) {
            const auto start = held(from), end = start.translated(3.0f, -up);
            cow.mouseDown(mouse(cow, start, start, false));
            cow.mouseDrag(mouse(cow, end, start, true));
            cow.mouseUp(mouse(cow, end, start, true));
        };
        retriggered = true;
        drag(0.5, beam::travel * 0.25f);
        require(std::abs(position.getValue() - 0.75) < 0.0011 && heard.wtPosition == position.getValue() && !retriggered, "dragging the cow up moves Position and auditions it without a new note");
        require(cow.hitTest(juce::roundToInt(held(0.75).x), juce::roundToInt(held(0.75).y)), "and the cow goes along");
        drag(0.75, 900.0f);
        require(position.getValue() == 1.0 && heard.wtPosition == 1.0, "it stops at the last frame");
        drag(1.0, -900.0f);
        require(position.getValue() == 0.0, "and at the first");
        cow.mouseDoubleClick(mouse(cow, held(0.0), held(0.0), false, 2));
        require(position.getValue() == 0.0, "a double-click does nothing, as on the knob");
        position.setDoubleClickReturnValue(true, 0.4);
        cow.mouseDoubleClick(mouse(cow, held(0.0), held(0.0), false, 2));
        require(position.getValue() == 0.4 && heard.wtPosition == 0.4, "and does what the knob's does once that is set");
        position.setDoubleClickReturnValue(false, 0.0);

        // What the picture follows.
        auto last = shot();
        const auto redrawn = [&](juce::Rectangle<float> part) { auto next = shot(); const bool changed = differs(last, next, part); last = std::move(next); return changed; };
        position.setValue(0.65, juce::sendNotificationSync);
        require(redrawn(beam::scene), "the scene follows Position");
        knob("Wavetable sweep").setValue(-0.3, juce::sendNotificationSync);
        require(redrawn(beam::scene) && ring("Sweep time (s)") != grey, "and Sweep");
        knob("Sweep time (s)").setValue(0.9, juce::sendNotificationSync);
        require(redrawn(beam::scene), "and Sweep time");
        knob("Cutoff (Hz)").setValue(500.0, juce::sendNotificationSync);
        require(!redrawn(beam::scene), "but not the filter, which it does not show");
        knob("Wavetable sweep").setValue(0.0, juce::sendNotificationSync);
        require(ring("Sweep time (s)") == grey && knob("Sweep time (s)").isEnabled() && ring("Wavetable sweep") != grey, "without a sweep its time is unlit but still works");
        position.setValue(1.0, juce::sendNotificationSync); knob("Wavetable sweep").setValue(0.5, juce::sendNotificationSync);
        require(ring("Wavetable sweep") == grey, "a sweep past the end is unlit");
        knob("Wavetable sweep").setValue(-0.5, juce::sendNotificationSync);
        require(ring("Wavetable sweep") != grey && editor.desk()->stillsDrawn() == stills, "and back it is lit; the metal is not drawn again for a setting");

        // The table's own tools.
        auto& bars = editor.harmonicBars();
        auto& frame = knob("Wavetable frame");
        const auto asleep = [&](const char* name) { return static_cast<bool>(controls.at(name)->getProperties()["asleep"]); };
        require(asleep("Wavetable harmonics") && asleep("Wavetable frame") && heard.wtUser == 0, "while the built-in table plays, the drawing is unlit: it is not what is heard");
        last = shot();
        bars.set(2, 0.8f); bars.onEdited();
        require(heard.wtUser != 0 && retriggered && beam::tableOf(heard).frames == 1 && !asleep("Wavetable harmonics"), "drawing starts a table of your own");
        require(redrawn(beam::scene) && ring("Wavetable position") == grey && asleep("Wavetable cow") && ring("Wavetable sweep") == grey, "with one frame the position changes nothing, and is unlit");
        press("Add frame");
        require(beam::tableOf(heard).frames == 2 && ring("Wavetable position") == grey && frame.getValue() == 2.0, "nor with a second one that is still a copy");
        bars.set(5, 1.0f); bars.onEdited();
        require(ring("Wavetable position") != grey && !asleep("Wavetable cow"), "but once the two differ it does");
        last = shot();
        frame.setValue(1.0, juce::sendNotificationSync);
        const int playing = heard.wtUser;
        require(redrawn(beam::scene) && heard.wtUser == playing && bars.levels[5] == 0.0f, "choosing the frame to draw moves its mark and changes nothing you hear");
        while (editor.wavetableFrames() < wt::userMaxFrames) { press("Add frame"); bars.set(editor.wavetableFrames() + 3, 0.9f); bars.onEdited(); }
        require(beam::tableOf(heard).frames == 8, "a table has up to 8 frames");
        press("Add frame");
        require(editor.desk()->part<juce::Label>("status").getText() == "A wavetable has at most 8 frames.", "and the window says when it is full");
        press("Remove");
        require(beam::tableOf(heard).frames == 7, "Remove takes one away");
        press("Built-in");
        require(heard.wtUser == 0 && asleep("Wavetable harmonics"), "Built-in goes back");
        bars.set(1, 0.5f); bars.onEdited();
        dynamic_cast<juce::TextEditor&>(*controls.at("Preset name")).setText("Skinned table", false);
        press("Save preset");
        require(saved.name == "Skinned table" && saved.patch.wtUser == heard.wtUser && saved.patch.wtUser != 0 && saved.patch.wtSweep == -0.5, "Save keeps the table and the settings");

        // Themes, also while the window is open.
        const std::vector<std::pair<const char*, ui::Palette>> themes{{"graphite", ui::graphitePalette()}, {"midnight", ui::midnightPalette()}, {"nebula", ui::nebulaPalette()},
            {"roswell", ui::roswellPalette()}, {"oled", ui::deepSpaceOledPalette()}, {"analog", ui::analog1984Palette()}, {"outrun", ui::outrunSynthwavePalette()},
            {"frost", ui::frostStudioPalette()}, {"light", ui::lightPalette()}};
        const auto wear = [&](const ui::Palette& palette) { ui::applyPalette(palette); look.applyCurrentColours(); editor.sendLookAndFeelChange(); };
        press("Built-in");
        for (const auto& [name, palette] : themes) {
            wear(palette);
            require(ring("Wavetable position") == beam::heardLamp() && ring("Wavetable sweep") == beam::sweepLamp(), "the knobs take the theme's colours");
            for (const auto lamp : {beam::heardLamp(), beam::sweepLamp(), beam::drawLamp()}) require(ui::contrastRatio(lamp, station::plate()) >= 4.4, "which stand out from the metal");
        }
        if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures of every theme, for a person to look at
            juce::File(directory).createDirectory();
            const auto keep = [&](const juce::String& name) {
                juce::FileOutputStream out(juce::File(directory).getChildFile("tractorbeam-" + name + ".png"));
                out.setPosition(0); out.truncate();
                juce::PNGImageFormat().writeImageToStream(shot(), out);
            };
            const auto choose = [&](std::initializer_list<std::pair<const char*, double>> values) { for (const auto& [name, value] : values) knob(name).setValue(value, juce::sendNotificationSync); };
            choose({{"Wavetable position", 0.42}, {"Wavetable sweep", 0.4}, {"Sweep time (s)", 0.5}, {"Cutoff (Hz)", 3200}, {"Filter resonance", 0.3}, {"Attack (s)", 0.02}, {"Release (s)", 0.9}});
            for (const auto& [name, palette] : themes) {
                wear(palette); keep(name);
                editor.desk()->turnTo(1); keep("voice-" + juce::String(name));
                editor.desk()->turnTo(0);
            }
            wear(ui::graphitePalette());
            const auto small = desk::DeskBoard::sizeFor(desk::DeskBoard::smallestScale);
            editor.setSize(small.x, small.y); keep("small");
            editor.desk()->turnTo(1); keep("small-voice"); editor.desk()->turnTo(0);
            wear(ui::frostStudioPalette()); keep("small-frost");
            wear(ui::graphitePalette()); editor.setSize(1360, 860);
            choose({{"Wavetable position", 1.0}, {"Wavetable sweep", -1.0}}); keep("top");
            choose({{"Wavetable position", 0.0}, {"Wavetable sweep", 0.0}}); keep("bottom");
            for (int h = 0; h < 12; ++h) bars.set(h, 1.0f / static_cast<float>(h + 1));
            bars.onEdited(); choose({{"Wavetable position", 0.6}}); keep("own-1");
            for (int f = 1; f < 8; ++f) { press("Add frame"); bars.set(0, 1.0f - 0.1f * static_cast<float>(f)); bars.set(f * 3, 0.9f); bars.onEdited(); }
            frame.setValue(3.0, juce::sendNotificationSync);
            choose({{"Wavetable sweep", -0.3}}); keep("own-8");
            wear(ui::lightPalette()); keep("own-8-light");
            alien::locale::setLanguage(alien::locale::Language::spanish); wear(ui::graphitePalette()); choose({{"Wavetable position", 0.61}}); keep("own-8-spanish");
            alien::locale::setLanguage(alien::locale::Language::english);
        }
        wear(ui::graphitePalette());
    }
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void checks() {
    soundChecks();
    wordChecks();
    windowChecks();
    std::cout << "PASS: Tractor Beam draws the waves the synth plays and keeps every control of the standard window\n";
}
} // namespace beamskin
