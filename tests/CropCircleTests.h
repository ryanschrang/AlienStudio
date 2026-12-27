#pragma once
// Crop Circle, the synth editor's page for operator FM (CropCircleSkin.h). Its picture is compared with sound the synth makes.
#include "SynthSkinTests.h"

namespace synthskin {
namespace crop = alien::cropcircle;
namespace fm = alien::fm;

// Every operator of a routing at work, each with another ratio.
static Patch operatorsAt(int algorithm, double level = 0.6) {
    Patch p = steady();
    p.waveform = Waveform::operators;
    p.fmAlgorithm = algorithm;
    const std::array<double, 6> ratios{1.0, 2.0, 3.0, 1.5, 2.5, 0.5};
    for (std::size_t k = 0; k < 6; ++k) p.fmOps[k] = {ratios[k], 0.0, level, 0.0, 0.0, 1.0, 10.0};
    return p;
}
static bool sounds(const Patch& a, const Patch& b) {   // different
    const auto one = play(a, 1500), two = play(b, 1500);
    for (std::size_t i = 0; i < one.size(); ++i) if (std::abs(one[i] - two[i]) > 1.0e-6) return true;
    return false;
}

static void cropSoundChecks() {
    for (int a = 0; a < fm::algorithmCount; ++a) {
        const auto& routing = crop::routingOf(a);
        for (int k = 0; k < routing.operators; ++k) {
            int targets = 0;
            for (int t = 0; t < routing.operators; ++t) if (crop::bends(routing, k, t)) ++targets;
            require(crop::heard(routing, k) == (targets == 0), "an operator is either heard or bends another, so its one colour says it all");
        }
        // Leave one heard operator its level at a time. What the field shows as reaching the sound is what can be heard there.
        for (int only = 0; only < routing.operators; ++only) {
            if (!crop::heard(routing, only)) continue;
            auto p = operatorsAt(a);
            for (int k = 0; k < routing.operators; ++k) if (k != only && crop::heard(routing, k)) p.fmOps[static_cast<std::size_t>(k)].level = 0.0;
            require(crop::heardNow(p) == 1, "an operator turned down to nothing is not counted as heard");
            for (int k = 0; k < fm::operators; ++k) {
                const auto i = static_cast<std::size_t>(k);
                auto ratio = p, level = p;
                ratio.fmOps[i].ratio = 4.25;
                level.fmOps[i].level = 0.85;
                require(sounds(p, ratio) == crop::reaches(p, k), "an operator is lit when it reaches the sound, in every routing, and only then");
                require(sounds(p, level) == crop::reaches(p, k, false), "and its Level when it would");
            }
            auto fed = p;
            fed.fmFeedback = 0.7;
            require(sounds(p, fed) == crop::reaches(p, routing.operators - 1), "Feedback belongs to the highest operator of the routing");
        }
    }
    // A chain is broken by any operator in it without a level.
    auto broken = operatorsAt(8);
    broken.fmOps[2].level = 0.0;
    for (int k = 0; k < 6; ++k) require(crop::reaches(broken, k) == (k < 2) && crop::reaches(broken, k, false) == (k < 3), "an operator behind a silent one does nothing");

    // Size. A heard operator: its loudness. A bending one: how far it bends, compared with the two-operator FM sound, whose index is that angle.
    auto one = operatorsAt(7, 0.0);
    const auto peak = [&](double level) {
        one.fmOps[0].level = level;
        double top = 0;
        for (const double v : play(one, 4800)) top = std::max(top, std::abs(v));
        return top;
    };
    const double full = peak(1.0);
    for (const double level : {0.1, 0.35, 0.8}) require(std::abs(peak(level) / full - crop::strength(crop::routingOf(7), 0, level)) < 0.002, "a heard operator is as loud as its size says");
    for (const double level : {0.2, 0.5, 1.0}) {
        auto pair = operatorsAt(0, 0.0);
        pair.fmOps[0].level = 1.0; pair.fmOps[1].level = level;
        auto known = steady();
        known.waveform = Waveform::fm; known.fmRatio = pair.fmOps[1].ratio; known.fmDecay = 10.0;
        known.fmIndex = fm::depth * crop::strength(crop::routingOf(0), 1, level);
        const auto a = play(pair, 480), b = play(known, 480);
        double apart = 0, top = 0;
        for (std::size_t i = 0; i < a.size(); ++i) { apart = std::max(apart, std::abs(a[i] - b[i])); top = std::max(top, std::abs(a[i])); }
        require(top > 0.0 && apart < 0.03 * top, "a bending operator bends as far as its size says");
    }
    for (const double s : {0.0, 0.04, 0.5, 1.0}) {
        const double area = crop::radiusFor(s) * crop::radiusFor(s) - crop::smallest * crop::smallest;
        require(std::abs(area / (crop::largest * crop::largest - crop::smallest * crop::smallest) - s) < 1.0e-4, "a circle's area grows in step with it");
    }

    // Rings and the figure under them.
    for (const auto& [ratio, rings] : std::initializer_list<std::pair<double, int>>{{0.25, 0}, {0.49, 0}, {0.5, 1}, {1.0, 2}, {1.99, 2}, {2.0, 3}, {3.5, 3}, {4.0, 4}, {14.0, 5}, {16.0, 6}, {31.99, 6}, {32.0, 7}})
        require(crop::ringsFor(ratio) == rings, "one ring for each doubling of the ratio above 0.25");
    for (int n = 1; n <= 7; ++n)
        for (int i = 0; i < n; ++i) require(crop::ringAt(i, n, crop::smallest) - (i == 0 ? crop::hub : crop::ringAt(i - 1, n, crop::smallest)) > 2.4f, "which can still be told apart in the smallest circle");
    require(crop::ratioText(1.41) == alien::ui::utf8("\xc3\x97") + "1.41" && crop::ratioText(14.0) == alien::ui::utf8("\xc3\x97") + "14.00", "the figure is the exact ratio");
    require(crop::targetsOf(crop::routingOf(10), 5) == "5" && crop::targetsOf(crop::routingOf(12), 5) == "1 to 5" && crop::targetsOf(crop::routingOf(5), 3) == "1 to 3", "and says what an operator bends");

    // The loop.
    require(crop::loopRadius(0.0) == 0.0f && crop::loopRadius(0.1) > 12.0f && crop::loopRadius(1.0) > crop::loopRadius(0.5), "the loop grows with Feedback and is gone without");

    // The envelope drawing: the operator's own level through a note.
    for (const auto& [at, d, s, r] : std::initializer_list<std::array<double, 4>>{{0.05, 0.1, 0.4, 0.2}, {0.0, 0.05, 1.0, 0.1}, {0.02, 0.08, 0.0, 0.1}}) {
        auto plain = operatorsAt(7, 0.0);
        plain.release = 10.0;
        plain.fmOps[0].level = 1.0;
        auto shaped = plain;
        shaped.fmOps[0].attack = at; shaped.fmOps[0].decay = d; shaped.fmOps[0].sustain = s; shaped.fmOps[0].release = r;
        const ship::Envelope line{at, d, s, r};
        const int length = static_cast<int>(line.span() * rate), held = static_cast<int>(line.noteOff() * rate);
        require(levelFollows(play(shaped, length, held), play(plain, length, held), [&](double i) {
            const double t = (i + 1.0) / rate, off = line.noteOff();
            return line.level(t) / (t < off ? 1.0 : 1.0 - (t - off) / 10.0);   // the plain one fades over ten seconds
        }, 0.01), "the envelope drawing shows the level the operator has");
    }

    // Units of the operator's own controls.
    using desk::Unit;
    const auto& table = alien::user_synth::operatorControls;
    require(desk::unitOf(table[0]) == Unit::ratio && desk::unitOf(table[1]) == Unit::cents && desk::unitOf(table[2]) == Unit::percent && desk::unitOf(table[3]) == Unit::seconds, "each has its unit");
    const auto times = alien::ui::utf8("\xc3\x97");
    require(desk::valueText(Unit::ratio, 1.41) == times + "1.41" && desk::valueText(Unit::ratio, 14.0) == times + "14.00", "a ratio reads as a multiple");
    for (const auto& text : {juce::String("1.41"), juce::String("x1.41"), times + "1.41", times + " 1,41"}) require(std::abs(desk::typedValue(Unit::ratio, text, 3.0, 0.25) - 1.41) < 1.0e-9, "and can be typed with or without the sign");
}

// Every routing drawn at its largest: nothing on top of anything else, nothing cut off.
static void cropLayoutChecks() {
    namespace locale = alien::locale;
    const auto disc = [](juce::Point<float> at, float r) { return juce::Rectangle<float>(2.0f * r, 2.0f * r).withCentre(at); };
    const auto inside = crop::glass().reduced(2.0f);
    for (const auto language : {locale::Language::english, locale::Language::spanish}) {
        locale::setLanguage(language);
        for (int a = 0; a < fm::algorithmCount; ++a) {
            const auto& routing = crop::routingOf(a);
            const auto& places = crop::placesFor(a);
            const int count = routing.operators, top = count - 1;
            const auto tag = [&](int k) { return crop::tagFor(places[static_cast<std::size_t>(k)], crop::largest, crop::ratioText(32.0) + " " + crop::Page::roleText(routing, k)); };
            const auto loopAt = crop::loopCentre(places[static_cast<std::size_t>(top)], crop::largest, 1.0);
            const float loop = crop::loopRadius(1.0);
            require(inside.contains(disc(loopAt, loop)), "the loop is whole");
            for (int k = 0; k < count; ++k) {
                const auto at = places[static_cast<std::size_t>(k)];
                require(inside.contains(disc(at, crop::largest)) && inside.contains(tag(k)), "a circle and its label are whole");
                for (int other = 0; other < count; ++other) {
                    if (other == k) continue;
                    const auto there = places[static_cast<std::size_t>(other)];
                    require(at.getDistanceFrom(there) > 2.0f * crop::largest + 18.0f && !tag(k).intersects(disc(there, crop::largest)) && !tag(k).intersects(tag(other)), "circles and labels keep apart");
                    if (k == top) require(loopAt.getDistanceFrom(there) > loop + crop::largest + 4.0f && !tag(other).intersects(disc(loopAt, loop)), "also from the loop");
                }
                for (int target = 0; target < count; ++target) {
                    if (!crop::bends(routing, k, target)) continue;
                    const auto line = crop::linkBetween(at, crop::largest, places[static_cast<std::size_t>(target)], crop::largest);
                    require(line.getLength() > 60.0f, "its stalks can be seen");
                    for (int other = 0; other < count; ++other) {
                        juce::Point<float> nearest;
                        if (other != k && other != target) require(line.getDistanceFromPoint(places[static_cast<std::size_t>(other)], nearest) > crop::largest + 14.0f, "and pass no other operator");
                    }
                    juce::Point<float> nearest;
                    require(line.getDistanceFromPoint(loopAt, nearest) > loop + 12.0f, "nor the loop");
                }
            }
        }
        const auto width = [](const juce::String& text, float size) { return juce::GlyphArrangement::getStringWidth(station::lettering(size, false, 0.02f), text); };
        for (int a = 0; a < fm::algorithmCount; ++a) {
            const auto& routing = crop::routingOf(a);
            for (int k = 0; k < routing.operators; ++k) require(width(crop::Page::levelText(routing, k), crop::Page::keySize) <= crop::Page::roleLine.getWidth(), "the line about Level fits");
        }
        // A panel's heading (17 high, 16 in from its left) stops before the list on the same line.
        const crop::Page page;
        const auto besideList = [&](const char* title, juce::Rectangle<float> panel, const char* key) {
            const auto& parts = page.parts();
            const auto list = std::find_if(parts.begin(), parts.end(), [&](const auto& part) { return part.key == key; });
            require(list != parts.end(), "the list is on the page");
            const float end = panel.getX() + 16.0f + juce::GlyphArrangement::getStringWidth(station::lettering(17.0f, false, 0.1f), juce::String(title).toUpperCase());
            require(end + 4.0f <= list->area.getX() && std::abs(list->area.getCentreY() - (panel.getY() + 24.0f)) < 0.5f, "a heading and its list stand side by side");
        };
        besideList("Routing", crop::Page::routingPanel, "fmAlgorithm");
        besideList("Operator", crop::Page::operatorPanel, "operator");
        require(width(crop::Page::countText(6, 5), 15.0f) <= crop::Page::soundScreen.getWidth() - 32.0f, "the count of operators fits");
        const float room = crop::Page::keyPlate.getWidth() - 50.0f;
        require(width(locale::tr(locale::Id::fmKeyRings), crop::Page::keySize) <= room && width(locale::tr(locale::Id::fmKeyHeard), crop::Page::keySize) + 50.0f + width(locale::tr(locale::Id::fmKeyBends), crop::Page::keySize) <= room,
                "and so does what the picture means");
    }
    locale::setLanguage(locale::Language::english);
}

static void cropWindowChecks() {
    namespace ui = alien::ui;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const auto pages = [](alien::SynthPatchEditor& editor) { auto all = controlsOf(editor); editor.desk()->turnTo(1); for (const auto& one : controlsOf(editor)) all.insert(one); editor.desk()->turnTo(0); return all; };
    // Every control of the standard window is on one of the two pages, or both, and works the same.
    for (int index = 0; index < alien::presetCount; ++index) {
        if (alien::presets[static_cast<std::size_t>(index)].waveform != Waveform::operators) continue;
        ui::stationFaces = false;
        alien::SynthPatchEditor standard(factory(index), {}, {}, {});
        ui::stationFaces = true;
        alien::SynthPatchEditor skinned(factory(index), {}, {}, {});
        require(standard.desk() == nullptr && skinned.desk() != nullptr && skinned.desk()->pageShown() == 0, "operator FM opens as Crop Circle when Field Station is on");
        const auto before = controlsOf(standard);
        auto after = pages(skinned);
        require(before.size() == 49 && after.size() == before.size() + 2, "the two pages have every control of the standard window, and the switch");
        for (const auto& [name, control] : before) {
            require(after.count(name) == 1, "under the same name");
            if (auto* slider = dynamic_cast<juce::Slider*>(control)) {
                auto& other = dynamic_cast<juce::Slider&>(*after[name]);
                require(other.getMinimum() == slider->getMinimum() && other.getMaximum() == slider->getMaximum() && other.getInterval() == slider->getInterval() && other.getSkewFactor() == slider->getSkewFactor()
                            && other.getValue() == slider->getValue() && other.getTooltip() == slider->getTooltip(), "a knob keeps its range, step, curve, value and tooltip");
                for (const double end : {other.getMinimum(), other.getMaximum()}) require(std::abs(other.getValueFromText(other.getTextFromValue(end)) - end) < 1.0e-6, "and both ends can be typed");
            } else if (auto* box = dynamic_cast<juce::ComboBox*>(control)) {
                auto& other = dynamic_cast<juce::ComboBox&>(*after[name]);
                require(other.getNumItems() == box->getNumItems() && other.getSelectedId() == box->getSelectedId() && other.getTooltip() == box->getTooltip(), "a list keeps its choices");
            }
        }
    }

    Patch heard{}; bool retriggered = false; int auditions = 0; alien::user_synth::Preset saved;
    {
        alien::SynthPatchEditor editor(factory(firstOf(Waveform::operators)), [&](Patch patch, bool retrigger) { heard = patch; retriggered = retrigger; ++auditions; },
                                       [&](alien::user_synth::Preset p) { saved = std::move(p); return true; }, {});
        layoutChecks(editor);
        editor.desk()->turnTo(1);
        layoutChecks(editor);
        editor.desk()->turnTo(0);
        auto controls = controlsOf(editor);
        const auto knob = [&](const char* name) -> juce::Slider& { return dynamic_cast<juce::Slider&>(*controls.at(name)); };
        const auto list = [&](const char* name) -> juce::ComboBox& { return dynamic_cast<juce::ComboBox&>(*controls.at(name)); };
        const auto ring = [&](const char* name) { return station::KnobLook::lampOf(knob(name)); };
        const auto shot = [&] { return editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f); };
        const auto differs = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
            const auto r = part.toNearestInt();
            for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
            return false;
        };
        const auto around = [](int algorithm, int k) { return juce::Rectangle<float>(100.0f, 100.0f).withCentre(crop::placesFor(algorithm)[static_cast<std::size_t>(k)]); };
        const auto click = [&](juce::Point<float> at) {
            editor.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                              &editor, &editor, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false));
        };
        const auto asleep = ui::colours::textFaint;
        shot();
        const int stills = editor.desk()->stillsDrawn();

        // Choosing an operator, with the list and on the field.
        require(heard.fmOps == Patch{}.fmOps && auditions == 0 && list("Routing").getSelectedId() == 11, "the first FM sound is the pictured routing");
        const auto first = shot();
        click(crop::placesFor(10)[3]);
        require(list("FM operator").getSelectedId() == 4 && knob("Operator ratio").getValue() == 14.0 && auditions == 0, "a click on a circle chooses its operator, without a sound");
        require(differs(first, shot(), around(10, 3)) && differs(first, shot(), around(10, 0)) && !differs(first, shot(), around(10, 4)), "which is then the lit one");
        require(ring("Operator ratio") == crop::bendLamp(), "and the knobs take the colour of what it does");
        list("FM operator").setSelectedId(3, juce::sendNotificationSync);
        require(ring("Operator ratio") == crop::heardLamp() && knob("Operator detune (cents)").getValue() == 4.0, "the list does the same");
        click({330.0f, 420.0f});
        require(list("FM operator").getSelectedId() == 3, "a click between the circles does nothing");
        for (const float scale : {1.0f, desk::DeskBoard::smallestScale}) {
            const auto size = desk::DeskBoard::sizeFor(scale);
            editor.setSize(size.x, size.y);
            for (int k = 5; k >= 0; --k) { click(crop::placesFor(10)[static_cast<std::size_t>(k)] * scale); require(list("FM operator").getSelectedId() == k + 1, "at every size of the window"); }
        }
        editor.setSize(1360, 860);

        // Every knob of the operator reaches that operator, and starts the note again as in the standard window.
        list("FM operator").setSelectedId(2, juce::sendNotificationSync);
        const auto others = alien::presets[static_cast<std::size_t>(firstOf(Waveform::operators))].fmOps;
        for (const auto& control : alien::user_synth::operatorControls) {
            const double value = control.min + 0.25 * (control.max - control.min);
            knob(control.label).setValue(value, juce::sendNotificationSync);
            require(std::abs(heard.fmOps[1].*control.field - value) <= control.step && retriggered, "a knob changes the chosen operator");
        }
        for (std::size_t k = 0; k < 6; ++k) require(k == 1 || heard.fmOps[k] == others[k], "and no other");
        const auto quiet = shot();
        knob("Operator level").setValue(0.9, juce::sendNotificationSync);
        const auto louder = shot();
        require(differs(quiet, louder, around(10, 1).expanded(40.0f)) && !differs(quiet, louder, around(10, 3)), "a circle follows its operator's Level");
        knob("Operator attack (s)").setValue(0.0, juce::sendNotificationSync);
        require(differs(louder, shot(), crop::envelopeScreen), "and the drawing its envelope");
        const auto unfed = shot();
        knob("Feedback").setValue(0.9, juce::sendNotificationSync);
        require(heard.fmFeedback == 0.9 && retriggered && differs(unfed, shot(), juce::Rectangle<float>(40.0f, 40.0f).withCentre(crop::loopCentre(crop::placesFor(10)[5], 60.0f, 0.9))), "Feedback draws the loop of the highest operator");
        knob("Cutoff (Hz)").setValue(3000.0, juce::sendNotificationSync);
        require(heard.cutoff == 3000.0 && !retriggered, "Cutoff moves the sounding note, as before");

        // What does nothing is grey, and still works.
        list("FM operator").setSelectedId(1, juce::sendNotificationSync);
        knob("Operator level").setValue(0.0, juce::sendNotificationSync);
        require(ring("Operator ratio") == asleep && ring("Operator level") != asleep && knob("Operator ratio").isEnabled(), "a silent operator's knobs are grey, except its Level");
        list("FM operator").setSelectedId(2, juce::sendNotificationSync);
        require(ring("Operator ratio") == asleep && ring("Operator level") == asleep && ring("Feedback") != asleep, "and so is one that bends only that one");
        list("FM operator").setSelectedId(5, juce::sendNotificationSync);
        knob("Operator level").setValue(0.0, juce::sendNotificationSync);
        require(ring("Feedback") == asleep, "Feedback is grey when the highest operator does nothing");
        knob("Operator level").setValue(0.8, juce::sendNotificationSync);
        list("FM operator").setSelectedId(1, juce::sendNotificationSync);
        knob("Operator level").setValue(1.0, juce::sendNotificationSync);
        require(ring("Feedback") != asleep && ring("Operator ratio") == crop::heardLamp(), "and wakes with it");

        // A routing with four operators, and what becomes of a chosen operator it does not have.
        click(crop::placesFor(10)[5]);
        require(list("FM operator").getSelectedId() == 6, "operator 6 is chosen");
        list("Routing").setSelectedId(5, juce::sendNotificationSync);
        ui::stationFaces = false;
        alien::SynthPatchEditor standard(factory(firstOf(Waveform::operators)), {}, {}, {});
        ui::stationFaces = true;
        auto plain = controlsOf(standard);
        dynamic_cast<juce::ComboBox&>(*plain.at("FM operator")).setSelectedId(6, juce::sendNotificationSync);
        dynamic_cast<juce::ComboBox&>(*plain.at("Routing")).setSelectedId(5, juce::sendNotificationSync);
        require(heard.fmAlgorithm == 4 && list("FM operator").getNumItems() == 4 && list("FM operator").getSelectedId() == dynamic_cast<juce::ComboBox&>(*plain.at("FM operator")).getSelectedId(),
                "a routing without it chooses the one the standard window does");
        click(crop::placesFor(4)[2]);
        require(list("FM operator").getSelectedId() == 3, "and its circles are in their new places");
        require(editor.desk()->stillsDrawn() == stills, "the metal and the crop are not drawn again for a setting");

        // Both pages edit the same sound.
        clickButton(dynamic_cast<juce::Button&>(*controls.at("Voice")));
        auto voice = controlsOf(editor);
        dynamic_cast<juce::Slider&>(*voice.at("Attack (s)")).setValue(0.25, juce::sendNotificationSync);
        dynamic_cast<juce::Slider&>(*voice.at("Cutoff (Hz)")).setValue(5000.0, juce::sendNotificationSync);
        clickButton(dynamic_cast<juce::Button&>(*voice.at("Sound")));
        require(heard.attack == 0.25 && knob("Cutoff (Hz)").getValue() == 5000.0 && heard.fmOps[2] == others[2], "the pages share one sound");
        dynamic_cast<juce::TextEditor&>(*controls.at("Preset name")).setText("Field", false);
        clickButton(dynamic_cast<juce::Button&>(*controls.at("Save preset")));
        require(saved.name == "Field" && saved.patch.attack == 0.25 && saved.patch.cutoff == 5000.0 && saved.patch.fmAlgorithm == 4 && saved.patch.fmFeedback == 0.9 && saved.patch.fmOps == heard.fmOps, "and Save keeps both");

        const std::vector<std::pair<const char*, ui::Palette>> themes{{"graphite", ui::graphitePalette()}, {"midnight", ui::midnightPalette()}, {"nebula", ui::nebulaPalette()},
            {"roswell", ui::roswellPalette()}, {"oled", ui::deepSpaceOledPalette()}, {"analog", ui::analog1984Palette()}, {"outrun", ui::outrunSynthwavePalette()},
            {"frost", ui::frostStudioPalette()}, {"light", ui::lightPalette()}};
        const auto wear = [&](const ui::Palette& palette) { ui::applyPalette(palette); look.applyCurrentColours(); editor.sendLookAndFeelChange(); };
        for (const auto& [name, palette] : themes) {
            wear(palette);
            require(ring("Cutoff (Hz)") == crop::heardLamp() && ring("Feedback") == crop::bendLamp(), "the knobs take the theme's colours");
            for (const auto lamp : {crop::heardLamp(), crop::bendLamp()}) require(ui::contrastRatio(lamp, station::plate()) >= 4.4, "which stand out from the metal");
            const auto h = station::lit(ui::colours::accent), b = station::lit(ui::colours::warning);
            require(std::abs(h.getFloatRed() - b.getFloatRed()) + std::abs(h.getFloatGreen() - b.getFloatGreen()) + std::abs(h.getFloatBlue() - b.getFloatBlue()) > 0.35f, "heard and bending operators have different colours");
        }
        if (const char* directory = std::getenv("ALIEN_SNAPSHOT_DIR")) {   // pictures for a person to look at
            juce::File(directory).createDirectory();
            const auto keep = [&](alien::SynthPatchEditor& window, const juce::String& name) {
                juce::FileOutputStream out(juce::File(directory).getChildFile("crop-" + name + ".png"));
                out.setPosition(0); out.truncate();
                juce::PNGImageFormat().writeImageToStream(window.createComponentSnapshot(window.getLocalBounds(), true, 1.0f), out);
            };
            wear(ui::graphitePalette());
            alien::SynthPatchEditor fresh(factory(firstOf(Waveform::operators)), {}, {}, {});
            fresh.setSize(1360, 860);
            auto parts = controlsOf(fresh);
            const auto box = [&](const char* name) -> juce::ComboBox& { return dynamic_cast<juce::ComboBox&>(*parts.at(name)); };
            const auto turn = [&](const char* name, double value) { dynamic_cast<juce::Slider&>(*parts.at(name)).setValue(value, juce::sendNotificationSync); };
            box("FM operator").setSelectedId(3, juce::sendNotificationSync);
            for (const auto& [name, palette] : themes) { ui::applyPalette(palette); look.applyCurrentColours(); fresh.sendLookAndFeelChange(); keep(fresh, name); }
            ui::applyPalette(ui::graphitePalette()); look.applyCurrentColours(); fresh.sendLookAndFeelChange();
            fresh.desk()->turnTo(1); keep(fresh, "voice"); fresh.desk()->turnTo(0);
            for (int a = 0; a < fm::algorithmCount; ++a) { box("Routing").setSelectedId(a + 1, juce::sendNotificationSync); box("FM operator").setSelectedId(1 + a % 4, juce::sendNotificationSync); keep(fresh, "routing-" + juce::String(a).paddedLeft('0', 2)); }
            for (const bool high : {true, false}) {
                box("Routing").setSelectedId(high ? 13 : 9, juce::sendNotificationSync);
                for (int k = 6; k >= 1; --k) {
                    box("FM operator").setSelectedId(k, juce::sendNotificationSync);
                    for (const auto& control : alien::user_synth::operatorControls) turn(control.label, high ? control.max : control.min);
                }
                for (const char* name : {"Feedback", "Cutoff (Hz)", "Filter resonance"}) turn(name, high ? 1.0e9 : -1.0e9);
                keep(fresh, high ? "highest" : "lowest");
            }
            const auto small = desk::DeskBoard::sizeFor(desk::DeskBoard::smallestScale);
            for (const bool light : {false, true}) {
                ui::applyPalette(light ? ui::frostStudioPalette() : ui::graphitePalette()); look.applyCurrentColours();
                alien::SynthPatchEditor little(factory(firstOf(Waveform::operators) + 1), {}, {}, {});
                little.setSize(small.x, small.y);
                keep(little, light ? "small-frost" : "small");
                little.desk()->turnTo(1);
                keep(little, light ? "small-voice-frost" : "small-voice");
            }
            ui::applyPalette(ui::graphitePalette()); look.applyCurrentColours();
            alien::locale::setLanguage(alien::locale::Language::spanish);
            alien::SynthPatchEditor spanish(factory(firstOf(Waveform::operators)), {}, {}, {});
            spanish.setSize(1360, 860);
            keep(spanish, "spanish");
            alien::locale::setLanguage(alien::locale::Language::english);
        }
        wear(ui::graphitePalette());
    }
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

static void cropCircleChecks() {
    cropSoundChecks();
    cropLayoutChecks();
    cropWindowChecks();
    std::cout << "PASS: Crop Circle draws all 16 routings as the synth plays them and keeps every control of the standard window\n";
}
} // namespace synthskin
