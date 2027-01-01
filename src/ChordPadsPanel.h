#pragma once
// REQ-40 and REQ-33: the chord pads window. Seven pads play the chords of a key from the mouse or the number keys 1 to
// 7, and "keys play chords" makes one note from a MIDI controller or the typing keyboard play a whole chord. The pads
// only report what is pressed; the engine voices, strums and records the notes (LiveChords.h).
#include "ChordBank.h"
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
    std::optional<music::ChordBank> bank{};   // REQ-44: the pads' own chords; none plays the chords of the key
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
        juce::File bankFolder{};                              // REQ-44: where chord banks are kept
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
        bankLabel.setText(tr(Id::chordBankLabel), juce::dontSendNotification);
        banks.setTitle(tr(Id::chordBankLabel));
        banks.setTooltip(tr(Id::chordBankTip));
        saveBank.setButtonText(tr(Id::chordBankSave));
        openBanks.setButtonText(tr(Id::progressionFolderOpen));
        fillBanks({});
        banks.onChange = [this] {
            const int picked = banks.getSelectedId();
            if (picked == keyBankId) useKeyChords();
            else if (picked >= firstBankId && picked - firstBankId < listed.size()) loadBank(listed[picked - firstBankId]);
        };
        saveBank.onClick = [this] { saveCurrentBank(); };
        openBanks.onClick = [this] { if (host.bankFolder.createDirectory()) host.bankFolder.revealToUser(); };
        for (auto* component : std::initializer_list<juce::Component*>{&bankLabel, &banks, &saveBank, &openBanks, &bankStatus})
            addAndMakeVisible(component);
        for (int i = 0; i < pads; ++i) {
            auto& button = buttons[static_cast<std::size_t>(i)];
            button.onStateChange = [this, i] { update(i); };
            button.onMenu = [this, i] { showPadMenu(i); };
            addAndMakeVisible(button);
        }
        key.onChange = [this] { releaseAll(); state.keyChoice = key.getSelectedId() - 1; apply(); };
        keys.onClick = [this] { state.keys = keys.getToggleState(); apply(); };
        sevenths.onClick = [this] { state.sevenths = sevenths.getToggleState(); apply(); };
        smooth.onClick = [this] { state.smooth = smooth.getToggleState(); apply(); };
        strum.onValueChange = [this] { state.strumMs = static_cast<int>(strum.getValue()); apply(); };
        humanize.onValueChange = [this] { state.humanize = static_cast<int>(humanize.getValue()); apply(); };
        setWantsKeyboardFocus(true);
        setSize(760, 366);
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
            held[i] = state.bank ? degree : music::padNote(shown, degree);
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
        if (written && scale == shown && writtenSevenths == state.sevenths && writtenBank == state.bank) return;
        releaseAll();
        shown = scale;
        written = true;
        writtenSevenths = state.sevenths;
        writtenBank = state.bank;
        sevenths.setEnabled(!state.bank);   // a bank names its own chords
        const auto own = state.bank ? std::optional{music::bankInKey(*state.bank, shown)} : std::nullopt;
        for (int i = 0; i < pads; ++i) {
            const auto fixed = own ? own->chords[static_cast<std::size_t>(i)] : music::FixedChord{music::padNote(shown, i) % 12,
                music::diatonicChordType(shown, music::padNote(shown, i) % 12, state.sevenths)};
            const int root = fixed.root;
            const auto type = fixed.quality;
            const auto symbol = juce::String(music::chordSymbol(root, type));
            auto& button = buttons[static_cast<std::size_t>(i)];
            const auto numeral = own ? juce::String() : juce::String::fromUTF8(music::romanNumeral(i, type).c_str()) + "  ";
            button.setButtonText(symbol + "\n" + numeral + "[" + juce::String(i + 1) + "]");
            button.setTitle(symbol);
        }
        if (host.changed) host.changed(state);
    }

    // REQ-44: chord banks. Changing a pad starts a bank from the chords the pads show now.
    void setPadChord(int degree, int root, ChordType quality) {
        if (degree < 0 || degree >= pads || !timeline::validChordRoot(root) || !timeline::validChordQuality(quality)) return;
        releaseAll();
        auto next = state.bank ? music::bankInKey(*state.bank, shown) : music::bankOfKey(shown, state.sevenths);
        next.chords[static_cast<std::size_t>(degree)] = {root, quality};
        state.bank = next;
        fillBanks({});
        apply();
    }
    void useKeyChords() {
        releaseAll();
        state.bank.reset();
        fillBanks({});
        apply();
    }
    bool saveCurrentBank() {
        const auto bank = state.bank ? music::bankInKey(*state.bank, shown) : music::bankOfKey(shown, state.sevenths);
        const auto made = music::saveChordBank(host.bankFolder, bank);
        if (made != juce::File()) { state.bank = bank; fillBanks(made); apply(); }
        bankStatus.setText(made == juce::File() ? locale::tr(locale::Id::chordBankNotSaved)
                           : locale::tr(locale::Id::progressionSaved) + " " + made.getFileNameWithoutExtension(), juce::dontSendNotification);
        return made != juce::File();
    }
    bool loadBank(const juce::File& file) {
        const auto bank = music::loadChordBank(file);
        if (!bank) {
            bankStatus.setText(locale::tr(locale::Id::chordBankUnreadable), juce::dontSendNotification);
            fillBanks({});
            return false;
        }
        releaseAll();
        state.bank = *bank;
        fillBanks(file);
        apply();
        return true;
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
        area.removeFromTop(ui::space::sm);
        auto bankRow = area.removeFromTop(28);
        bankLabel.setBounds(bankRow.removeFromLeft(48));
        banks.setBounds(bankRow.removeFromLeft(250));
        bankRow.removeFromLeft(ui::space::sm);
        saveBank.setBounds(bankRow.removeFromLeft(110));
        bankRow.removeFromLeft(ui::space::sm);
        openBanks.setBounds(bankRow.removeFromLeft(190));
        bankRow.removeFromLeft(ui::space::sm);
        bankStatus.setBounds(bankRow);
        area.removeFromTop(ui::space::md);
        auto padRow = area.removeFromTop(150);
        const int width = padRow.getWidth() / pads;
        for (auto& button : buttons) button.setBounds(padRow.removeFromLeft(width).reduced(3, 0));
        area.removeFromTop(ui::space::sm);
        hint.setBounds(area);
    }

private:
    // A pad whose right click offers another chord instead of playing.
    struct PadButton final : juce::TextButton {
        std::function<void()> onMenu;
        void mouseDown(const juce::MouseEvent& event) override {
            if (event.mods.isPopupMenu()) { if (onMenu) onMenu(); }
            else juce::TextButton::mouseDown(event);
        }
    };
    static constexpr int keyBankId = 1, unsavedBankId = 2, firstBankId = 10;
    // Lists the saved banks and shows `chosen`, or what the pads hold.
    void fillBanks(const juce::File& chosen) {
        listed = music::savedChordBanks(host.bankFolder);
        banks.clear(juce::dontSendNotification);
        banks.addItem(locale::tr(locale::Id::chordBankKeyChords), keyBankId);
        if (state.bank) banks.addItem(locale::tr(locale::Id::chordBankUnsaved), unsavedBankId);
        for (int i = 0; i < listed.size() && i < 200; ++i) banks.addItem(listed[i].getFileNameWithoutExtension(), firstBankId + i);
        const int index = listed.indexOf(chosen);
        banks.setSelectedId(index >= 0 && index < 200 ? firstBankId + index : state.bank ? unsavedBankId : keyBankId, juce::dontSendNotification);
    }
    void showPadMenu(int degree) {
        juce::PopupMenu menu;
        for (int root = 0; root < 12; ++root) {
            juce::PopupMenu qualities;
            for (int q = 0; q < timeline::chordQualityCount; ++q)
                qualities.addItem(1 + root * 64 + q, juce::String(music::chordSymbol(root, static_cast<ChordType>(q))));
            menu.addSubMenu(timeline::chordRootName(root), qualities);
        }
        juce::Component::SafePointer<Panel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(buttons[static_cast<std::size_t>(degree)]),
                           [safe, degree](int picked) {
            if (safe != nullptr && picked > 0)
                safe->setPadChord(degree, (picked - 1) / 64, static_cast<ChordType>((picked - 1) % 64));
        });
    }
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
    std::optional<music::ChordBank> writtenBank{};
    juce::Label bankLabel, bankStatus;
    juce::ComboBox banks;
    juce::TextButton saveBank, openBanks;
    juce::Array<juce::File> listed;
    juce::Label keyLabel, strumLabel, humanizeLabel, hint;
    juce::ComboBox key;
    juce::ToggleButton keys, sevenths, smooth;
    juce::Slider strum, humanize;
    std::array<PadButton, pads> buttons;
    std::array<int, pads> held{-1, -1, -1, -1, -1, -1, -1};
    std::array<bool, pads> keyHeld{};
};

} // namespace alien::chord_pads
