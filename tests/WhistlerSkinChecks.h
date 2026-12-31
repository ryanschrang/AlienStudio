#pragma once
// Listening Post, Alien Whistler's Field Station face: the trace is the instrument's own pitch over time, the needle is
// the pitch that is sounding, and the window has the instrument's nine controls at every size, language and theme.
// StockDevicesTests only.
#include "StockEffectEditors.h"
#include "AppearancePrefs.h"
#include <cmath>

namespace whistler_skin_checks {

using alien::stock::listeningpost::Settings;

inline void set(alien::stock::Effect& device, const Settings& s) {
    namespace id = alien::stock::whistler;
    const auto to = [&device](const char* name, double plain) {
        auto* parameter = device.parameters.getParameter(name);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(plain)));
    };
    to(id::glide, s.glide); to(id::fall, s.fall); to(id::rate, s.rate); to(id::depth, s.depth); to(id::noise, s.noise);
    to(id::colour, s.colour); to(id::attack, s.attack); to(id::release, s.release); to(id::space, s.space);
}

// Plays the sample phrase on a real Whistler, a millisecond at a time, and compares it with what the face draws.
inline void phraseChecks(void (*require)(bool, const juce::String&)) {
    using namespace alien;
    namespace skin = stock::listeningpost;
    constexpr double rate = 48000.0;
    constexpr int size = 48;
    struct Case { const char* name; Settings s; };
    const Case cases[] = {
        {"a new Whistler", {}},
        {"Saucer Theme", {450, 0, 6, 0.8, 0.15, 0.2, 30, 250, 0.35}},
        {"Lost Transmission", {90, 7, 5, 0.2, 0.85, 0.45, 120, 250, 0.6}},
        {"the longest fall and slide, the deepest vibrato", {2000, 24, 12, 2, 1, 1, 2000, 5000, 1}},
        {"a fall with no Glide", {0, 3, 4, 0, 0, 0, 1, 5, 0}},
        {"a fall with a Glide shorter than a fall may be", {20, 12, 0.1, 1, 0, 0, 10, 100, 0}},
        {"no fall and no Glide", {0, 0, 9, 0.5, 0, 0, 5, 40, 0}},
        {"plain and slow", {300, 5, 5, 0, 0, 0, 400, 400, 0}},
    };
    for (const auto& c : cases) {
        const juce::String in = juce::String(" (") + c.name + ")";
        auto device = stock::createInstrument("whistler");
        auto& whistler = static_cast<stock::Whistler&>(*device);
        set(*device, c.s);
        const auto s = skin::settingsOf(*device);   // as the parameters hold them
        require(std::abs(s.glide - c.s.glide) < 0.5 && std::abs(s.fall - c.s.fall) < 0.01 && std::abs(s.depth - c.s.depth) < 0.01 && std::abs(s.attack - c.s.attack) < 0.5,
                "the face reads the settings from the instrument's parameters" + in);
        device->setRateAndBufferSizeDetails(rate, size);
        device->prepareToPlay(rate, size);
        require(!whistler.heard().sounding, "a Whistler that has played nothing is not sounding" + in);
        juce::AudioBuffer<float> buffer(2, size);
        const int blocks = juce::roundToInt(skin::phrase::length * 1000.0);
        double worstGlide = 0, worstVibrato = 0, peak = 0;
        for (int n = 0; n < blocks; ++n) {
            juce::MidiBuffer midi;
            if (n == juce::roundToInt(skin::phrase::start * 1000.0)) midi.addEvent(juce::MidiMessage::noteOn(1, skin::phrase::first, 0.8f), 0);
            if (n == juce::roundToInt(skin::phrase::slur * 1000.0)) midi.addEvent(juce::MidiMessage::noteOn(1, skin::phrase::second, 0.8f), 0);
            if (n == juce::roundToInt(skin::phrase::letGo * 1000.0)) {
                midi.addEvent(juce::MidiMessage::noteOff(1, skin::phrase::first), 0);
                midi.addEvent(juce::MidiMessage::noteOff(1, skin::phrase::second), 0);
            }
            device->processBlock(buffer, midi);
            const double t = (n + 1) * 0.001;   // the end of this block
            const auto heard = whistler.heard();
            const double level = skin::levelAt(s, t);
            if (level > 0.02) require(heard.sounding, "the instrument sounds where the trace is lit, at " + juce::String(t, 3) + " s" + in);
            if (t > skin::endOf(s) + 0.02) require(!heard.sounding, "and is silent once the trace has ended, at " + juce::String(t, 3) + " s" + in);
            if (t > skin::phrase::start && heard.sounding) {
                require(std::abs(heard.pitch - whistler.soundingPitch()) < 1e-3, "the pitch the window reads is the instrument's" + in);
                worstGlide = std::max(worstGlide, std::abs(heard.pitch - skin::glidePitch(s, t)));
                worstVibrato = std::max(worstVibrato, std::abs(heard.vibrato - skin::vibrato(s, t - 1.0 / rate)));   // the block's last sample
            }
            // How loud: the plain case has no static, colour or echo, so its peak is the envelope.
            peak = n % 10 == 0 ? buffer.getMagnitude(0, 0, size) : std::max(peak, static_cast<double>(buffer.getMagnitude(0, 0, size)));
            if (juce::String(c.name) == "plain and slow" && n % 10 == 9)
                for (const double when : {skin::phrase::start + 0.2, skin::phrase::start + 0.6, skin::phrase::letGo + 0.2})
                    if (std::abs(t - when) < 0.0005) {
                        const double full = 0.35 * (0.4 + 0.6 * (102.0 / 127.0));
                        require(std::abs(peak / full - level) < 0.04, "the trace is as bright as the instrument is loud, at " + juce::String(t, 3) + " s: "
                                                                          + juce::String(peak / full, 3) + " against " + juce::String(level, 3) + in);
                    }
        }
        require(worstGlide < 0.02, "the trace is the instrument's fall and slide, to a fiftieth of a semitone: " + juce::String(worstGlide, 4) + in);
        require(worstVibrato < 0.02, "and its vibrato: " + juce::String(worstVibrato, 4) + in);
    }

    // What the picture is made of, read off the model.
    Settings s{450, 7, 6, 0.8, 0.15, 0.2, 30, 250, 0.35};
    require(std::abs(skin::glidePitch(s, skin::phrase::start) - 76.0) < 1e-9, "a note on its own starts Fall semitones above its pitch");
    require(skin::glidePitch(s, 1.3) < 69.01 && skin::glidePitch(s, 1.3) >= 69.0, "and has fallen into it");
    require(skin::glidePitch(s, skin::phrase::slur + 0.45) > 73.7 && skin::glidePitch(s, skin::phrase::slur + 0.45) < 74.0, "the second note is all but reached after Glide");
    s.fall = 3; s.glide = 0;
    require(skin::glidePitch(s, skin::phrase::start + 0.04) > 69.5, "with no Glide a fall still takes its 0.08 seconds");
    require(std::abs(skin::glidePitch(s, skin::phrase::slur + 0.001) - 74.0) < 1e-9, "and the second note is there at once");
    require(skin::levelAt(s, 0.1) == 0.0 && skin::levelAt(s, 1.0) == 1.0 && skin::levelAt(s, skin::endOf(s)) == 0.0, "the phrase rises from nothing and ends in nothing");
    for (const double fall : {0.0, 7.0, 24.0})
        for (const double depth : {0.0, 2.0}) {
            Settings wide = s; wide.fall = fall; wide.depth = depth; wide.glide = 2000;
            const auto scale = skin::scaleFor(wide);
            for (double t = 0.0; t <= skin::phrase::length; t += 0.01)
                require(skin::pitchAt(wide, t) > scale.low && skin::pitchAt(wide, t) < scale.high, "the whole phrase is on the screen's scale");
            int names = 0;
            float last = 1.0e6f;
            for (int note = scale.low; note <= scale.high; ++note)
                if (skin::named(scale, note)) {
                    ++names;
                    require(last - skin::pitchToY(scale, note) >= 18.0f / 0.6f * 0.6f, "the note names up the side have room");
                    last = skin::pitchToY(scale, note);
                }
            require(names >= 2, "at least two notes are named up the side");
        }
    require(std::abs(skin::dialX(36) - skin::dialLeft) < 1e-4 && std::abs(skin::dialX(96) - skin::dialRight) < 1e-4 && skin::dialX(20) == skin::dialX(36) && skin::dialX(120) == skin::dialX(96),
            "the dial runs from C2 to C7 and the needle stops at its ends");
    require(skin::noteName(69) == "A4" && std::abs(skin::frequencyOf(69) - 440.0) < 1e-9 && std::abs(skin::pitchOf(880.0) - 81.0) < 1e-9 && skin::noteName(36) == "C2" && skin::noteName(96) == "C7",
            "A4 is 440 Hz");
    require(skin::hzText(587.33) == "587.3 Hz" && skin::hzText(1046.5) == "1.05 kHz", "frequencies read to a tenth of a hertz");
    require(skin::echoLevel(0.35, 0) == 1.0 && std::abs(skin::echoLevel(0.35, 1) - 0.35) < 1e-9 && std::abs(skin::echoLevel(0.35, 2) - 0.35 * 0.45 * 0.35) < 1e-6,
            "each repeat is the instrument's: Space, then Space times 0.45 Space");
    require(skin::echoBar(skin::echoLevel(0.0, 1)) == 0.0f && skin::echoBar(1.0) == 1.0f && skin::echoBar(skin::echoLevel(1.0, 2)) > skin::echoBar(skin::echoLevel(0.5, 2)),
            "no Space shows no repeats, and more Space shows taller ones");
}

inline void windowChecks(void (*require)(bool, const juce::String&)) {
    using namespace alien;
    namespace skin = stock::listeningpost;
    namespace id = stock::whistler;
    constexpr double rate = 48000.0;
    constexpr int size = 480;
    ui::StudioLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    auto device = stock::createInstrument("whistler");
    auto& whistler = static_cast<stock::Whistler&>(*device);
    device->setRateAndBufferSizeDetails(rate, size);
    device->prepareToPlay(rate, size);
    {
        std::unique_ptr<juce::AudioProcessorEditor> standard(device->createEditorAndMakeActive());
        require(dynamic_cast<stock::DeviceEditor*>(standard.get()) != nullptr, "Whistler's standard panel opens unless Field Station is on");
    }
    prefs::Appearance chosen;
    chosen.stationFaces = true;
    chosen.theme = prefs::ThemeId::highContrast;
    ui::stationFaces = prefs::showsStationFaces(chosen);
    {
        std::unique_ptr<juce::AudioProcessorEditor> plain(device->createEditorAndMakeActive());
        require(dynamic_cast<stock::DeviceEditor*>(plain.get()) != nullptr, "High contrast keeps Whistler's standard panel, also with Field Station on");
    }
    chosen.theme = prefs::ThemeId::graphite;
    ui::stationFaces = prefs::showsStationFaces(chosen);
    std::unique_ptr<juce::AudioProcessorEditor> editor(device->createEditorAndMakeActive());
    auto* panel = dynamic_cast<stock::ListeningPostEditor*>(editor.get());
    require(panel != nullptr, "Listening Post opens when Field Station is on");

    // The instrument's nine controls, each on its own setting, and nothing else.
    require(panel->knobCount() == 9 && device->getParameters().size() == 9 && std::size(id::controls) == 9 && panel->getNumChildComponents() == 9, "Whistler's nine knobs and no other control");
    const std::array<const char*, 9> english{"Glide", "Fall", "Vibrato rate", "Vibrato depth", "Static", "Colour", "Attack", "Release", "Space"};
    const std::array<const char*, 9> spanish{"Deslizamiento", "Caída", "Velocidad del vibrato", "Profundidad del vibrato", "Estática", "Color", "Ataque", "Liberación", "Espacio"};
    for (std::size_t k = 0; k < 9; ++k) {
        auto& knob = panel->knob(k);
        auto* parameter = device->parameters.getParameter(id::controls[k].parameter);
        require(&knob.parameter() == parameter, juce::String("a knob is on its own setting: ") + english[k]);
        require(knob.slider.getName() == english[k] && knob.slider.getTitle() == english[k], juce::String("and carries its name: ") + english[k]);
        const double middle = parameter->convertFrom0to1(0.37f);
        knob.slider.setValue(middle, juce::sendNotificationSync);
        require(std::abs(stock::plainValue(*parameter) - middle) <= std::abs(middle) * 1e-3 + 1e-4, juce::String("turning a knob changes its setting: ") + english[k]);
        require(knob.slider.getTextFromValue(knob.slider.getValue()) == parameter->getCurrentValueAsText(), juce::String("its value reads as on the standard panel: ") + english[k]);
        parameter->setValue(parameter->getDefaultValue());   // as automation does, telling no listener
        panel->refreshFromParameters();
        require(std::abs(knob.slider.getValue() - parameter->convertFrom0to1(parameter->getDefaultValue())) <= 1e-3 * std::abs(knob.slider.getValue()) + 1e-4, juce::String("a knob follows automation: ") + english[k]);
    }
    require(panel->settings() == skin::settingsOf(*device), "the picture is drawn from the instrument's settings");

    const auto refresh = [&] { panel->refreshFromParameters(); };
    const auto shot = [&] { refresh(); return panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f); };
    const auto differs = [&](const juce::Image& a, const juce::Image& b, juce::Rectangle<float> part) {
        const auto r = (part * (static_cast<float>(panel->getWidth()) / 1200.0f)).toNearestInt();
        for (int y = r.getY(); y < r.getBottom(); ++y) for (int x = r.getX(); x < r.getRight(); ++x) if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) return true;
        return false;
    };
    const auto play = [&](std::initializer_list<juce::MidiMessage> messages, int blocks) {
        juce::AudioBuffer<float> buffer(2, size);
        juce::MidiBuffer midi;
        for (const auto& message : messages) midi.addEvent(message, 0);
        for (int i = 0; i < blocks; ++i) { device->processBlock(buffer, midi); midi.clear(); }
    };

    // Sizes, in both languages: every knob and every wording has its own place, at full size and in the smallest window.
    const Settings extremes[] = {{}, {450, 7, 6, 0.8, 0.3, 0.2, 30, 250, 0.35}, {2000, 24, 12, 2, 1, 1, 2000, 5000, 1}, {0, 0.1, 0.1, 0, 0, 0, 1, 5, 0}, {1234, 5.5, 10.25, 1.25, 0.5, 0.5, 999, 999, 0.5}};
    const skin::Tuned pitches[] = {{}, {69.0, 0.0, true}, {8.0, 0.0, true}, {108.3, 0.0, true}, {70.0, 0.0, true}};
    for (const auto language : {locale::Language::english, locale::Language::spanish}) {
        locale::setLanguage(language);
        refresh();
        for (const float scale : {1.0f, 0.6f}) {
            const juce::String in = juce::String(language == locale::Language::spanish ? " (Spanish" : " (English") + (scale < 1.0f ? ", smallest window)" : ")");
            const auto wanted = stock::station::Board::sizeFor(scale);
            panel->setSize(wanted.x, wanted.y);
            const auto window = panel->getLocalBounds();
            for (std::size_t k = 0; k < 9; ++k) {
                const auto r = panel->knob(k).getBounds();
                require(window.contains(r) && r.getWidth() >= 40 && r.getHeight() >= 60, "a knob is inside the window and large enough" + in);
                for (std::size_t other = 0; other < k; ++other) require(!r.intersects(panel->knob(other).getBounds()), "knobs do not overlap" + in);
                for (const auto& part : {skin::display, skin::readout, skin::echoScreen, skin::tipArea, skin::flightHeading, skin::signalHeading})
                    require(!r.toFloat().intersects(part * scale), "no knob covers a screen, a heading or the line at the foot" + in);
                require((k < 4 ? skin::flightPlate : skin::signalPlate).contains(skin::knobPlace(k).area), "a knob is on its own plate");
                // Its name: whole words on one line, or on two where there is room for two.
                const auto font = skin::knobNameFont(scale);
                const auto lines = skin::nameLines(stock::station::capitals(panel->knob(k).slider.getName()), static_cast<float>(r.getWidth()), scale);
                require(lines.size() >= 1 && lines.size() <= 2 && static_cast<float>(lines.size()) * font.getHeight() * 1.02f <= skin::knobNameArea(k).getHeight() * scale + 0.5f,
                        "a knob's name has room for its lines: " + panel->knob(k).slider.getName() + in);
                for (const auto& line : lines)
                    {
                    const auto used = skin::fittedNameFont(line, static_cast<float>(r.getWidth()), scale);
                    require(juce::GlyphArrangement::getStringWidth(used, line) <= static_cast<float>(r.getWidth()) * skin::nameRoom, "a line of a knob's name is as wide as its knob at most: " + line + in);
                    require(used.getHorizontalScale() >= 0.7f, "and is not squeezed out of shape: " + line + in);
                }
            }
            for (const auto& s : extremes)
                for (const auto& tuned : pitches) {
                    const auto all = skin::words(device->getName(), s, tuned);
                    for (std::size_t i = 0; i < all.size(); ++i) {
                        const auto ink = skin::inkOf(all[i], scale);
                        require(ink.getWidth() <= all[i].area.getWidth() * scale + 0.5f, "a wording fits its place: " + all[i].text + in);
                        require(window.toFloat().contains(ink), "and is inside the window: " + all[i].text + in);
                        for (std::size_t other = 0; other < i; ++other)
                            require(!ink.intersects(skin::inkOf(all[other], scale)), "two wordings do not overlap: " + all[i].text + " / " + all[other].text + in);
                        for (std::size_t k = 0; k < 9; ++k)
                            require(!ink.intersects(panel->knob(k).getBounds().toFloat()), "a wording is clear of the knobs: " + all[i].text + in);
                    }
                }
        }
    }
    panel->setSize(1200, 720);
    // Spanish while the window is open, and back.
    refresh();
    for (std::size_t k = 0; k < 9; ++k) require(panel->knob(k).slider.getName() == juce::String::fromUTF8(spanish[k]), juce::String("a knob has its Spanish name: ") + spanish[k]);
    const auto has = [&](const juce::String& text) {
        for (const auto& w : panel->lettering()) if (w.text == text) return true;
        return false;
    };
    require(has("VUELO") && has(juce::String::fromUTF8("SE\xc3\x91" "AL")) && has("ECO") && has(juce::String::fromUTF8("SINTON\xc3\x8d" "A")) && has("TRAZO DE TONO") && has(locale::tr(locale::Id::whistlerTip)),
            "the headings, the screens' names and the tip are in Spanish");
    const auto inSpanish = shot();
    locale::setLanguage(locale::Language::english);
    const auto inEnglish = shot();
    require(panel->knob(0).slider.getName() == "Glide" && has("FLIGHT") && has("SIGNAL") && has("ECHO") && has("TUNED") && has("PITCH TRACE") && has("ALIEN WHISTLER") && has("LISTENING POST"),
            "and back in English, under the instrument's name and the face's");
    require(has("A gliding one-voice lead: overlap two notes to slide between them."), "the line at the foot is Whistler's tip");
    require(differs(inSpanish, inEnglish, skin::flightHeading) && differs(inSpanish, inEnglish, skin::tipArea) && differs(inSpanish, inEnglish, skin::knobNameArea(0)), "the lettering is redrawn in the language in use");

    // The trace follows every knob that shapes the phrase, also when automation moves it.
    const auto to = [&](const char* name, double plain) {
        auto* parameter = device->parameters.getParameter(name);
        parameter->setValue(parameter->convertTo0to1(static_cast<float>(plain)));
    };
    set(*device, {450, 7, 6, 0.8, 0.3, 0.2, 30, 250, 0.35});
    auto before = shot();
    require(!differs(before, shot(), {0.0f, 0.0f, 1200.0f, 720.0f}), "with nothing changed, the picture stays as it is");
    const auto follows = [&](const char* name, double plain, juce::Rectangle<float> part, const char* what) {
        to(name, plain);
        const auto after = shot();
        const bool moved = differs(before, after, part);
        before = after;
        require(moved, what);
    };
    const auto traceArea = skin::plot.reduced(2.0f);
    follows(id::glide, 900, traceArea, "the trace follows Glide");
    follows(id::fall, 3, traceArea, "the trace follows Fall");
    follows(id::rate, 9, traceArea, "the trace follows Vibrato rate");
    follows(id::depth, 1.6, traceArea, "the trace follows Vibrato depth");
    follows(id::noise, 0.9, traceArea, "the trace follows Static");
    follows(id::attack, 600, traceArea, "the trace follows Attack");
    follows(id::release, 60, traceArea, "the trace follows Release");
    follows(id::space, 0.8, traceArea, "the trace follows Space");
    to(id::space, 0.2);
    {
        const auto after = shot();
        require(differs(before, after, skin::echoScreen), "the echo screen follows Space");
        before = after;
    }
    to(id::colour, 0.9);
    {
        const auto after = shot();
        require(differs(before, after, skin::waveArea) && !differs(before, after, traceArea) && !differs(before, after, skin::echoScreen), "Colour changes its small wave and nothing else");
        before = after;
    }
    // The line is where the instrument's pitch is: on the second note at two seconds, and nowhere near a fifth above it.
    set(*device, {200, 0, 5, 0, 0, 0, 30, 250, 0});
    {
        const auto picture = shot();
        const auto scale = skin::scaleFor(panel->settings());
        const auto lit = [&](double seconds, double pitch) {
            return picture.getPixelAt(juce::roundToInt(skin::timeToX(seconds)), juce::roundToInt(skin::pitchToY(scale, pitch))).getBrightness();
        };
        require(lit(2.0, 74.0) > 0.6f && lit(2.0, 77.5) < 0.3f && lit(1.0, 69.0) > 0.6f && lit(1.0, 72.5) < 0.3f && lit(0.07, 69.0) < 0.3f,
                "the trace is drawn where the phrase's pitch is");
    }

    // The needle and the read-out: the pitch that is sounding.
    require(!panel->tuned().sounding && has(ui::utf8("\xe2\x80\x93")), "with no note sounding the read-out shows a dash");
    to(id::glide, 0); to(id::depth, 0); to(id::release, 50);
    play({juce::MidiMessage::noteOn(1, 60, 0.8f)}, 4);
    const auto onC4 = shot();
    require(panel->tuned().sounding && std::abs(panel->tuned().pitch - 60.0) < 0.01 && std::abs(skin::needleX(panel->tuned()) - skin::dialX(60.0)) < 0.05f, "the needle is on the note that sounds");
    require(has("C4") && has("261.6 Hz"), "and the read-out names it");
    play({juce::MidiMessage::noteOn(1, 84, 0.8f)}, 4);
    const auto onC6 = shot();
    require(std::abs(panel->tuned().pitch - 84.0) < 0.01 && has("C6") && has("1.05 kHz"), "a new note moves the needle and the read-out");
    require(differs(onC4, onC6, skin::dialScreen) && differs(onC4, onC6, skin::readout) && !differs(onC4, onC6, traceArea), "both are redrawn, and the trace is left alone");
    {
        const auto amber = skin::amber();
        const auto at = [&](const juce::Image& image, double pitch) { return image.getPixelAt(juce::roundToInt(skin::dialX(pitch)), juce::roundToInt(skin::needleTop + 6.0f)); };
        const auto like = [&](juce::Colour c) { return std::abs(c.getHue() - amber.getHue()) < 0.06f && c.getBrightness() > 0.6f; };
        require(like(at(onC6, 84.0)) && !like(at(onC6, 60.0)) && like(at(onC4, 60.0)) && !like(at(onC4, 84.0)), "the needle is drawn at the sounding pitch on the dial");
    }
    to(id::glide, 2000);
    refresh();
    play({juce::MidiMessage::noteOn(1, 48, 0.8f)}, 30);   // slurred: on its way down
    refresh();
    require(panel->tuned().pitch < 83.0 && panel->tuned().pitch > 49.0 && std::abs(panel->tuned().pitch - whistler.soundingPitch()) < 1e-3, "the needle follows a slide as it goes");
    to(id::depth, 2); to(id::rate, 3);
    refresh();
    play({}, 7);
    refresh();
    require(std::abs(panel->tuned().vibrato - whistler.heard().vibrato) < 1e-6 && std::abs(panel->tuned().vibrato) > 0.05
                && std::abs(skin::needleX(panel->tuned()) - skin::dialX(panel->tuned().pitch + panel->tuned().vibrato)) < 1e-3f, "and wobbles with the vibrato");
    play({juce::MidiMessage::noteOff(1, 60), juce::MidiMessage::noteOff(1, 84), juce::MidiMessage::noteOff(1, 48)}, 40);
    const auto silent = shot();
    require(!panel->tuned().sounding && has(ui::utf8("\xe2\x80\x93")) && differs(onC6, silent, skin::readout), "once the note has died away the read-out is a dash again");

    // Every theme a Field Station face can appear in: its colours, and lettering that can be read.
    const std::vector<std::pair<const char*, ui::Palette>> themes{{"graphite", ui::graphitePalette()}, {"midnight", ui::midnightPalette()}, {"nebula", ui::nebulaPalette()},
        {"roswell", ui::roswellPalette()}, {"oled", ui::deepSpaceOledPalette()}, {"analog", ui::analog1984Palette()}, {"outrun", ui::outrunSynthwavePalette()},
        {"frost", ui::frostStudioPalette()}, {"light", ui::lightPalette()}};
    const auto wear = [&](const ui::Palette& palette) {
        ui::applyPalette(palette);
        look.applyCurrentColours();
        panel->sendLookAndFeelChange();
    };
    const char* snapshots = std::getenv("ALIEN_SNAPSHOT_DIR");   // pictures for a person to look at
    const auto save = [&](const juce::String& name) {
        if (snapshots == nullptr) return;
        juce::File(snapshots).createDirectory();
        juce::File file(juce::File(snapshots).getChildFile("listening-post-" + name + ".png"));
        file.deleteFile();
        juce::FileOutputStream out(file);
        juce::PNGImageFormat().writeImageToStream(shot(), out);
    };
    set(*device, {450, 7, 6, 0.8, 0.3, 0.2, 30, 250, 0.35});
    play({juce::MidiMessage::noteOn(1, 74, 0.8f)}, 300);
    const auto frame = [&] { return shot().getPixelAt(panel->getWidth() / 2, panel->getHeight() - 12); };
    const auto graphite = frame();
    for (const auto& [name, palette] : themes) {
        wear(palette);
        refresh();
        const juce::String in = juce::String(" (") + name + ")";
        if (juce::String(name) != "graphite") require(frame() != graphite || juce::String(name) == "midnight", "the metal takes the theme's tint" + in);
        for (std::size_t k = 0; k < 9; ++k)
            require(panel->knob(k).slider.findColour(juce::Slider::rotarySliderFillColourId) == skin::lamp(), "the knobs take the theme's colour" + in);
        for (const auto& w : panel->lettering()) {
            const bool onScreen = skin::glass.contains(w.area.getCentre()) || skin::readout.contains(w.area.getCentre()) || skin::echoScreen.contains(w.area.getCentre());
            const auto behind = onScreen ? stock::station::screen() : stock::station::plate();
            require(ui::contrastRatio(w.colour, behind) >= 4.5, "a wording can be read on what is behind it: " + w.text + in);
        }
        save(name);
    }
    wear(ui::graphitePalette());
    refresh();
    if (snapshots != nullptr) {
        play({juce::MidiMessage::noteOff(1, 74)}, 100);
        set(*device, {}); save("new");
        set(*device, {140, 0, 5, 0.2, 0.3, 0.1, 30, 600, 0.45}); save("upper-atmosphere");
        set(*device, {40, 0, 5, 0.1, 0, 0, 30, 250, 0}); save("clean-signal");
        set(*device, {90, 7, 5, 0.2, 0.85, 0.45, 120, 250, 0.6}); save("lost-transmission");
        set(*device, {2000, 24, 12, 2, 1, 1, 2000, 5000, 1}); save("everything-up");
        set(*device, {0, 0, 0.1, 0, 0, 0, 1, 5, 0}); save("everything-down");
        set(*device, {450, 7, 6, 0.8, 0.3, 0.2, 30, 250, 0.35});
        play({juce::MidiMessage::noteOn(1, 74, 0.8f)}, 300);
        panel->setSize(720, 432); save("small");
        locale::setLanguage(locale::Language::spanish);
        save("spanish-small");
        panel->setSize(1200, 720); save("spanish");
        locale::setLanguage(locale::Language::english);
    }
    editor.reset();
    ui::stationFaces = false;
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

inline void run(void (*require)(bool, const juce::String&)) {
    phraseChecks(require);
    windowChecks(require);
}
} // namespace whistler_skin_checks
