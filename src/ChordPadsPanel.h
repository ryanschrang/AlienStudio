#pragma once
// REQ-40 and REQ-33: the chord pads window. Seven pads play the chords of a key from the mouse or the number keys 1 to
// 7, and "keys play chords" makes one note from a MIDI controller or the typing keyboard play a whole chord. The pads
// only report what is pressed; the engine voices, strums and records the notes (LiveChords.h).
#include "ChordIdeas.h"
#include "LiveChords.h"
#include "StudioTheme.h"
#include "UiLocale.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>

namespace alien::chord_pads {

// What the window is set to. Kept for the session by its owner; never saved in a project.
struct State {
    int keyChoice{};     // 0: the project's key; 1 to 12: that major key from C; 13 to 24: that minor key
    bool keys{};         // one note from MIDI or the typing keyboard plays a chord (only while the window is open)
    bool sevenths{}, smooth{true};
    int strumMs{15}, humanize{20};
};
// The scale the chords come from.
inline ProjectMusicalScale scaleFor(const State& state, const ProjectMusicalScale& project) noexcept {
    if (state.keyChoice < 1 || state.keyChoice > 24) return music::chordScale(project);
    return {true, (state.keyChoice - 1) % 12, state.keyChoice > 12 ? ScaleType::naturalMinor : ScaleType::major};
}

class Panel final : public juce::Component, private juce::Timer {
public:
    struct Host {
        std::function<ProjectMusicalScale()> project;           // the project scale, defined or not
        std::function<void(const State&)> changed;              // a setting or the project key changed
        std::function<void(int note, float velocity)> pad;      // velocity 0 lifts the pad
        std::function<bool(int keyCode)> keyDown = juce::KeyPress::isKeyCurrentlyDown;
    };
    static constexpr int pads = 7;
    static constexpr float velocity = 0.8f;

    Panel(Host hostCalls, State& kept) : host(std::move(hostCalls)), state(kept) {
        using locale::Id;
        using locale::tr;
        key.addItem(tr(Id::chordPadsProjectKey), 1);
        for (int i = 0; i < 24; ++i)
            key.addItem(juce::String(timeline::chordRootName(i % 12)) + " " + tr(i < 12 ? Id::chordPadsMajor : Id::chordPadsMinor), i + 2);
        key.setSelectedId(std::clamp(state.keyChoice, 0, 24) + 1, juce::dontSendNotification);
        keys.setButtonText(tr(Id::chordPadsKeys));
        keys.setTooltip(tr(Id::chordPadsKeysTip));
        sevenths.setButtonText(tr(Id::chordPadsSevenths));
        smooth.setButtonText(tr(Id::chordPadsSmooth));
        smooth.setTooltip(tr(Id::chordPadsSmoothTip));
        keys.setToggleState(state.keys, juce::dontSendNotification);
        sevenths.setToggleState(state.sevenths, juce::dontSendNotification);
        smooth.setToggleState(state.smooth, juce::dontSendNotification);
        setUp(strum, strumLabel, Id::chordPadsStrum, music::LiveChords::maxStrumMs, state.strumMs, " ms");
        setUp(humanize, humanizeLabel, Id::chordPadsHumanize, 100, state.humanize, " %");
        keyLabel.setText(tr(Id::chordPadsKey), juce::dontSendNotification);
        hint.setText(tr(Id::chordPadsHint), juce::dontSendNotification);
        hint.setColour(juce::Label::textColourId, ui::colours::textDim);
        hint.setJustificationType(juce::Justification::topLeft);
        for (auto* component : std::initializer_list<juce::Component*>{&keyLabel, &key, &keys, &sevenths, &smooth, &hint})
            addAndMakeVisible(component);
        key.setTitle(tr(Id::chordPadsKey));
        for (int i = 0; i < pads; ++i) {
            auto& button = buttons[static_cast<std::size_t>(i)];
            button.onStateChange = [this, i] { update(i); };
            addAndMakeVisible(button);
        }
        key.onChange = [this] { releaseAll(); state.keyChoice = key.getSelectedId() - 1; apply(); };
        keys.onClick = [this] { state.keys = keys.getToggleState(); apply(); };
        sevenths.onClick = [this] { state.sevenths = sevenths.getToggleState(); apply(); };
        smooth.onClick = [this] { state.smooth = smooth.getToggleState(); apply(); };
        strum.onValueChange = [this] { state.strumMs = static_cast<int>(strum.getValue()); apply(); };
        humanize.onValueChange = [this] { state.humanize = static_cast<int>(humanize.getValue()); apply(); };
        setWantsKeyboardFocus(true);
        setSize(760, 330);
        apply();
        startTimerHz(4);
    }
    ~Panel() override {
        releaseAll();
        state.keys = false;   // no hidden chord mode once the window is gone
        if (host.changed) host.changed(state);
    }

    juce::String padText(int degree) const { return buttons[static_cast<std::size_t>(degree)].getButtonText(); }
    void press(int degree, bool down) {
        const auto i = static_cast<std::size_t>(degree);
        if (degree < 0 || degree >= pads || (held[i] >= 0) == down) return;
        if (down) {
            held[i] = music::padNote(shown, degree);
            host.pad(held[i], velocity);
        } else {
            host.pad(held[i], 0.0f);
            held[i] = -1;
        }
    }
    void releaseAll() { for (int i = 0; i < pads; ++i) press(i, false); }
    // Reads the project's key again and writes the pads.
    void refresh() {
        const auto scale = scaleFor(state, host.project ? host.project() : ProjectMusicalScale{});
        if (written && scale == shown && writtenSevenths == state.sevenths) return;
        releaseAll();
        shown = scale;
        written = true;
        writtenSevenths = state.sevenths;
        for (int i = 0; i < pads; ++i) {
            const int root = music::padNote(shown, i) % 12;
            const auto type = music::diatonicChordType(shown, root, state.sevenths);
            const auto symbol = juce::String(music::chordSymbol(root, type));
            auto& button = buttons[static_cast<std::size_t>(i)];
            button.setButtonText(symbol + "\n" + juce::String::fromUTF8(music::romanNumeral(i, type).c_str()) + "  [" + juce::String(i + 1) + "]");
            button.setTitle(symbol);
        }
        if (host.changed) host.changed(state);
    }

    bool keyStateChanged(bool) override {
        bool used = false;
        for (int i = 0; i < pads; ++i) {
            const bool down = host.keyDown && host.keyDown('1' + i);
            if (down != keyHeld[static_cast<std::size_t>(i)]) { keyHeld[static_cast<std::size_t>(i)] = down; press(i, down); used = true; }
        }
        return used;
    }
    // The number keys belong to the pads here, not to the app's shortcuts.
    bool keyPressed(const juce::KeyPress& pressed) override {
        const int code = pressed.getKeyCode();
        return !pressed.getModifiers().isAnyModifierKeyDown() && code >= '1' && code < '1' + pads;
    }
    void focusOfChildComponentChanged(FocusChangeType) override { if (!hasKeyboardFocus(true)) releaseAll(); }
    void visibilityChanged() override { if (!isVisible()) releaseAll(); }
    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }
    void resized() override {
        auto area = getLocalBounds().reduced(ui::space::lg);
        auto top = area.removeFromTop(28);
        keyLabel.setBounds(top.removeFromLeft(48));
        key.setBounds(top.removeFromLeft(190));
        top.removeFromLeft(ui::space::lg);
        sevenths.setBounds(top.removeFromLeft(150));
        smooth.setBounds(top.removeFromLeft(170));
        keys.setBounds(top);
        area.removeFromTop(ui::space::sm);
        auto row = area.removeFromTop(28);
        strumLabel.setBounds(row.removeFromLeft(100));
        strum.setBounds(row.removeFromLeft(250));
        row.removeFromLeft(ui::space::lg);
        humanizeLabel.setBounds(row.removeFromLeft(100));
        humanize.setBounds(row);
        area.removeFromTop(ui::space::md);
        auto padRow = area.removeFromTop(150);
        const int width = padRow.getWidth() / pads;
        for (auto& button : buttons) button.setBounds(padRow.removeFromLeft(width).reduced(3, 0));
        area.removeFromTop(ui::space::sm);
        hint.setBounds(area);
    }

private:
    void setUp(juce::Slider& slider, juce::Label& label, locale::Id name, int top, int value, const char* suffix) {
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setRange(0.0, top, 1.0);
        slider.setValue(value, juce::dontSendNotification);
        slider.setTextValueSuffix(suffix);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 60, 22);
        slider.setTitle(locale::tr(name));
        label.setText(locale::tr(name), juce::dontSendNotification);
        addAndMakeVisible(slider);
        addAndMakeVisible(label);
    }
    void update(int i) {
        auto& button = buttons[static_cast<std::size_t>(i)];
        if (button.isDown()) press(i, true);
        else if (!keyHeld[static_cast<std::size_t>(i)]) press(i, false);
    }
    void apply() {
        refresh();
        if (host.changed) host.changed(state);
    }
    void timerCallback() override { refresh(); }

    Host host;
    State& state;
    ProjectMusicalScale shown{};
    bool written{}, writtenSevenths{};
    juce::Label keyLabel, strumLabel, humanizeLabel, hint;
    juce::ComboBox key;
    juce::ToggleButton keys, sevenths, smooth;
    juce::Slider strum, humanize;
    std::array<juce::TextButton, pads> buttons;
    std::array<int, pads> held{-1, -1, -1, -1, -1, -1, -1};
    std::array<bool, pads> keyHeld{};
};

} // namespace alien::chord_pads
