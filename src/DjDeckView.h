#pragma once
// One deck of the DJ window (DJ-02 to DJ-07): transport, cues and loops, tone, effects, gain and faders.
#include "AudioImportFormats.h"
#include "DjControlRegistry.h"
#include "DjFxChain.h"
#include "DjHostAudio.h"
#include "DjKeyMatch.h"
#include "DjMidiTap.h"
#include "DjModuleLoader.h"
#include "DjRecorder.h"
#include "DjTrackDecoder.h"
#include "StudioTheme.h"
#include "WindowChrome.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::dj {

// What the window needs from the app.
struct DjPanelServices {
    ModuleLoader* module{};
    DjHostAudio* audio{};
    DjTrackDecoder* decoder{};
    // DJ-05: the deck effects, and how the window finds and loads hosted plugin effects (both owned by the app).
    DjFxChain* fx{};
    std::function<std::vector<juce::PluginDescription>()> hostedEffects;
    std::function<std::unique_ptr<juce::AudioProcessor>(const juce::PluginDescription&, juce::String&)> loadHosted;
    DjRecorder* recorder{};   // DJ-07
    // DJ-06: the studio's MIDI, where the mappings are saved, and how many MIDI devices are connected.
    MidiTap* midi{};
    juce::File controlsFile;
    std::function<int()> midiInputs;
};

// What a deck view needs from the window around it.
class DeckHost {
public:
    virtual ~DeckHost() = default;
    virtual void send(int type, int deck, double value, int index = 0) = 0;
    virtual const AlienDjState& state() const noexcept = 0;
    virtual const DjPanelServices& services() const noexcept = 0;
    virtual void setStatus(const juce::String& text) = 0;
    virtual void setupSlider(juce::Slider& slider, juce::Slider::SliderStyle style, double lo, double hi, double initial) = 0;
};

namespace detail {

// A button that reports being held down and let go.
class HoldButton final : public juce::TextButton {
public:
    using juce::TextButton::TextButton;
    std::function<void(bool)> onHold;
    std::function<void()> onRightClick;
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() && onRightClick) { onRightClick(); return; }
        juce::TextButton::mouseDown(e);
    }
private:
    void buttonStateChanged() override {
        if (const bool down = isDown(); down != held) { held = down; if (onHold) onHold(down); }
    }
    bool held{};
};

static juce::Colour padColour(int k) { return juce::Colour::fromHSV(static_cast<float>(k) / 8.0f, 0.55f, 0.95f, 1.0f); }

class Overview final : public juce::Component {
public:
    std::function<void(double)> onSeek;
    void setPeaks(std::vector<float> p) { peaks = std::move(p); repaint(); }
    // Hot cue positions as fractions (-1 where empty) and the loop's, drawn under the playhead.
    void setMarks(const std::array<double, ALIEN_DJ_HOT_CUES>& cues, double loopFrom, double loopTo, bool loopOn) {
        if (cues != hot || loopFrom != in || loopTo != out || loopOn != looping) { hot = cues; in = loopFrom; out = loopTo; looping = loopOn; repaint(); }
    }
    void setWarning(bool on) { if (on != warning) { warning = on; repaint(); } }
    void setPlayhead(double playFraction, double cueFraction) {
        if (playFraction != play || cueFraction != cue) { play = playFraction; cue = cueFraction; repaint(); }
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::inset);
        const int w = getWidth(), h = getHeight();
        g.setColour(ui::colours::accent.withAlpha(0.55f));
        for (int x = 0; x < w && !peaks.empty(); ++x) {
            const float p = peaks[std::min(peaks.size() - 1, static_cast<std::size_t>(x) * peaks.size() / static_cast<std::size_t>(w))];
            const float half = p * static_cast<float>(h) * 0.5f;
            g.drawVerticalLine(x, static_cast<float>(h) * 0.5f - half, static_cast<float>(h) * 0.5f + half);
        }
        if (in >= 0.0 && out > in) {
            g.setColour((looping ? ui::colours::accent : ui::colours::textDim).withAlpha(0.28f));
            g.fillRect(static_cast<int>(in * w), 0, std::max(1, static_cast<int>((out - in) * w)), h);
        }
        for (std::size_t k = 0; k < hot.size(); ++k) {
            if (hot[k] < 0.0) continue;
            g.setColour(padColour(static_cast<int>(k)));
            g.drawVerticalLine(static_cast<int>(hot[k] * w), 0.0f, static_cast<float>(h));
            g.fillRect(static_cast<int>(hot[k] * w), 0, 9, 11);
            g.setColour(juce::Colours::black);
            g.setFont(9.0f);
            g.drawText(juce::String(static_cast<int>(k) + 1), static_cast<int>(hot[k] * w), 0, 9, 11, juce::Justification::centred);
        }
        if (cue >= 0.0) { g.setColour(ui::colours::warning); g.drawVerticalLine(static_cast<int>(cue * w), 0.0f, static_cast<float>(h)); }
        g.setColour(ui::colours::text);
        g.drawVerticalLine(static_cast<int>(play * w), 0.0f, static_cast<float>(h));
        g.setColour(warning ? ui::colours::warning : ui::colours::line);
        g.drawRect(getLocalBounds(), warning ? 3 : 1);
    }
    void mouseDown(const juce::MouseEvent& e) override { seekTo(e); }
    void mouseDrag(const juce::MouseEvent& e) override { seekTo(e); }
private:
    void seekTo(const juce::MouseEvent& e) { if (onSeek && getWidth() > 0) onSeek(std::clamp(static_cast<double>(e.x) / getWidth(), 0.0, 1.0)); }
    std::vector<float> peaks;
    std::array<double, ALIEN_DJ_HOT_CUES> hot = [] { std::array<double, ALIEN_DJ_HOT_CUES> a{}; a.fill(-1.0); return a; }();
    double in{-1.0}, out{-1.0};
    bool looping{}, warning{};
    double play{}, cue{-1.0};
};

class DeckView final : public juce::Component, public juce::FileDragAndDropTarget {
public:
    DeckView(DeckHost& owner, int index) : panel(owner), deck(index) {
        name.setText(juce::String(index == 0 ? "Deck A" : "Deck B"), juce::dontSendNotification);
        name.setFont(juce::FontOptions(15.0f, juce::Font::bold));
        trackTitle.setText("No track loaded", juce::dontSendNotification);
        for (auto* label : {&name, &trackTitle, &time, &tempoText, &analysisText}) { label->setColour(juce::Label::textColourId, ui::colours::text); addAndMakeVisible(*label); }
        trackTitle.setColour(juce::Label::textColourId, ui::colours::textDim);
        analysisText.setColour(juce::Label::textColourId, ui::colours::textDim);
        time.setJustificationType(juce::Justification::centredRight);
        tempoText.setJustificationType(juce::Justification::centred);
        analysisText.setJustificationType(juce::Justification::centredLeft);
        tempoText.setText("+0.0%", juce::dontSendNotification);
        overview.onSeek = [this](double f) { panel.send(ALIEN_DJ_CMD_SEEK, deck, f); };
        addAndMakeVisible(overview);
        load.onClick = [this] { chooseFile(); };
        play.onClick = [this] { panel.send(ALIEN_DJ_CMD_PLAY, deck, panel.state().deck[deck].playing ? 0.0 : 1.0); };
        cue.onClick = [this] { panel.send(ALIEN_DJ_CMD_CUE, deck, 0.0); };
        keylock.setClickingTogglesState(true);
        keylock.setToggleState(true, juce::dontSendNotification);
        keylock.onClick = [this] { panel.send(ALIEN_DJ_CMD_KEYLOCK, deck, keylock.getToggleState() ? 1.0 : 0.0); };
        headphone.setClickingTogglesState(true);
        headphone.onClick = [this] { panel.send(ALIEN_DJ_CMD_CUE_SEND, deck, headphone.getToggleState() ? 1.0 : 0.0); };
        sync.setClickingTogglesState(true);
        sync.onClick = [this] { panel.send(ALIEN_DJ_CMD_SYNC, deck, sync.getToggleState() ? 1.0 : 0.0); };
        sync.setEnabled(false);
        for (auto* b : {&load, &play, &cue, &keylock, &headphone, &sync}) addAndMakeVisible(*b);
        panel.setupSlider(tempo, juce::Slider::LinearVertical, -16.0, 16.0, 0.0);
        tempo.setNumDecimalPlacesToDisplay(1);
        tempo.setInterceptsMouseClicks(true, false);
        tempo.onValueChange = [this] {
            panel.send(ALIEN_DJ_CMD_TEMPO, deck, tempo.getValue() / 100.0);
            tempoText.setText(juce::String(tempo.getValue() >= 0 ? "+" : "") + juce::String(tempo.getValue(), 1) + "%", juce::dontSendNotification);
        };
        panel.setupSlider(fader, juce::Slider::LinearVertical, 0.0, 1.0, 1.0);
        fader.onValueChange = [this] { panel.send(ALIEN_DJ_CMD_FADER, deck, fader.getValue()); };
        addAndMakeVisible(tempo);
        addAndMakeVisible(fader);
        panel.setupSlider(gain, juce::Slider::RotaryHorizontalVerticalDrag, -12.0, 12.0, 0.0);
        gain.setTooltip("Input gain, -12 to +12 dB. Double-click for 0.");
        gain.onValueChange = [this] { panel.send(ALIEN_DJ_CMD_TRIM_DB, deck, gain.getValue()); };
        addAndMakeVisible(gain);
        assign = index;   // deck A starts on the A side, deck B on the B side
        assignButton.setButtonText(assignName(assign));
        assignButton.setTooltip("Crossfader side: A, B, or through (the crossfader does not affect this deck)");
        assignButton.onClick = [this] {
            assign = (assign + 1) % 3;
            assignButton.setButtonText(assignName(assign));
            panel.send(ALIEN_DJ_CMD_XF_ASSIGN, deck, assign);
        };
        addAndMakeVisible(assignButton);
        for (int k = 0; k < ALIEN_DJ_HOT_CUES; ++k) {
            auto& pad = pads[static_cast<std::size_t>(k)];
            pad.setButtonText(juce::String(k + 1));
            pad.setTooltip("Set or jump to hot cue " + juce::String(k + 1) + ". To remove it, right-click, or press Clear first.");
            pad.onClick = [this, k] {
                const bool clear = clearCues.getToggleState() || juce::ModifierKeys::getCurrentModifiers().isShiftDown();
                clearCues.setToggleState(false, juce::dontSendNotification);
                panel.send(clear ? ALIEN_DJ_CMD_HOT_CUE_CLEAR : ALIEN_DJ_CMD_HOT_CUE, deck, 0.0, k);
            };
            pad.onRightClick = [this, k] { panel.send(ALIEN_DJ_CMD_HOT_CUE_CLEAR, deck, 0.0, k); };
            pad.setTriggeredOnMouseDown(true);   // a hot cue fires as it is pressed
            pad.onHold = [this, k](bool down) { if (!down) panel.send(ALIEN_DJ_CMD_HOT_CUE_RELEASE, deck, 0.0, k); };
            addAndMakeVisible(pad);
        }
        clearCues.setClickingTogglesState(true);
        clearCues.setColour(juce::TextButton::buttonOnColourId, ui::colours::danger);
        clearCues.setTooltip("Remove a hot cue: press this, then the pad");
        clearCues.onClick = [this] { if (clearCues.getToggleState()) panel.setStatus("Click a hot cue pad to remove it"); };
        addAndMakeVisible(clearCues);
        for (std::size_t k = 0; k < loopSizes.size(); ++k) {
            auto& b = loopSize[k];
            const int beats = loopSizes[k];
            b.setButtonText(juce::String(beats));
            b.setTooltip("Loop " + juce::String(beats) + (beats == 1 ? " beat" : " beats") + " from here; press again to leave");
            b.onClick = [this, beats] { panel.send(ALIEN_DJ_CMD_LOOP_BEATS, deck, static_cast<double>(beats)); };
            addAndMakeVisible(b);
        }
        keyDown.onClick = [this] { panel.send(ALIEN_DJ_CMD_KEY_SHIFT, deck, std::max(-6, panel.state().deck[deck].keyShift - 1)); };
        keyUp.onClick = [this] { panel.send(ALIEN_DJ_CMD_KEY_SHIFT, deck, std::min(6, panel.state().deck[deck].keyShift + 1)); };
        keyMatch.onClick = [this] { matchKey(); };
        keyDown.setTooltip("Down a semitone, at the same speed");
        keyUp.setTooltip("Up a semitone, at the same speed");
        keyMatch.setTooltip("Shift to a key that mixes with the other deck. Press again for the track's own key.");
        for (auto* b : {&keyDown, &keyUp, &keyMatch}) addAndMakeVisible(*b);
        rangeButton.setButtonText(juce::String::fromUTF8("\xc2\xb1") + "16%");
        rangeButton.setTooltip("Tempo slider range: 8, 16 or 50 percent");
        rangeButton.onClick = [this] {
            const float now = panel.state().deck[deck].tempoRange;
            panel.send(ALIEN_DJ_CMD_TEMPO_RANGE, deck, now < 0.1f ? 0.16 : now < 0.3f ? 0.5 : 0.08);
        };
        addAndMakeVisible(rangeButton);
        loopLabel.setColour(juce::Label::textColourId, ui::colours::textDim);
        addAndMakeVisible(loopLabel);
        const auto hold = [this](HoldButton& b, int type, double value, const juce::String& tip) {
            b.onHold = [this, type, value](bool down) { panel.send(type, deck, down ? value : 0.0); };
            b.setTooltip(tip);
            addAndMakeVisible(b);
        };
        hold(bendDown, ALIEN_DJ_CMD_BEND, -1.0, "Hold to drag the deck back (4 percent slower)");
        hold(bendUp, ALIEN_DJ_CMD_BEND, 1.0, "Hold to push the deck on (4 percent faster)");
        hold(brakeButton, ALIEN_DJ_CMD_BRAKE, 1.0, "Slows to a stop. With Slip on, hold and let go to carry on.");
        hold(reverseButton, ALIEN_DJ_CMD_REVERSE, 1.0, "Hold to play backwards");
        slipButton.setClickingTogglesState(true);
        slipButton.setTooltip("Slip: the track keeps time under loops, hot cues, brake and reverse, and letting go returns to it");
        slipButton.onClick = [this] { panel.send(ALIEN_DJ_CMD_SLIP, deck, slipButton.getToggleState()); };
        addAndMakeVisible(slipButton);
        for (std::size_t k = 0; k < rollSizes.size(); ++k)
            hold(roll[k], ALIEN_DJ_CMD_ROLL, rollSizes[k].second, "Hold for a loop roll of " + juce::String(rollSizes[k].first) + " beat");
        for (std::size_t k = 0; k < rollSizes.size(); ++k) roll[k].setButtonText(rollSizes[k].first);
        rollLabel.setColour(juce::Label::textColourId, ui::colours::textDim);
        addAndMakeVisible(rollLabel);
        loopInButton.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_IN, deck, 0.0); };
        loopOutButton.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_OUT, deck, 0.0); };
        reloop.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_TOGGLE, deck, 0.0); };
        loopHalf.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_RESIZE, deck, 0.5); };
        loopDouble.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_RESIZE, deck, 2.0); };
        jumpBack8.onClick = [this] { panel.send(ALIEN_DJ_CMD_BEAT_JUMP, deck, -8.0); };
        jumpBack4.onClick = [this] { panel.send(ALIEN_DJ_CMD_BEAT_JUMP, deck, -4.0); };
        jumpFwd4.onClick = [this] { panel.send(ALIEN_DJ_CMD_BEAT_JUMP, deck, 4.0); };
        jumpFwd8.onClick = [this] { panel.send(ALIEN_DJ_CMD_BEAT_JUMP, deck, 8.0); };
        for (auto* b : {&loopInButton, &loopOutButton, &reloop, &loopHalf, &loopDouble, &jumpBack8, &jumpBack4, &jumpFwd4, &jumpFwd8}) addAndMakeVisible(*b);
        static const char* const bands[3] = {"Low", "Mid", "High"};
        for (int k = 0; k < 3; ++k) {
            auto& slider = eq[static_cast<std::size_t>(k)];
            panel.setupSlider(slider, juce::Slider::LinearVertical, -26.0, 6.0, 0.0);
            addAndMakeVisible(slider);   // setupSlider parents to the panel; this deck's layout needs it here
            slider.onValueChange = [this, k] { panel.send(ALIEN_DJ_CMD_EQ_GAIN, deck, eq[static_cast<std::size_t>(k)].getValue(), k); };
            auto& button = kill[static_cast<std::size_t>(k)];
            button.setButtonText("Kill");
            button.setClickingTogglesState(true);
            button.setColour(juce::TextButton::buttonOnColourId, ui::colours::danger);
            button.onClick = [this, k] { panel.send(ALIEN_DJ_CMD_EQ_KILL, deck, kill[static_cast<std::size_t>(k)].getToggleState() ? 1.0 : 0.0, k); };
            auto& label = eqLabel[static_cast<std::size_t>(k)];
            label.setText(bands[k], juce::dontSendNotification);
            label.setJustificationType(juce::Justification::centred);
            label.setColour(juce::Label::textColourId, ui::colours::textDim);
            addAndMakeVisible(button); addAndMakeVisible(label);
        }
        panel.setupSlider(filter, juce::Slider::LinearHorizontal, -1.0, 1.0, 0.0);
        addAndMakeVisible(filter);
        filter.onValueChange = [this] { panel.send(ALIEN_DJ_CMD_FILTER, deck, filter.getValue()); };
        if (panel.services().fx) {
            for (int s = 0; s < DjFxChain::slots; ++s) {
                const auto i = static_cast<std::size_t>(s);
                fxChoose[i].setButtonText("Add effect...");
                fxChoose[i].onClick = [this, s] { chooseEffect(s); };
                fxBypass[i].setButtonText("On");
                fxBypass[i].setClickingTogglesState(true);
                fxBypass[i].setToggleState(true, juce::dontSendNotification);
                fxBypass[i].onClick = [this, s] {
                    const bool on = fxBypass[static_cast<std::size_t>(s)].getToggleState();
                    panel.services().fx->setBypass(deck, s, !on);
                    fxBypass[static_cast<std::size_t>(s)].setButtonText(on ? "On" : "Off");
                };
                fxEdit[i].setButtonText("Edit");
                fxEdit[i].onClick = [this, s] { openEditor(s); };
                panel.setupSlider(fxWet[i], juce::Slider::LinearHorizontal, 0.0, 1.0, 1.0);
                fxWet[i].setTooltip("Dry/wet");
                fxWet[i].onValueChange = [this, s] { panel.services().fx->setWet(deck, s, static_cast<float>(fxWet[static_cast<std::size_t>(s)].getValue())); };
                for (auto* c : std::initializer_list<juce::Component*>{&fxChoose[i], &fxBypass[i], &fxEdit[i], &fxWet[i]}) addAndMakeVisible(*c);
            }
            fxLabel.setColour(juce::Label::textColourId, ui::colours::textDim);
            addAndMakeVisible(fxLabel);
        }
        for (auto* label : {&tempoLabel, &faderLabel, &wetLabel, &gainLabel}) label->setJustificationType(juce::Justification::centred);
        for (auto* label : {&tempoLabel, &faderLabel, &gainLabel}) { label->setColour(juce::Label::textColourId, ui::colours::textDim); addAndMakeVisible(*label); }
        if (panel.services().fx) { wetLabel.setColour(juce::Label::textColourId, ui::colours::textDim); addAndMakeVisible(wetLabel); }
        for (auto* label : {&jumpLabel, &filterLabel}) { label->setColour(juce::Label::textColourId, ui::colours::textDim); addAndMakeVisible(*label); }
    }
    void resized() override {
        auto area = getLocalBounds().reduced(8);
        auto head = area.removeFromTop(24);
        name.setBounds(head.removeFromLeft(70));
        time.setBounds(head.removeFromRight(200));
        trackTitle.setBounds(head);
        area.removeFromTop(4);
        overview.setBounds(area.removeFromTop(86));
        auto analysisRow = area.removeFromTop(22);
        keyMatch.setBounds(analysisRow.removeFromRight(64).reduced(2, 0));
        keyUp.setBounds(analysisRow.removeFromRight(44).reduced(2, 0));
        keyDown.setBounds(analysisRow.removeFromRight(44).reduced(2, 0));
        analysisText.setBounds(analysisRow);
        phaseBar = area.removeFromTop(10).reduced(0, 2);
        area.removeFromTop(4);
        auto faders = area.removeFromRight(150);
        meterRect = faders.removeFromRight(12).withTrimmedTop(84).withTrimmedBottom(24);
        faders.removeFromRight(4);
        auto tempoColumn = faders.removeFromLeft(60);
        tempoLabel.setBounds(tempoColumn.removeFromTop(18));
        tempoText.setBounds(tempoColumn.removeFromBottom(20));
        rangeButton.setBounds(tempoColumn.removeFromBottom(22).reduced(4, 1));
        tempo.setBounds(tempoColumn);
        gainLabel.setBounds(faders.removeFromTop(18));
        gain.setBounds(faders.removeFromTop(48));
        faderLabel.setBounds(faders.removeFromTop(18));
        assignButton.setBounds(faders.removeFromBottom(20).reduced(6, 0));
        fader.setBounds(faders.reduced(14, 0));
        area.removeFromRight(8);
        auto row1 = area.removeFromTop(34);
        const int w = row1.getWidth() / 3;
        load.setBounds(row1.removeFromLeft(w).reduced(2));
        play.setBounds(row1.removeFromLeft(w).reduced(2));
        cue.setBounds(row1.reduced(2));
        area.removeFromTop(6);
        auto row2 = area.removeFromTop(34);
        keylock.setBounds(row2.removeFromLeft(row2.getWidth() / 3).reduced(2));
        sync.setBounds(row2.removeFromLeft(row2.getWidth() / 2).reduced(2));
        headphone.setBounds(row2.reduced(2));
        area.removeFromTop(6);
        auto padRow = area.removeFromTop(30);
        const int pw = (padRow.getWidth() - 56) / ALIEN_DJ_HOT_CUES;
        clearCues.setBounds(padRow.removeFromRight(56).reduced(2));
        for (auto& pad : pads) pad.setBounds(padRow.removeFromLeft(pw).reduced(2));
        area.removeFromTop(4);
        auto sizeRow = area.removeFromTop(30);
        loopLabel.setBounds(sizeRow.removeFromLeft(sizeRow.getWidth() / 6));
        const int sw = sizeRow.getWidth() / static_cast<int>(loopSizes.size());
        for (auto& b : loopSize) b.setBounds(sizeRow.removeFromLeft(sw).reduced(2));
        area.removeFromTop(4);
        auto loopRow = area.removeFromTop(30);
        const int lw = loopRow.getWidth() / 5;
        for (auto* b : {&loopInButton, &loopOutButton, &reloop, &loopHalf}) b->setBounds(loopRow.removeFromLeft(lw).reduced(2));
        loopDouble.setBounds(loopRow.reduced(2));
        area.removeFromTop(4);
        auto rollRow = area.removeFromTop(30);
        rollLabel.setBounds(rollRow.removeFromLeft(rollRow.getWidth() / 6));
        const int rw = rollRow.getWidth() / static_cast<int>(rollSizes.size());
        for (auto& b : roll) b.setBounds(rollRow.removeFromLeft(rw).reduced(2));
        area.removeFromTop(4);
        auto performRow = area.removeFromTop(30);
        const int performWidth = performRow.getWidth() / 5;
        for (juce::Button* b : {static_cast<juce::Button*>(&bendDown), static_cast<juce::Button*>(&bendUp), static_cast<juce::Button*>(&slipButton),
                                static_cast<juce::Button*>(&brakeButton), static_cast<juce::Button*>(&reverseButton)})
            b->setBounds(performRow.removeFromLeft(performWidth).reduced(2));
        area.removeFromTop(4);
        auto jumpRow = area.removeFromTop(28);
        jumpLabel.setBounds(jumpRow.removeFromLeft(jumpRow.getWidth() / 3));
        const int jw = jumpRow.getWidth() / 4;
        for (auto* b : {&jumpBack8, &jumpBack4, &jumpFwd4}) b->setBounds(jumpRow.removeFromLeft(jw).reduced(2));
        jumpFwd8.setBounds(jumpRow.reduced(2));
        area.removeFromTop(6);
        if (panel.services().fx) {
            auto fxArea = area.removeFromBottom(22 + DjFxChain::slots * 28);
            auto fxHead = fxArea.removeFromTop(22);
            fxHead.removeFromRight(46);   // above the Edit buttons
            wetLabel.setBounds(fxHead.removeFromRight(110));
            fxLabel.setBounds(fxHead);
            for (int s = 0; s < DjFxChain::slots; ++s) {
                const auto i = static_cast<std::size_t>(s);
                auto row = fxArea.removeFromTop(28).reduced(0, 1);
                fxEdit[i].setBounds(row.removeFromRight(46).reduced(2, 0));
                fxWet[i].setBounds(row.removeFromRight(110));
                fxBypass[i].setBounds(row.removeFromRight(46).reduced(2, 0));
                fxChoose[i].setBounds(row.reduced(2, 0));
            }
        }
        // Tone: three EQ columns (label, slider, kill) and the filter along the bottom.
        auto filterRow = area.removeFromBottom(24);
        filterLabel.setBounds(filterRow.removeFromLeft(50));
        filter.setBounds(filterRow);
        const int ew = area.getWidth() / 3;
        for (int k = 0; k < 3; ++k) {
            auto column = area.removeFromLeft(ew).reduced(4, 0);
            eqLabel[static_cast<std::size_t>(k)].setBounds(column.removeFromTop(16));
            kill[static_cast<std::size_t>(k)].setBounds(column.removeFromBottom(24).reduced(8, 0));
            eq[static_cast<std::size_t>(k)].setBounds(column);
        }
    }
    void paint(juce::Graphics& g) override {
        g.setColour(ui::colours::surface);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 6.0f);
        if (phase >= 0.0) {   // where the playhead is in its beat (the marker), and where the other deck's beat is (the line)
            g.setColour(ui::colours::inset);
            g.fillRect(phaseBar);
            g.setColour(phaseLocked ? ui::colours::accent : ui::colours::warning);
            const auto w = static_cast<float>(phaseBar.getWidth());
            g.fillRect(juce::Rectangle<float>(static_cast<float>(phaseBar.getX()) + static_cast<float>(phase) * w - 2.0f, static_cast<float>(phaseBar.getY()), 4.0f, static_cast<float>(phaseBar.getHeight())));
            if (sync.getToggleState() && std::abs(phaseError) > 0.001) {
                g.setColour(ui::colours::textDim);
                const auto at = static_cast<float>(phaseBar.getX()) + static_cast<float>(std::clamp(phase + phaseError, 0.0, 1.0)) * w;
                g.drawVerticalLine(static_cast<int>(at), static_cast<float>(phaseBar.getY()), static_cast<float>(phaseBar.getBottom()));
            }
        }
        g.setColour(ui::colours::inset);   // the deck's level, after EQ, effects and gain
        g.fillRect(meterRect);
        const int lit = static_cast<int>(static_cast<float>(meterRect.getHeight()) * std::min(1.0f, level));
        g.setColour(level >= 0.98f ? ui::colours::danger : ui::colours::accent);
        g.fillRect(meterRect.withTop(meterRect.getBottom() - lit));
        g.setColour(ui::colours::line);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 6.0f, 1.0f);
    }
    ~DeckView() override { for (auto& w : fxEditors) w.reset(); }
    // DJ-06
    void registerControls(controls::Registry& r) {
        const auto button = [&](const char* id, juce::Button& b) { r.button(id, deck, b); };
        button("play", play); button("cue", cue); button("sync", sync); button("keylock", keylock);
        button("headphones", headphone); button("slip", slipButton); button("match", keyMatch);
        button("keydown", keyDown); button("keyup", keyUp); button("range", rangeButton); button("assign", assignButton);
        for (std::size_t k = 0; k < pads.size(); ++k) r.pad("hotcue" + std::to_string(k + 1), deck, pads[k]);
        for (std::size_t k = 0; k < loopSizes.size(); ++k) r.button("loop" + std::to_string(loopSizes[k]), deck, loopSize[k]);
        button("loopin", loopInButton); button("loopout", loopOutButton); button("reloop", reloop);
        button("loophalf", loopHalf); button("loopdouble", loopDouble);
        button("jumpback8", jumpBack8); button("jumpback4", jumpBack4); button("jumpfwd4", jumpFwd4); button("jumpfwd8", jumpFwd8);
        for (std::size_t k = 0; k < roll.size(); ++k) r.hold("roll" + std::to_string(k + 1), deck, roll[k]);
        r.hold("benddown", deck, bendDown); r.hold("bendup", deck, bendUp);
        r.hold("brake", deck, brakeButton); r.hold("reverse", deck, reverseButton);
        static const char* const bands[3] = {"low", "mid", "high"};
        for (std::size_t k = 0; k < eq.size(); ++k) {
            r.slider(std::string("eq") + bands[k], deck, eq[k]);
            r.button(std::string("kill") + bands[k], deck, kill[k]);
        }
        r.slider("filter", deck, filter); r.slider("gain", deck, gain); r.slider("volume", deck, fader); r.slider("tempo", deck, tempo);
        if (panel.services().fx)
            for (int s = 0; s < DjFxChain::slots; ++s) {
                const auto i = static_cast<std::size_t>(s);
                r.slider("wet" + std::to_string(s + 1), deck, fxWet[i]);
                r.button("fx" + std::to_string(s + 1), deck, fxBypass[i]);
            }
    }

    void chooseEffect(int slot) {
        auto* fx = panel.services().fx;
        if (!fx) return;
        juce::PopupMenu menu, plugins;
        const auto hosted = panel.services().hostedEffects ? panel.services().hostedEffects() : std::vector<juce::PluginDescription>{};
        menu.addItem(1, "No effect", fx->info(deck, slot).loaded);
        menu.addSeparator();
        menu.addSectionHeader("Alien Studio effects");
        for (std::size_t k = 0; k < stock::catalog.size(); ++k) {
            if (juce::String(stock::catalog[k].id) == "external") continue;   // outboard hardware has no place on a deck
            menu.addItem(100 + static_cast<int>(k), stock::catalog[k].name);
        }
        for (std::size_t k = 0; k < hosted.size(); ++k) plugins.addItem(1000 + static_cast<int>(k), hosted[k].name + "  (" + hosted[k].manufacturerName + ")");
        if (plugins.getNumItems() == 0) plugins.addItem(999, "Scan plugins in the Plugins view first", false);
        menu.addSubMenu("Plugins", plugins);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&fxChoose[static_cast<std::size_t>(slot)]), [this, slot, hosted](int result) {
            if (result == 0) return;
            closeEditor(slot);
            juce::String error;
            if (result == 1) panel.services().fx->clear(deck, slot);
            else if (result >= 1000) {
                const auto index = static_cast<std::size_t>(result - 1000);
                if (index < hosted.size() && panel.services().loadHosted) {
                    if (auto processor = panel.services().loadHosted(hosted[index], error)) panel.services().fx->set(deck, slot, std::move(processor), hosted[index].name, error);
                } else error = "Plugins cannot be loaded here";
            } else if (result >= 100) panel.services().fx->setStock(deck, slot, stock::catalog[static_cast<std::size_t>(result - 100)].id, error);
            const auto i = static_cast<std::size_t>(slot);
            fxBypass[i].setToggleState(true, juce::dontSendNotification); fxBypass[i].setButtonText("On");
            fxWet[i].setValue(1.0, juce::dontSendNotification);
            if (error.isNotEmpty()) panel.setStatus(error);
        });
    }
    void closeEditor(int slot) { fxEditors[static_cast<std::size_t>(slot)].reset(); }
    void openEditor(int slot) {
        auto& window = fxEditors[static_cast<std::size_t>(slot)];
        if (window) { window->setVisible(true); window->toFront(true); return; }
        if (auto* processor = panel.services().fx->processor(deck, slot))
            window = std::make_unique<EditorWindow>(panel.services().fx->info(deck, slot).name + " (deck " + juce::String(deck + 1) + ")", *processor);
    }
    void refreshEffects(const AlienDjDeckState& d) {
        if (!panel.services().fx) return;
        panel.services().fx->setTempo(deck, d.hasGrid && d.bpm > 0.0 ? d.bpm * (1.0 + d.tempo) : 0.0);
        for (int s = 0; s < DjFxChain::slots; ++s) {
            const auto i = static_cast<std::size_t>(s);
            const auto info = panel.services().fx->info(deck, s);
            if (fxWasLoaded[i] && !info.loaded) closeEditor(s);
            fxWasLoaded[i] = info.loaded;
            juce::String text = !info.loaded ? juce::String("Add effect...") : info.faulted ? info.name + " - switched off: " + info.fault : info.name;
            if (fxChoose[i].getButtonText() != text) fxChoose[i].setButtonText(text);
            fxChoose[i].setColour(juce::TextButton::textColourOffId, info.faulted ? ui::colours::danger : ui::colours::text);
            fxBypass[i].setEnabled(info.loaded && !info.faulted); fxWet[i].setEnabled(info.loaded && !info.faulted);
            fxEdit[i].setEnabled(info.loaded && !info.faulted);
        }
    }
    void refresh(const AlienDjState& s) {
        const auto& d = s.deck[deck];
        refreshEffects(d);
        if (d.peak != level) { level = d.peak; repaint(meterRect); }
        const bool loaded = d.loaded != 0;
        trackTitle.setText(loaded ? juce::String::fromUTF8(d.title) : juce::String("No track loaded"), juce::dontSendNotification);
        play.setButtonText(d.playing ? "Pause" : "Play");
        const double rate = d.sampleRate > 0.0 ? d.sampleRate : 1.0;
        const double left = std::max(0.0, d.lengthFrames - d.positionFrames) / rate;
        time.setText(loaded ? formatTime(d.positionFrames / rate) + " / " + formatTime(d.lengthFrames / rate) + "   -" + formatTime(left) : juce::String(), juce::dontSendNotification);
        // The waveform's border flashes in the last 30 seconds of a playing track.
        overview.setWarning(loaded && d.playing && left < 30.0 && (juce::Time::getMillisecondCounter() / 500) % 2 == 0);
        const double range = d.tempoRange > 0.0f ? d.tempoRange : 0.16;
        if (std::abs(tempo.getMaximum() - range * 100.0) > 0.01) {
            tempo.setRange(-range * 100.0, range * 100.0, 0.0);
            tempo.setValue(d.tempo * 100.0, juce::dontSendNotification);
            const double pct = d.tempo * 100.0;
            tempoText.setText(juce::String(pct >= 0 ? "+" : "") + juce::String(pct, 1) + "%", juce::dontSendNotification);
            rangeButton.setButtonText(juce::String::fromUTF8("\xc2\xb1") + juce::String(juce::roundToInt(range * 100.0)) + "%");
        }
        overview.setPlayhead(d.lengthFrames > 0.0 ? d.positionFrames / d.lengthFrames : 0.0,
                             loaded && d.lengthFrames > 0.0 && d.cuePointFrames > 0.0 ? d.cuePointFrames / d.lengthFrames : -1.0);
        play.setEnabled(loaded); cue.setEnabled(loaded);
        if (d.lengthFrames > 0.0) {
            std::array<double, ALIEN_DJ_HOT_CUES> cues{};
            for (std::size_t k = 0; k < cues.size(); ++k) cues[k] = d.hotCueFrames[k] >= 0.0 ? d.hotCueFrames[k] / d.lengthFrames : -1.0;
            overview.setMarks(cues, d.loopInFrames >= 0.0 ? d.loopInFrames / d.lengthFrames : -1.0,
                              d.loopOutFrames >= 0.0 ? d.loopOutFrames / d.lengthFrames : -1.0, d.loopActive != 0);
        } else {
            std::array<double, ALIEN_DJ_HOT_CUES> none{}; none.fill(-1.0);
            overview.setMarks(none, -1.0, -1.0, false);
        }
        for (std::size_t k = 0; k < pads.size(); ++k) {
            const bool set = d.hotCueFrames[k] >= 0.0;
            pads[k].setColour(juce::TextButton::buttonColourId, set ? padColour(static_cast<int>(k)).withAlpha(0.8f) : ui::colours::control);
            pads[k].setColour(juce::TextButton::textColourOffId, set ? juce::Colours::black : ui::colours::textDim);
            pads[k].setEnabled(loaded);
        }
        clearCues.setEnabled(loaded && std::any_of(std::begin(d.hotCueFrames), std::end(d.hotCueFrames), [](double f) { return f >= 0.0; }));
        if (!clearCues.isEnabled()) clearCues.setToggleState(false, juce::dontSendNotification);
        reloop.setButtonText(d.loopActive ? "Exit" : "Reloop");
        reloop.setColour(juce::TextButton::buttonColourId, d.loopActive ? ui::colours::accent : ui::colours::control);
        for (auto* b : {&loopInButton, &loopOutButton, &reloop, &loopHalf, &loopDouble, &jumpBack8, &jumpBack4, &jumpFwd4, &jumpFwd8, &keyDown, &keyUp}) b->setEnabled(loaded);
        slipButton.setToggleState(d.slip != 0, juce::dontSendNotification);
        for (juce::Button* b : {static_cast<juce::Button*>(&bendDown), static_cast<juce::Button*>(&bendUp),
                                static_cast<juce::Button*>(&brakeButton), static_cast<juce::Button*>(&reverseButton)}) b->setEnabled(loaded);
        for (auto& b : roll) b.setEnabled(loaded);
        keyMatch.setEnabled(loaded && d.key >= 0);
        const double beat = d.hasGrid && d.bpm > 0.0 ? rate * 60.0 / d.bpm : rate * 0.5;
        for (std::size_t k = 0; k < loopSizes.size(); ++k) {
            const bool active = d.loopActive && std::abs((d.loopOutFrames - d.loopInFrames) - loopSizes[k] * beat) < 1.5;
            loopSize[k].setEnabled(loaded);
            loopSize[k].setColour(juce::TextButton::buttonColourId, active ? ui::colours::accent : ui::colours::control);
        }
        sync.setEnabled(d.hasGrid != 0);
        if (sync.getToggleState() != (d.synced != 0)) sync.setToggleState(d.synced != 0, juce::dontSendNotification);
        if (d.synced) {   // the slider shows the tempo sync chose
            const double pct = d.tempo * 100.0;
            tempo.setValue(pct, juce::dontSendNotification);
            tempoText.setText(juce::String(pct >= 0 ? "+" : "") + juce::String(pct, 1) + "%", juce::dontSendNotification);
        }
        juce::String text = d.hasGrid ? juce::String(d.bpm, 2) + " BPM" : (loaded ? juce::String("No beat grid") : juce::String());
        if (d.hasGrid && std::abs(d.tempo) > 0.0005) text += "  (" + juce::String(d.bpm * (1.0 + d.tempo), 1) + ")";
        const auto key = keyName(transposeKey(d.key, d.keyShift));
        if (key.isNotEmpty()) text += "    " + key;
        if (d.keyShift != 0) text += "  (" + juce::String(d.keyShift > 0 ? "+" : "") + juce::String(d.keyShift) + " st)";
        analysisText.setText(text, juce::dontSendNotification);
        const double newPhase = d.hasGrid ? d.beatPhase : -1.0;
        if (newPhase != phase || (d.phaseLocked != 0) != phaseLocked) { phase = newPhase; phaseLocked = d.phaseLocked != 0; repaint(phaseBar.expanded(4)); }
        phaseError = d.phaseError;
    }
    void showOverview() {
        std::vector<float> peaks(ALIEN_DJ_OVERVIEW_BINS);
        const int n = panel.services().module->api().overview(panel.services().module->instance(), deck, peaks.data(), ALIEN_DJ_OVERVIEW_BINS);
        peaks.resize(static_cast<std::size_t>(std::max(0, n)));
        overview.setPeaks(std::move(peaks));
    }
    void loadFile(const juce::File& file) {
        panel.setStatus("Loading " + file.getFileName() + "...");
        juce::Component::SafePointer<DeckView> safe(this);
        const double rate = panel.services().audio->sampleRate();
        panel.services().decoder->load(*panel.services().module, deck, file, rate, [safe](bool ok, juce::String message) {
            if (!safe) return;
            if (ok) { safe->showOverview(); safe->panel.setStatus({}); }
            else safe->panel.setStatus(message);
        });
    }
    bool isInterestedInFileDrag(const juce::StringArray& files) override {
        for (const auto& f : files) if (audio_import::isSupportedFile(juce::File(f))) return true;
        return false;
    }
    void filesDropped(const juce::StringArray& files, int, int) override {
        for (const auto& f : files) if (audio_import::isSupportedFile(juce::File(f))) { loadFile(juce::File(f)); return; }
    }

private:
    void matchKey() {
        const auto& s = panel.state();
        const auto& mine = s.deck[deck];
        const auto& other = s.deck[1 - deck];
        int shift = 0;
        if (mine.keyShift != 0) { panel.send(ALIEN_DJ_CMD_KEY_SHIFT, deck, 0.0); return; }
        if (!other.loaded || !matchShift(mine.key, transposeKey(other.key, other.keyShift), shift)) {
            panel.setStatus("The other deck has no key to match");
            return;
        }
        if (shift == 0) panel.setStatus("These keys already mix");
        else panel.send(ALIEN_DJ_CMD_KEY_SHIFT, deck, shift);
    }
    // Name and Camelot code (8A is A minor, 8B is C major) for root + 12 if minor.
    static juce::String keyName(int key) {
        if (key < 0 || key > 23) return {};
        static const char* const names[12] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
        static const int majorCamelot[12] = {8, 3, 10, 5, 12, 7, 2, 9, 4, 11, 6, 1};
        const bool minor = key >= 12;
        const int root = key % 12;
        const int number = minor ? majorCamelot[(root + 3) % 12] : majorCamelot[root];
        return juce::String(names[root]) + (minor ? " minor" : " major") + "  " + juce::String(number) + (minor ? "A" : "B");
    }
    static juce::String formatTime(double seconds) {
        const int total = static_cast<int>(std::max(0.0, seconds));
        return juce::String(total / 60) + ":" + juce::String(total % 60).paddedLeft('0', 2);
    }
    void chooseFile() {
        chooser = std::make_unique<juce::FileChooser>("Load a track on " + name.getText(), juce::File{}, audio_import::wildcard);
        juce::Component::SafePointer<DeckView> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& c) {
            if (safe && c.getResult().existsAsFile()) safe->loadFile(c.getResult());
        });
    }
    DeckHost& panel;
    int deck;
    juce::Label name, trackTitle, time, tempoText, analysisText;
    Overview overview;
    juce::TextButton load{"Load..."}, play{"Play"}, cue{"Cue"};
    juce::TextButton keylock{"Keylock"}, headphone{"Headphones"}, sync{"Sync"};
    std::array<HoldButton, ALIEN_DJ_HOT_CUES> pads;
    juce::TextButton clearCues{"Clear"};
    static constexpr std::array<int, 5> loopSizes{1, 2, 4, 8, 16};
    std::array<juce::TextButton, 5> loopSize;
    juce::Label loopLabel{{}, "Loop beats"};
    HoldButton bendDown{"Bend -"}, bendUp{"Bend +"}, brakeButton{"Brake"}, reverseButton{"Reverse"};
    juce::TextButton slipButton{"Slip"};
    static constexpr std::array<std::pair<const char*, double>, 5> rollSizes{{{"1/8", 0.125}, {"1/4", 0.25}, {"1/2", 0.5}, {"1", 1.0}, {"2", 2.0}}};
    std::array<HoldButton, 5> roll;
    juce::Label rollLabel{{}, "Roll"};
    juce::TextButton keyDown{"Key -"}, keyUp{"Key +"}, keyMatch{"Match"}, rangeButton;
    juce::TextButton loopInButton{"In"}, loopOutButton{"Out"}, reloop{"Reloop"}, loopHalf{"1/2"}, loopDouble{"x2"};
    juce::TextButton jumpBack8{"-8"}, jumpBack4{"-4"}, jumpFwd4{"+4"}, jumpFwd8{"+8"};
    juce::Label jumpLabel{{}, "Beat jump"}, filterLabel{{}, "Filter"};
    juce::Label tempoLabel{{}, "Tempo"}, faderLabel{{}, "Volume"}, wetLabel{{}, "Dry/wet"}, gainLabel{{}, "Gain"};
    juce::Slider gain;
    juce::TextButton assignButton;
    int assign{};
    float level{};
    juce::Rectangle<int> meterRect;
    static juce::String assignName(int side) { return side == 0 ? "X-F A" : side == 1 ? "X-F B" : "Thru"; }
    std::array<juce::Slider, 3> eq;
    std::array<juce::TextButton, 3> kill;
    std::array<juce::Label, 3> eqLabel;
    juce::Slider filter;
    juce::Rectangle<int> eqArea;
    // DJ-05: three effect slots per deck.
    class EditorWindow final : public juce::DocumentWindow {
    public:
        EditorWindow(const juce::String& name, juce::AudioProcessor& processor)
            : juce::DocumentWindow(name, ui::colours::surface, juce::DocumentWindow::closeButton) {
            juce::AudioProcessorEditor* editor = processor.hasEditor() ? processor.createEditorAndMakeActive() : nullptr;
            if (!editor) editor = new juce::GenericAudioProcessorEditor(processor);
            setUsingNativeTitleBar(true);
            setContentOwned(editor, true);
            setResizable(false, false);
            centreWithSize(getWidth(), getHeight());
            setVisible(true);
            ui::applyBrandTitleBar(*this);
        }
        void closeButtonPressed() override { setVisible(false); }
    };
    std::array<juce::TextButton, DjFxChain::slots> fxChoose, fxBypass, fxEdit;
    std::array<juce::Slider, DjFxChain::slots> fxWet;
    std::array<std::unique_ptr<EditorWindow>, DjFxChain::slots> fxEditors;
    juce::Label fxLabel{{}, "Effects"};
    std::array<bool, DjFxChain::slots> fxWasLoaded{};
    double phase{-1.0}, phaseError{};
    bool phaseLocked{};
    juce::Rectangle<int> phaseBar;
    juce::Slider tempo, fader;
    std::unique_ptr<juce::FileChooser> chooser;
};

}  // namespace detail
}  // namespace alien::dj
