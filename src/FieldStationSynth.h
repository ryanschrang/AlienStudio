#pragma once
// Field Station for the synth editor. A `Desk` wears the metal case that every sound's skin shares: the frame, the
// header, the preset name, Audition and Save, the looks and the units. What is inside it is a `Page`, one per kind of
// sound (MothershipSkin.h). The desk moves the editor's own controls about, so a page never makes or connects one.
#include "FieldStation.h"
#include "UiLocale.h"
#include "UserSynthPatchControls.h"
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace alien::synthstation {
namespace station = stock::station;

// ---- Size ------------------------------------------------------------------------------
// Wider than an effect's board, for 39 controls. Under the smallest scale the words would be lost, so the window scrolls instead.
struct DeskBoard {
    static constexpr float width = 1360.0f, height = 860.0f, smallestScale = 0.7f;
    static float scaleFor(juce::Rectangle<int> screen) {   // leaves room for the title bar
        return juce::jlimit(smallestScale, 1.0f, juce::jmin(static_cast<float>(screen.getWidth() - 16) / width,
                                                            static_cast<float>(screen.getHeight() - 68) / height));
    }
    static juce::Point<int> sizeFor(float scale) { return {static_cast<int>(width * scale), static_cast<int>(height * scale)}; }
    static station::Board fit(juce::Rectangle<int> window) { return {static_cast<float>(window.getWidth()) / width}; }
};

// ---- Values with their units --------------------------------------------------------------
enum class Unit { seconds, hertz, percent, signedPercent, semitones, cents, octaves, ratio, plain };
template <typename Control> Unit unitOf(const Control& control) {   // the control's label says it: "Cutoff (Hz)"
    const juce::String label(control.label);
    if (label.contains("(s)")) return Unit::seconds;
    if (label.contains("(Hz)")) return Unit::hertz;
    if (label.contains("(semitones)")) return Unit::semitones;
    if (label.contains("(cents)")) return Unit::cents;
    if (label.contains("(octaves)")) return Unit::octaves;
    if (label.endsWith("ratio")) return Unit::ratio;
    if (label.endsWith("index")) return Unit::plain;   // FM index is a number, not a part of one
    return control.min < 0.0 ? Unit::signedPercent : Unit::percent;
}
inline juce::String valueText(Unit unit, double value) {
    const auto number = [](double v, int places) {   // no zeros at the end, and a dash as the minus sign
        auto digits = juce::String(std::abs(v), places).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        if (digits.isEmpty()) digits = "0";
        return (v < 0.0 && digits != "0" ? ui::utf8("\xe2\x80\x93") : juce::String()) + digits;
    };
    const auto signedNumber = [&](double v, int places) { const auto text = number(v, places); return (v > 0.0 && text != "0" ? "+" : "") + text; };
    switch (unit) {
        case Unit::seconds: return value < 0.9995 ? number(value * 1000.0, 1) + " ms" : number(value, 3) + " s";
        case Unit::hertz: return value < 999.995 ? number(value, 2) + " Hz" : number(value / 1000.0, 3) + " kHz";
        case Unit::percent: return number(value * 100.0, 1) + " %";
        case Unit::signedPercent: return signedNumber(value * 100.0, 1) + " %";
        case Unit::semitones: return signedNumber(value, 2) + " st";
        case Unit::cents: return signedNumber(value, 2) + " ct";
        case Unit::octaves: return signedNumber(value, 2) + " oct";
        case Unit::ratio: return ui::utf8("\xc3\x97") + juce::String(value, 2);
    }
    return number(value, 3);
}
// What someone means by the text they typed. Without a unit it is read in the unit the control shows, `shown` being its
// value now and `lowest` the least it can be: "3" is 3 kHz for a filter, whose lowest is 20 Hz. No number changes nothing.
inline double typedValue(Unit unit, const juce::String& typed, double shown, double lowest) {
    const auto text = typed.trim().toLowerCase().replace(ui::utf8("\xe2\x80\x93"), "-").replace(ui::utf8("\xe2\x88\x92"), "-").replaceCharacter(',', '.');
    const auto digits = text.trimCharactersAtStart(ui::utf8("+ x\xc3\x97")).initialSectionContainingOnly("-0123456789.");
    if (!digits.containsAnyOf("0123456789")) return shown;
    const double number = digits.getDoubleValue();
    switch (unit) {
        case Unit::seconds:
            if (text.contains("ms")) return number / 1000.0;
            if (text.contains("s")) return number;
            return number > 10.0 || (shown < 1.0 && number >= 1.0) ? number / 1000.0 : number;
        case Unit::hertz:
            if (text.contains("k")) return number * 1000.0;
            return !text.contains("h") && number < lowest && lowest >= 20.0 ? number * 1000.0 : number;
        case Unit::percent: case Unit::signedPercent:
            return !text.contains("%") && digits.contains(".") && std::abs(number) <= 1.0 ? number : number / 100.0;
        default: return number;
    }
}

// ---- What is at work in a sound --------------------------------------------------------------
// Whether moving through a wavetable changes the sound: not when it has one frame, or frames that are all the same.
inline bool wavetableScans(const Patch& patch) {
    const auto* own = wavetable::userTables().get(patch.wtUser);
    if (own == nullptr) return true;
    const auto* first = own->data.get();
    for (int frame = 1; frame < own->frames; ++frame)   // the copies for higher notes hold the same harmonics, so the first one tells
        if (!std::equal(first, first + wavetable::size, first + static_cast<std::ptrdiff_t>(frame) * wavetable::levels * (wavetable::size + 1))) return true;
    return false;
}
// Whether a modulation slot changes the sound: it needs a source, an amount, and a target that this kind of sound has.
inline bool slotWorks(const Patch& patch, int index) {
    const auto slot = modSlots(patch)[static_cast<std::size_t>(index)];
    if (slot.source == modsource::off || slot.target == modtarget::off || slot.amount == 0.0) return false;
    if (slot.target == modtarget::timbre) return (patch.waveform == Waveform::wavetable && wavetableScans(patch)) || patch.waveform == Waveform::fm || patch.waveform == Waveform::operators;
    return slot.target != modtarget::pulseWidth || patch.waveform == Waveform::pulse;
}
inline bool sourceWorks(const Patch& patch, int source) {
    for (int i = 0; i < 4; ++i) if (slotWorks(patch, i) && modSlots(patch)[static_cast<std::size_t>(i)].source == source) return true;
    return false;
}
inline bool lfoWorks(const Patch& patch, int number) { return sourceWorks(patch, number == 1 ? modsource::lfo1 : modsource::lfo2); }
inline bool filterEnvelopeWorks(const Patch& patch) { return patch.filterEnv != 0.0 || sourceWorks(patch, modsource::filterEnv); }

// ---- Looks ---------------------------------------------------------------------------------------
// Lists, buttons, amount sliders and text fields in the case's style. Menus and the rest stay the app's own.
class PartLook final : public ui::StudioLookAndFeel {
public:
    PartLook() { follow(); }
    void follow() {   // the theme
        applyCurrentColours();
        setColour(juce::TextEditor::textColourId, words());
        setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::ComboBox::textColourId, words());
    }
    static juce::Colour words() { return station::readable(ui::colours::lcdText, station::screen()); }   // on the dark read-outs
    static juce::Colour faint() { return station::readable(station::mixed(ui::colours::lcdText, station::screen(), 0.55f), station::screen()); }

    void drawComboBox(juce::Graphics& g, int width, int height, bool down, int, int, int, int, juce::ComboBox& box) override {
        const auto r = juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height)).reduced(1.5f);
        station::paintReadout(g, r, 6.0f);
        if (down || box.isMouseOver(true) || box.hasKeyboardFocus(true)) {
            g.setColour(ui::colours::accent.withAlpha(box.hasKeyboardFocus(true) ? 1.0f : 0.6f));
            g.strokePath(station::cut(r, 6.0f), juce::PathStrokeType(1.4f));
        }
        const float h = static_cast<float>(height);
        ui::drawGlyph(g, ui::Glyph::chevronDown, juce::Rectangle<float>(h * 0.34f, h * 0.34f).withCentre({r.getRight() - h * 0.38f, r.getCentreY()}),
                      box.getProperties()["asleep"] ? faint() : words());
    }
    juce::Font getComboBoxFont(juce::ComboBox& box) override { return station::lettering(static_cast<float>(box.getHeight()) * 0.53f, false, 0.02f); }
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override {
        label.setBounds(0, 1, box.getWidth() - juce::roundToInt(static_cast<float>(box.getHeight()) * 0.66f), box.getHeight() - 2);
        label.setBorderSize({0, juce::jmax(4, box.getHeight() / 4), 0, 0});
        label.setFont(getComboBoxFont(box));
        label.setColour(juce::Label::textColourId, box.getProperties()["asleep"] ? faint() : words());
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&, bool over, bool down) override {
        const auto shape = station::cut(button.getLocalBounds().toFloat().reduced(2.0f, 3.0f), static_cast<float>(button.getHeight()) * 0.24f);
        const auto lamp = station::readable(ui::colours::accent, station::plate());
        if (button.getRadioGroupId() != 0) {   // half of the page switch: a lit screen for the page shown, plain metal for the other
            const bool shown = button.getToggleState();
            if (shown) station::paintReadout(g, button.getLocalBounds().toFloat().reduced(2.0f, 3.0f), static_cast<float>(button.getHeight()) * 0.24f);
            else station::paintPlate(g, shape, station::mixed(station::plate(), lamp, over ? 0.16f : 0.0f), station::plate());
            if (shown && station::darkTheme()) station::glow(g, shape, lamp, 0.04f, 10.0f);
            if (shown || button.hasKeyboardFocus(false)) {
                g.setColour(button.hasKeyboardFocus(false) ? ui::colours::accent : lamp);
                g.strokePath(shape, juce::PathStrokeType(button.hasKeyboardFocus(false) ? 2.6f : 1.6f));
            }
            return;
        }
        const auto top = station::mixed(station::plate(), lamp, down ? 0.4f : over ? 0.22f : 0.1f);
        station::paintPlate(g, shape, top, station::mixed(top, juce::Colours::black, station::darkTheme() ? 0.3f : 0.08f));
        if (station::darkTheme()) station::glow(g, shape, lamp, over ? 0.05f : 0.025f, 10.0f);
        g.setColour(lamp.withAlpha(button.hasKeyboardFocus(false) ? 1.0f : 0.75f));
        g.strokePath(shape, juce::PathStrokeType(button.hasKeyboardFocus(false) ? 2.4f : 1.4f));
    }
    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override {
        station::write(g, button.getButtonText(), button.getLocalBounds().toFloat(), static_cast<float>(button.getHeight()) * (button.getRadioGroupId() != 0 ? 0.42f : 0.34f),
                       button.getRadioGroupId() != 0 && button.getToggleState() ? station::lit(ui::colours::accent) : ui::colours::text,
                       juce::Justification::centred, true, 0.04f);
    }

    // An amount, from the middle to both sides.
    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position, float, float, juce::Slider::SliderStyle, juce::Slider& slider) override {
        const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
        if (slider.isVertical()) { paintStone(g, area, position, slider); return; }
        const float mid = area.getCentreY(), centre = area.getX() + area.getWidth() * static_cast<float>(slider.valueToProportionOfLength(0.0)), h = area.getHeight();
        const auto lamp = station::KnobLook::lampOf(slider);
        const auto track = area.withSizeKeepingCentre(area.getWidth(), juce::jmax(4.0f, h * 0.24f));
        g.setColour(station::screen());
        g.fillRoundedRectangle(track, track.getHeight() * 0.5f);
        g.setColour(station::sheen(0.12f));
        g.drawRoundedRectangle(track.expanded(0.5f), track.getHeight() * 0.5f, 1.0f);
        const auto fill = juce::Rectangle<float>::leftTopRightBottom(juce::jmin(centre, position), track.getY(), juce::jmax(centre, position), track.getBottom()).reduced(0.0f, 1.0f);
        if (fill.getWidth() > 0.5f) {
            juce::Path line;
            line.addRectangle(fill);
            station::glow(g, line, lamp, 0.07f, h * 0.4f);
            g.setColour(lamp);
            g.fillRect(fill);
        }
        g.setColour(ui::colours::lineStrong);
        g.fillRect(centre - 1.0f, mid - h * 0.36f, 2.0f, h * 0.72f);
        const auto cap = juce::Rectangle<float>(h * 0.46f, h * 0.8f).withCentre({position, mid});
        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(cap.translated(0.0f, 2.0f), 2.5f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(slider.isMouseOverOrDragging() ? 0xff6a7687 : 0xff4a5361), 0.0f, cap.getY(), juce::Colour(0xff14171d), 0.0f, cap.getBottom(), false));
        g.fillRoundedRectangle(cap, 2.5f);
        g.setColour(slider.hasKeyboardFocus(true) ? ui::colours::accent : juce::Colour(0xff6a7687));
        g.drawRoundedRectangle(cap, 2.5f, 1.0f);
        g.setColour(station::readable(station::mixed(lamp, juce::Colours::white, 0.35f), juce::Colour(0xff2a2f38)));
        g.fillRect(juce::Rectangle<float>(2.0f, cap.getHeight() - 6.0f).withCentre(cap.getCentre()));
    }
    // A level from the ground up: a standing stone as tall as the setting, lit in the page's lamp.
    static void paintStone(juce::Graphics& g, juce::Rectangle<float> area, float top, juce::Slider& slider) {
        const auto lamp = station::KnobLook::lampOf(slider);
        const float width = area.getWidth() * 0.62f, x = area.getCentreX() - width * 0.5f, foot = area.getBottom();
        g.setColour(station::sheen(0.1f));
        g.drawRoundedRectangle(x, area.getY(), width, area.getHeight(), 6.0f, 1.0f);
        const float peak = juce::jmin(top, foot - 4.0f), shoulder = juce::jmin(peak + width * 0.4f, foot);
        juce::Path stone;
        stone.startNewSubPath(x, foot); stone.lineTo(x, shoulder); stone.lineTo(area.getCentreX(), peak);
        stone.lineTo(x + width, shoulder); stone.lineTo(x + width, foot); stone.closeSubPath();
        station::glow(g, stone, lamp, slider.isMouseOverOrDragging() ? 0.09f : 0.04f, 12.0f);
        g.setColour(lamp.withAlpha(0.85f));
        g.fillPath(stone);
        if (slider.hasKeyboardFocus(true)) { g.setColour(ui::colours::accent); g.strokePath(stone, juce::PathStrokeType(2.0f)); }
    }
    int getSliderThumbRadius(juce::Slider& slider) override { return juce::jmax(5, slider.getHeight() / 4); }
    juce::Label* createSliderTextBox(juce::Slider& slider) override { return station::KnobLook::dressValue(juce::LookAndFeel_V4::createSliderTextBox(slider), slider); }

    void fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& editor) override {
        if (dynamic_cast<juce::Label*>(editor.getParentComponent()) != nullptr) { g.fillAll(ui::colours::inset); return; }
        station::paintReadout(g, juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height)).reduced(1.5f), 6.0f);
    }
    void drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& editor) override {
        if (!editor.hasKeyboardFocus(true) || dynamic_cast<juce::Label*>(editor.getParentComponent()) != nullptr) return;
        g.setColour(ui::colours::accent);
        g.strokePath(station::cut(juce::Rectangle<float>(static_cast<float>(width), static_cast<float>(height)).reduced(1.5f), 6.0f), juce::PathStrokeType(1.6f));
    }
};

// A page's one great knob, with its name and value inside it.
class CoreLook final : public station::KnobLook {
public:
    static constexpr float reach = 142.0f;   // half the control's side, in board units
    static juce::Colour face() { return juce::Colour(0xff10131a); }
    juce::Slider::SliderLayout getSliderLayout(juce::Slider& slider) override {
        auto layout = station::KnobLook::getSliderLayout(slider);
        const auto all = slider.getLocalBounds();
        const float unit = static_cast<float>(all.getWidth()) / (2.0f * reach);
        layout.sliderBounds = all;
        layout.textBoxBounds = juce::Rectangle<float>(172.0f * unit, 32.0f * unit).withCentre(all.toFloat().getCentre().translated(0.0f, 14.0f * unit)).toNearestInt();
        return layout;
    }
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        auto* label = station::KnobLook::createSliderTextBox(slider);
        label->setFont(station::lettering(30.0f * static_cast<float>(slider.getWidth()) / (2.0f * reach), true, 0.0f));
        label->setColour(juce::Label::textColourId, station::lit(lampOf(slider)));
        label->setBorderSize({});
        label->addMouseListener(&slider, false);   // it lies on the knob: a drag that starts on it turns the knob, a click still opens it
        return label;
    }
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float from, float to, juce::Slider& slider) override {
        const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
        const auto centre = area.getCentre();
        const float unit = area.getWidth() / (2.0f * reach), angle = from + position * (to - from), whole = juce::MathConstants<float>::twoPi;
        const auto disc = [&](float r, float drop = 0.0f) { return juce::Rectangle<float>(2.0f * r * unit, 2.0f * r * unit).withCentre(centre.translated(0.0f, drop * unit)); };
        const auto lamp = station::lit(lampOf(slider));
        const bool held = slider.isMouseOverOrDragging() || slider.hasKeyboardFocus(true);
        const auto arc = [&](float r, float a, float b) { juce::Path p; p.addCentredArc(centre.x, centre.y, r * unit, r * unit, 0.0f, a, b, true); return p; };

        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.strokePath(arc(127.0f, from, to), juce::PathStrokeType(12.0f * unit, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(station::sheen(0.1f));
        g.strokePath(arc(134.0f, from, to), juce::PathStrokeType(1.0f));
        if (angle - from > 0.005f) {
            station::glow(g, arc(127.0f, from, angle), lamp, held ? 0.1f : 0.065f, 26.0f * unit);
            g.setColour(lamp);
            g.strokePath(arc(127.0f, from, angle), juce::PathStrokeType(8.0f * unit, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        for (int i = 0; i < 5; ++i) { g.setColour(juce::Colours::black.withAlpha(0.13f)); g.fillEllipse(disc(112.0f + 2.0f * static_cast<float>(i), 5.0f)); }
        const auto dark = juce::Colour(0xff14171d), light = juce::Colour(0xff4a5361);
        g.setGradientFill(juce::ColourGradient(light, centre.x, centre.y - 112.0f * unit, face(), centre.x, centre.y + 112.0f * unit, false));
        g.fillEllipse(disc(112.0f));
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        for (int i = 0; i < 96; ++i) {
            const float a = whole * static_cast<float>(i) / 96.0f;
            g.drawLine({centre.getPointOnCircumference(105.0f * unit, a), centre.getPointOnCircumference(111.0f * unit, a)}, 2.2f * unit);
        }
        for (int i = 0; i < 128; ++i) {   // light on turned metal
            const float a = whole * static_cast<float>(i) / 128.0f, step = whole / 128.0f;
            juce::Path wedge;
            wedge.addPieSegment(disc(103.0f), a, a + step * 1.3f, 0.0f);
            g.setColour(station::mixed(dark, light, (0.5f + 0.5f * std::cos(4.0f * a - 0.7f)) * (held ? 1.0f : 0.85f)));
            g.fillPath(wedge);
        }
        g.setColour(juce::Colour(0xff6a7687).withAlpha(0.8f));
        g.drawEllipse(disc(103.0f), 1.2f);
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.fillEllipse(disc(79.0f, -1.0f));
        g.setGradientFill(juce::ColourGradient(face(), centre.x, centre.y - 78.0f * unit, juce::Colour(0xff1b2029), centre.x, centre.y + 78.0f * unit, false));
        g.fillEllipse(disc(78.0f));
        g.setColour(juce::Colour(0xff6a7687).withAlpha(0.45f));
        g.drawEllipse(disc(78.0f), 1.0f);

        juce::Path pointer;
        pointer.addRoundedRectangle(-3.0f * unit, -101.0f * unit, 6.0f * unit, 20.0f * unit, 3.0f * unit);
        pointer.applyTransform(juce::AffineTransform::rotation(angle).translated(centre));
        const auto tip = station::readable(station::mixed(lamp, juce::Colours::white, 0.45f), dark);
        station::glow(g, pointer, tip, 0.12f, 14.0f * unit);
        g.setColour(tip);
        g.fillPath(pointer);
        if (slider.hasKeyboardFocus(true)) { g.setColour(ui::colours::accent); g.drawEllipse(disc(117.0f), 1.8f); }
        station::write(g, nameOf(slider).toUpperCase(), juce::Rectangle<float>(150.0f * unit, 24.0f * unit).withCentre(centre.translated(0.0f, -22.0f * unit)), 19.0f * unit,
                       juce::Colour(0xffd5dbe4), juce::Justification::centred, false, 0.12f);
    }
};

// ---- Pages -------------------------------------------------------------------------------------------
enum class Kind { knob, core, amount, list, bar };
// One of the editor's controls on a page: which (its key in the saved preset), how it looks, its name there, where it is
// in board units, and its lamp, asked for again when the theme changes.
struct Part {
    juce::String key;
    Kind kind;
    juce::String caption;
    juce::Rectangle<float> area;
    juce::Colour (*lamp)();
};
class Desk;
class Page {
public:
    virtual ~Page() = default;
    virtual juce::String name() const = 0;
    virtual juce::Colour lamp() const = 0;
    virtual const std::vector<Part>& parts() const = 0;
    virtual void paintStill(juce::Graphics&) const = 0;   // what no setting changes; kept as a picture
    virtual void paintLive(juce::Graphics&) const = 0;    // what settings change, from what `follow` last worked out
    virtual void follow(Desk&, const Patch&) = 0;         // a setting changed: say what sleeps, and redraw what differs
    virtual juce::Colour lampOf(const Part& part) const { return part.lamp(); }   // for a lamp that a setting changes; then call `Desk::relight`
    virtual int targetAt(juce::Point<float>) const { return -1; }                 // a part of the picture that can be clicked, or -1
    virtual void press(Desk&, int) {}                                            // and what a click on it does
};

// A metal panel with its heading.
inline void paintPanel(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour lamp, float ruleRight) {
    station::paintPlate(g, station::cut(r, 16.0f));
    station::paintHeading(g, title, r.getX() + 16.0f, r.getY() + 24.0f, ruleRight, lamp);
}

class Desk {
public:
    Desk(juce::Component& window, const Patch& edited) : owner(window), patch(edited) {
        for (int i = 0; i < 2; ++i) {
            auto& button = switches[static_cast<std::size_t>(i)];
            button.setLookAndFeel(&partLook);
            button.setRadioGroupId(1);
            button.onClick = [this, i] { turnTo(i); };
            owner.addChildComponent(button);
        }
    }

    // The editor hands over each of its controls once.
    void add(const juce::String& key, juce::Component& control) { controls[key] = &control; }
    void add(const user_synth::Control& control, juce::Slider& slider) { add(control.key, control, slider); }
    template <typename Control> void add(const juce::String& key, const Control& control, juce::Slider& slider) {
        add(key, slider);
        const auto unit = unitOf(control);
        slider.textFromValueFunction = [unit](double value) { return valueText(unit, value); };
        slider.valueFromTextFunction = [unit, &slider](const juce::String& text) { return typedValue(unit, text, slider.getValue(), slider.getMinimum()); };
    }
    template <typename T> T& part(const juce::String& key) const { return dynamic_cast<T&>(*controls.at(key)); }

    // Puts a sound's page in the case. If that page leaves out controls, `voice` is a second one that has them, and the
    // header gets a "Sound / Voice" switch between the two.
    void show(std::unique_ptr<Page> sound, std::unique_ptr<Page> voice = nullptr) {
        page = nullptr;
        pages = {std::move(sound), std::move(voice)};
        turnTo(0);
    }
    int pageShown() const noexcept { return page == pages[1].get() ? 1 : 0; }
    // Shows one of the two pages. Controls that are on neither the page nor the foot are hidden until the other shows them.
    void turnTo(int index) {
        auto* next = pages[static_cast<std::size_t>(index)].get();
        if (next == nullptr || next == page) return;
        page = next;
        const std::array<std::pair<locale::Id, locale::Id>, 2> words{{{locale::Id::synthPageSound, locale::Id::synthPageSoundTip}, {locale::Id::synthPageVoice, locale::Id::synthPageVoiceTip}}};
        for (std::size_t i = 0; i < switches.size(); ++i) {
            switches[i].setButtonText(locale::tr(words[i].first));
            switches[i].setTooltip(locale::tr(words[i].second));
            switches[i].setToggleState(pages[i].get() == page, juce::dontSendNotification);
            switches[i].setVisible(pages[1] != nullptr);
        }
        for (auto& [key, control] : controls) control->setVisible(false);
        for (const auto& p : page->parts()) {
            auto& control = *controls.at(p.key);
            if (auto* slider = dynamic_cast<juce::Slider*>(&control)) {
                slider->getProperties().set("caption", p.caption);
                slider->setSliderStyle(p.kind == Kind::amount ? juce::Slider::LinearHorizontal
                                       : p.kind == Kind::bar ? juce::Slider::LinearVertical : juce::Slider::RotaryHorizontalVerticalDrag);
                if (p.kind != Kind::amount && p.kind != Kind::bar) slider->setRotaryParameters(firstAngle, lastAngle, true);
                slider->setLookAndFeel(p.kind == Kind::core ? static_cast<juce::LookAndFeel*>(&coreLook) : p.kind == Kind::knob ? static_cast<juce::LookAndFeel*>(&knobLook) : &partLook);
            } else {
                control.setLookAndFeel(&partLook);
            }
            control.setVisible(true);
            sleep(p.key, false);   // the other page's word; this one gives its own below
        }
        for (const char* key : {"name", "audition", "save", "status"}) {
            controls.at(key)->setLookAndFeel(&partLook);
            controls.at(key)->setVisible(true);
        }
        still.redrawNext();
        followTheme();
        resized();
        settingChanged();
        owner.repaint();
    }

    void followTheme() {
        partLook.follow();
        relight();
        auto& name = part<juce::TextEditor>("name");
        name.applyColourToAllText(PartLook::words());
        name.setTextToShowWhenEmpty("Preset name", PartLook::faint());
        part<juce::Label>("status").setColour(juce::Label::textColourId, ui::colours::text);
        owner.repaint();
    }
    void settingChanged() { page->follow(*this, patch); }
    // Gives every knob its lamp again. Not for a change of the knob's own value: a new colour rebuilds the box being typed in.
    void relight() {
        for (const auto& p : page->parts())
            if (auto* slider = dynamic_cast<juce::Slider*>(controls.at(p.key)); slider != nullptr && slider->findColour(juce::Slider::rotarySliderFillColourId) != page->lampOf(p))
                slider->setColour(juce::Slider::rotarySliderFillColourId, page->lampOf(p));
    }
    // Clicks on the picture itself, in window coordinates.
    int targetAt(juce::Point<float> at) const { return page->targetAt(at / board.scale); }
    void press(juce::Point<float> at) { if (const int target = targetAt(at); target >= 0) page->press(*this, target); }

    void resized() {
        board = DeskBoard::fit(owner.getLocalBounds());
        const float s = board.scale;
        const auto place = [&](const juce::String& key, juce::Rectangle<float> r) { controls.at(key)->setBounds(board.place(r.getX(), r.getY(), r.getWidth(), r.getHeight())); };
        for (const auto& p : page->parts()) {
            if (auto* slider = dynamic_cast<juce::Slider*>(controls.at(p.key))) {
                if (p.kind == Kind::amount) slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, juce::roundToInt(70.0f * s), juce::roundToInt(18.0f * s));
                else slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, juce::roundToInt(p.area.getWidth() * s), juce::roundToInt(20.0f * s));
                place(p.key, p.area);
                if (p.kind == Kind::core) slider->sendLookAndFeelChange();   // its lettering is as large as the knob it is in
                slider->updateText();
            } else {
                place(p.key, p.area);
            }
        }
        for (int i = 0; i < 2; ++i) switches[static_cast<std::size_t>(i)].setBounds(board.place(300.0f + 98.0f * static_cast<float>(i), 31.0f, 98.0f, 40.0f));
        place("name", {32.0f, 781.0f, 248.0f, 29.0f});
        place("status", {32.0f, 812.0f, 248.0f, 22.0f});
        place("audition", {1070.0f, 780.0f, 130.0f, 52.0f});
        place("save", {1208.0f, 780.0f, 130.0f, 52.0f});
        auto& name = part<juce::TextEditor>("name");
        name.applyFontToAllText(station::lettering(16.0f * s, false, 0.03f));
        name.setJustification(juce::Justification::centredLeft);
        name.setIndents(juce::roundToInt(8.0f * s), 0);
        part<juce::Label>("status").setFont(station::lettering(16.0f * s, false, 0.03f));
    }

    void paint(juce::Graphics& g) {
        still.draw(g, owner.getLocalBounds(), board, [this](juce::Graphics& into) { ++drawn; paintCase(into); page->paintStill(into); });
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(board.transform());
        page->paintLive(g);
    }

    // For a page's `follow`.
    void redraw(juce::Rectangle<float> r) { owner.repaint((r * board.scale).getSmallestIntegerContainer().expanded(1)); }
    // A control that changes nothing as things are set: grey, but still ready for use.
    void sleep(const juce::String& key, bool asleep) {
        auto& control = *controls.at(key);
        if (static_cast<bool>(control.getProperties()["asleep"]) == asleep) return;
        control.getProperties().set("asleep", asleep);
        for (auto* child : control.getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child)) {
                if (auto* box = dynamic_cast<juce::ComboBox*>(&control)) partLook.positionComboBoxText(*box, *label);
                else label->setColour(juce::Label::textColourId, station::KnobLook::valueColour(part<juce::Slider>(key)));
            }
        control.repaint();
    }
    // The angle at which a knob would point for `value`.
    float angleFor(const juce::String& key, double value) const {
        return firstAngle + static_cast<float>(part<juce::Slider>(key).valueToProportionOfLength(value)) * (lastAngle - firstAngle);
    }
    int stillsDrawn() const noexcept { return drawn; }

private:
    static constexpr float firstAngle = juce::MathConstants<float>::pi * 1.25f, lastAngle = juce::MathConstants<float>::pi * 2.75f;
    void paintCase(juce::Graphics& g) const {
        using namespace ui::colours;
        const auto black = juce::Colours::black;
        const bool night = station::darkTheme();
        g.fillAll(station::mixed(window, black, night ? 0.7f : 0.3f));
        station::paintPlate(g, station::cut({4.0f, 4.0f, DeskBoard::width - 8.0f, DeskBoard::height - 8.0f}, 30.0f), station::mixed(surface, hover, 0.1f), station::mixed(surface, black, night ? 0.38f : 0.14f));
        station::paintPlate(g, station::cut({16.0f, 14.0f, DeskBoard::width - 32.0f, 74.0f}, station::Corners{24.0f, 24.0f, 12.0f, 12.0f}));
        station::paintNameplate(g, "Alien Synth", page->name(), page->lamp(), DeskBoard::width * 0.5f);
        station::write(g, page->name().toUpperCase(), {DeskBoard::width * 0.5f - 150.0f, 63.0f, 300.0f, 20.0f}, 17.0f, station::readable(page->lamp(), station::plate()), juce::Justification::centred, false, 0.24f);
        station::write(g, "ALIEN STUDIO", {116.0f, 29.0f, 220.0f, 22.0f}, 19.0f, text, juce::Justification::centredLeft, false, 0.12f);
        station::write(g, "BUILT-IN SYNTH", {116.0f, 51.0f, 220.0f, 20.0f}, 16.0f, textDim, juce::Justification::centredLeft, false, 0.12f);
        station::paintPlate(g, station::cut({22.0f, 774.0f, 268.0f, 66.0f}, 12.0f));
    }
    juce::Component& owner;
    const Patch& patch;
    station::KnobLook knobLook;
    CoreLook coreLook;
    PartLook partLook;
    std::map<juce::String, juce::Component*> controls;
    std::array<std::unique_ptr<Page>, 2> pages;
    Page* page{};   // the one shown
    std::array<juce::TextButton, 2> switches;
    station::Board board;
    station::Picture still;
    int drawn{};
};
} // namespace alien::synthstation
