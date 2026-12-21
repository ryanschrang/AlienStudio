#pragma once
// The window behind Tools > DJ module...: the two decks, the crossfader and the master and headphone levels
// (DJ-02), or, when the module is not running, why and what to do (DJ-01). The window only sends commands and
// reads the module's state; the audio runs in the module through DjHostAudio.
#include "AudioImportFormats.h"
#include "DjFxChain.h"
#include "DjHostAudio.h"
#include "DjModuleLoader.h"
#include "DjTrackDecoder.h"
#include "StudioTheme.h"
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
};

class DjModulePanel final : public juce::Component, private juce::Timer {
public:
    DjModulePanel(const LoadResult& result, const DjPanelServices& services) : svc(services) {
        const bool running = svc.module && svc.module->loaded() && svc.audio && svc.decoder;
        juce::String heading, detail;
        if (running) {
            const auto& info = svc.module->info();
            heading = info ? juce::String::fromUTF8(info->name) + " " + juce::String::fromUTF8(info->version) : juce::String("DJ module");
        } else {
            heading = "DJ module not available";
            detail = juce::String::fromUTF8(result.message.c_str()) + "\n\nFile: " + juce::String(result.file.u8string().c_str());
        }
        title.setText(heading, juce::dontSendNotification);
        title.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        title.setColour(juce::Label::textColourId, ui::colours::text);
        addAndMakeVisible(title);
        if (!running) {
            body.setText(detail, juce::dontSendNotification);
            body.setJustificationType(juce::Justification::topLeft);
            body.setColour(juce::Label::textColourId, ui::colours::text);
            addAndMakeVisible(body);
            setSize(520, 220);
            return;
        }
        for (int d = 0; d < ALIEN_DJ_DECKS; ++d) {
            decks[static_cast<std::size_t>(d)] = std::make_unique<DeckView>(*this, d);
            addAndMakeVisible(*decks[static_cast<std::size_t>(d)]);
        }
        setupSlider(crossfader, juce::Slider::LinearHorizontal, 0.0, 1.0, 0.5);
        crossfader.onValueChange = [this] { send(ALIEN_DJ_CMD_CROSSFADER, 0, crossfader.getValue()); };
        setupSlider(master, juce::Slider::LinearHorizontal, 0.0, 1.5, 1.0);
        master.onValueChange = [this] { send(ALIEN_DJ_CMD_MASTER, 0, master.getValue()); };
        setupSlider(headphones, juce::Slider::LinearHorizontal, 0.0, 1.5, 1.0);
        headphones.onValueChange = [this] { send(ALIEN_DJ_CMD_CUE_LEVEL, 0, headphones.getValue()); };
        quantizeButton.setClickingTogglesState(true);
        quantizeButton.onClick = [this] { send(ALIEN_DJ_CMD_QUANTIZE, 0, quantizeButton.getToggleState() ? 1.0 : 0.0); };
        addAndMakeVisible(quantizeButton);
        curveButton.setClickingTogglesState(true);
        curveButton.setToggleState(true, juce::dontSendNotification);
        curveButton.onClick = [this] {
            const bool sharp = curveButton.getToggleState();
            curveButton.setButtonText(sharp ? "Sharp" : "Smooth");
            send(ALIEN_DJ_CMD_CROSSFADER_CURVE, 0, sharp ? 1.0 : 0.0);
        };
        for (auto* label : {&crossfaderLabel, &masterLabel, &headphonesLabel, &status}) {
            label->setColour(juce::Label::textColourId, ui::colours::textDim);
            addAndMakeVisible(*label);
        }
        status.setColour(juce::Label::textColourId, ui::colours::warning);
        addAndMakeVisible(curveButton);
        setSize(1000, 880);
        startTimerHz(30);
    }
    ~DjModulePanel() override { stopTimer(); }

    void paint(juce::Graphics& g) override {
        if (!decks[0]) return;
        auto meters = meterArea;
        g.setColour(ui::colours::inset);
        g.fillRect(meters);
        const auto bar = [&](juce::Rectangle<int> r, float v) {
            g.setColour(ui::colours::line);
            g.drawRect(r);
            g.setColour(v >= 0.98f ? ui::colours::danger : ui::colours::accent);
            g.fillRect(r.reduced(1).withWidth(static_cast<int>(static_cast<float>(r.getWidth() - 2) * std::min(1.0f, v))));
        };
        auto row = meters.reduced(6, 4);
        const int h = row.getHeight() / 3 - 2;
        const auto meter = [&](const char* name, float v) {
            auto r = row.removeFromTop(h);
            g.setColour(ui::colours::textDim);
            g.setFont(13.0f);
            g.drawText(name, r.removeFromLeft(56), juce::Justification::centredLeft);
            bar(r, v);
            row.removeFromTop(3);
        };
        meter("Main L", last.mainPeakL);
        meter("Main R", last.mainPeakR);
        meter("Phones", last.cuePeak);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(14);
        title.setBounds(area.removeFromTop(28));
        if (!decks[0]) { area.removeFromTop(8); body.setBounds(area); return; }
        area.removeFromTop(6);
        auto mixer = area.removeFromBottom(110);
        area.removeFromBottom(8);
        const int half = (area.getWidth() - 12) / 2;
        decks[0]->setBounds(area.removeFromLeft(half));
        area.removeFromLeft(12);
        decks[1]->setBounds(area);
        auto left = mixer.removeFromLeft(mixer.getWidth() * 2 / 3);
        meterArea = mixer.reduced(8, 6);
        status.setBounds(left.removeFromBottom(22));
        auto row = [&](juce::Label& label, juce::Component& control, juce::Component* extra = nullptr) {
            auto r = left.removeFromTop(26);
            label.setBounds(r.removeFromLeft(120));
            if (extra) extra->setBounds(r.removeFromRight(80).reduced(2, 1));
            control.setBounds(r.reduced(0, 2));
        };
        row(crossfaderLabel, crossfader, &curveButton);
        row(masterLabel, master, &quantizeButton);
        row(headphonesLabel, headphones);
    }

    void send(int type, int deck, double value, int index = 0) {
        const AlienDjCommand command{type, deck, value, index, 0};
        svc.module->api().command(svc.module->instance(), &command);
    }
    const AlienDjState& state() const noexcept { return last; }
    const DjPanelServices& services() const noexcept { return svc; }
    void setStatus(const juce::String& text) { transientStatus = text; transientUntil = juce::Time::getMillisecondCounter() + 6000; }

private:
    static juce::Colour padColour(int k) { return juce::Colour::fromHSV(static_cast<float>(k) / 8.0f, 0.55f, 0.95f, 1.0f); }

    class Overview final : public juce::Component {
    public:
        std::function<void(double)> onSeek;
        void setPeaks(std::vector<float> p) { peaks = std::move(p); repaint(); }
        // Hot cue positions as fractions (-1 where empty) and the loop's, drawn under the playhead.
        void setMarks(const std::array<double, ALIEN_DJ_HOT_CUES>& cues, double loopFrom, double loopTo, bool loopOn) {
            if (cues != hot || loopFrom != in || loopTo != out || loopOn != looping) { hot = cues; in = loopFrom; out = loopTo; looping = loopOn; repaint(); }
        }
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
            g.setColour(ui::colours::line);
            g.drawRect(getLocalBounds());
        }
        void mouseDown(const juce::MouseEvent& e) override { seekTo(e); }
        void mouseDrag(const juce::MouseEvent& e) override { seekTo(e); }
    private:
        void seekTo(const juce::MouseEvent& e) { if (onSeek && getWidth() > 0) onSeek(std::clamp(static_cast<double>(e.x) / getWidth(), 0.0, 1.0)); }
        std::vector<float> peaks;
        std::array<double, ALIEN_DJ_HOT_CUES> hot = [] { std::array<double, ALIEN_DJ_HOT_CUES> a{}; a.fill(-1.0); return a; }();
        double in{-1.0}, out{-1.0};
        bool looping{};
        double play{}, cue{-1.0};
    };

    class DeckView final : public juce::Component, public juce::FileDragAndDropTarget {
    public:
        DeckView(DjModulePanel& owner, int index) : panel(owner), deck(index) {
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
            for (int k = 0; k < ALIEN_DJ_HOT_CUES; ++k) {
                auto& pad = pads[static_cast<std::size_t>(k)];
                pad.setButtonText(juce::String(k + 1));
                pad.setTooltip("Set or jump to hot cue " + juce::String(k + 1) + ". Shift-click clears it.");
                pad.onClick = [this, k] {
                    const bool clear = juce::ModifierKeys::getCurrentModifiers().isShiftDown();
                    panel.send(clear ? ALIEN_DJ_CMD_HOT_CUE_CLEAR : ALIEN_DJ_CMD_HOT_CUE, deck, 0.0, k);
                };
                addAndMakeVisible(pad);
            }
            loopAuto.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_BEATS, deck, 4.0); };
            loopInButton.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_IN, deck, 0.0); };
            loopOutButton.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_OUT, deck, 0.0); };
            reloop.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_TOGGLE, deck, 0.0); };
            loopHalf.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_RESIZE, deck, 0.5); };
            loopDouble.onClick = [this] { panel.send(ALIEN_DJ_CMD_LOOP_RESIZE, deck, 2.0); };
            jumpBack8.onClick = [this] { panel.send(ALIEN_DJ_CMD_BEAT_JUMP, deck, -8.0); };
            jumpBack4.onClick = [this] { panel.send(ALIEN_DJ_CMD_BEAT_JUMP, deck, -4.0); };
            jumpFwd4.onClick = [this] { panel.send(ALIEN_DJ_CMD_BEAT_JUMP, deck, 4.0); };
            jumpFwd8.onClick = [this] { panel.send(ALIEN_DJ_CMD_BEAT_JUMP, deck, 8.0); };
            for (auto* b : {&loopAuto, &loopInButton, &loopOutButton, &reloop, &loopHalf, &loopDouble, &jumpBack8, &jumpBack4, &jumpFwd4, &jumpFwd8}) addAndMakeVisible(*b);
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
            if (panel.svc.fx) {
                for (int s = 0; s < DjFxChain::slots; ++s) {
                    const auto i = static_cast<std::size_t>(s);
                    fxChoose[i].setButtonText("Add effect...");
                    fxChoose[i].onClick = [this, s] { chooseEffect(s); };
                    fxBypass[i].setButtonText("On");
                    fxBypass[i].setClickingTogglesState(true);
                    fxBypass[i].setToggleState(true, juce::dontSendNotification);
                    fxBypass[i].onClick = [this, s] {
                        const bool on = fxBypass[static_cast<std::size_t>(s)].getToggleState();
                        panel.svc.fx->setBypass(deck, s, !on);
                        fxBypass[static_cast<std::size_t>(s)].setButtonText(on ? "On" : "Off");
                    };
                    fxEdit[i].setButtonText("Edit");
                    fxEdit[i].onClick = [this, s] { openEditor(s); };
                    panel.setupSlider(fxWet[i], juce::Slider::LinearHorizontal, 0.0, 1.0, 1.0);
                    fxWet[i].setTooltip("Dry/wet");
                    fxWet[i].onValueChange = [this, s] { panel.svc.fx->setWet(deck, s, static_cast<float>(fxWet[static_cast<std::size_t>(s)].getValue())); };
                    for (auto* c : std::initializer_list<juce::Component*>{&fxChoose[i], &fxBypass[i], &fxEdit[i], &fxWet[i]}) addAndMakeVisible(*c);
                }
                fxLabel.setColour(juce::Label::textColourId, ui::colours::textDim);
                addAndMakeVisible(fxLabel);
            }
            for (auto* label : {&tempoLabel, &faderLabel, &wetLabel}) label->setJustificationType(juce::Justification::centred);
            for (auto* label : {&tempoLabel, &faderLabel}) { label->setColour(juce::Label::textColourId, ui::colours::textDim); addAndMakeVisible(*label); }
            if (panel.svc.fx) { wetLabel.setColour(juce::Label::textColourId, ui::colours::textDim); addAndMakeVisible(wetLabel); }
            for (auto* label : {&jumpLabel, &filterLabel}) { label->setColour(juce::Label::textColourId, ui::colours::textDim); addAndMakeVisible(*label); }
        }
        void resized() override {
            auto area = getLocalBounds().reduced(8);
            auto head = area.removeFromTop(24);
            name.setBounds(head.removeFromLeft(70));
            time.setBounds(head.removeFromRight(130));
            trackTitle.setBounds(head);
            area.removeFromTop(4);
            overview.setBounds(area.removeFromTop(86));
            analysisText.setBounds(area.removeFromTop(22));
            phaseBar = area.removeFromTop(10).reduced(0, 2);
            area.removeFromTop(4);
            auto faders = area.removeFromRight(120);
            auto tempoColumn = faders.removeFromLeft(60);
            tempoLabel.setBounds(tempoColumn.removeFromTop(18));
            tempoText.setBounds(tempoColumn.removeFromBottom(20));
            tempo.setBounds(tempoColumn);
            faderLabel.setBounds(faders.removeFromTop(18));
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
            const int pw = padRow.getWidth() / ALIEN_DJ_HOT_CUES;
            for (auto& pad : pads) pad.setBounds(padRow.removeFromLeft(pw).reduced(2));
            area.removeFromTop(4);
            auto loopRow = area.removeFromTop(30);
            const int lw = loopRow.getWidth() / 6;
            for (auto* b : {&loopAuto, &loopInButton, &loopOutButton, &reloop, &loopHalf}) b->setBounds(loopRow.removeFromLeft(lw).reduced(2));
            loopDouble.setBounds(loopRow.reduced(2));
            area.removeFromTop(4);
            auto jumpRow = area.removeFromTop(28);
            jumpLabel.setBounds(jumpRow.removeFromLeft(jumpRow.getWidth() / 3));
            const int jw = jumpRow.getWidth() / 4;
            for (auto* b : {&jumpBack8, &jumpBack4, &jumpFwd4}) b->setBounds(jumpRow.removeFromLeft(jw).reduced(2));
            jumpFwd8.setBounds(jumpRow.reduced(2));
            area.removeFromTop(6);
            if (panel.svc.fx) {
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
            g.setColour(ui::colours::line);
            g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 6.0f, 1.0f);
        }
        ~DeckView() override { for (auto& w : fxEditors) w.reset(); }

        void chooseEffect(int slot) {
            auto* fx = panel.svc.fx;
            if (!fx) return;
            juce::PopupMenu menu, plugins;
            const auto hosted = panel.svc.hostedEffects ? panel.svc.hostedEffects() : std::vector<juce::PluginDescription>{};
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
                if (result == 1) panel.svc.fx->clear(deck, slot);
                else if (result >= 1000) {
                    const auto index = static_cast<std::size_t>(result - 1000);
                    if (index < hosted.size() && panel.svc.loadHosted) {
                        if (auto processor = panel.svc.loadHosted(hosted[index], error)) panel.svc.fx->set(deck, slot, std::move(processor), hosted[index].name, error);
                    } else error = "Plugins cannot be loaded here";
                } else if (result >= 100) panel.svc.fx->setStock(deck, slot, stock::catalog[static_cast<std::size_t>(result - 100)].id, error);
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
            if (auto* processor = panel.svc.fx->processor(deck, slot))
                window = std::make_unique<EditorWindow>(panel.svc.fx->info(deck, slot).name + " (deck " + juce::String(deck + 1) + ")", *processor);
        }
        void refreshEffects(const AlienDjDeckState& d) {
            if (!panel.svc.fx) return;
            panel.svc.fx->setTempo(deck, d.hasGrid && d.bpm > 0.0 ? d.bpm * (1.0 + d.tempo) : 0.0);
            for (int s = 0; s < DjFxChain::slots; ++s) {
                const auto i = static_cast<std::size_t>(s);
                const auto info = panel.svc.fx->info(deck, s);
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
            const bool loaded = d.loaded != 0;
            trackTitle.setText(loaded ? juce::String::fromUTF8(d.title) : juce::String("No track loaded"), juce::dontSendNotification);
            play.setButtonText(d.playing ? "Pause" : "Play");
            const double rate = d.sampleRate > 0.0 ? d.sampleRate : 1.0;
            time.setText(loaded ? formatTime(d.positionFrames / rate) + " / " + formatTime(d.lengthFrames / rate) : juce::String(), juce::dontSendNotification);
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
            reloop.setButtonText(d.loopActive ? "Exit" : "Reloop");
            reloop.setColour(juce::TextButton::buttonColourId, d.loopActive ? ui::colours::accent : ui::colours::control);
            for (auto* b : {&loopAuto, &loopInButton, &loopOutButton, &reloop, &loopHalf, &loopDouble, &jumpBack8, &jumpBack4, &jumpFwd4, &jumpFwd8}) b->setEnabled(loaded);
            sync.setEnabled(d.hasGrid != 0);
            if (sync.getToggleState() != (d.synced != 0)) sync.setToggleState(d.synced != 0, juce::dontSendNotification);
            if (d.synced) {   // the slider shows the tempo sync chose
                const double pct = d.tempo * 100.0;
                tempo.setValue(pct, juce::dontSendNotification);
                tempoText.setText(juce::String(pct >= 0 ? "+" : "") + juce::String(pct, 1) + "%", juce::dontSendNotification);
            }
            juce::String text = d.hasGrid ? juce::String(d.bpm, 2) + " BPM" : (loaded ? juce::String("No beat grid") : juce::String());
            if (d.hasGrid && std::abs(d.tempo) > 0.0005) text += "  (" + juce::String(d.bpm * (1.0 + d.tempo), 1) + ")";
            const auto key = keyName(d.key);
            if (key.isNotEmpty()) text += "    " + key;
            analysisText.setText(text, juce::dontSendNotification);
            const double newPhase = d.hasGrid ? d.beatPhase : -1.0;
            if (newPhase != phase || (d.phaseLocked != 0) != phaseLocked) { phase = newPhase; phaseLocked = d.phaseLocked != 0; repaint(phaseBar.expanded(4)); }
            phaseError = d.phaseError;
        }
        void showOverview() {
            std::vector<float> peaks(ALIEN_DJ_OVERVIEW_BINS);
            const int n = panel.svc.module->api().overview(panel.svc.module->instance(), deck, peaks.data(), ALIEN_DJ_OVERVIEW_BINS);
            peaks.resize(static_cast<std::size_t>(std::max(0, n)));
            overview.setPeaks(std::move(peaks));
        }
        void loadFile(const juce::File& file) {
            panel.setStatus("Loading " + file.getFileName() + "...");
            juce::Component::SafePointer<DeckView> safe(this);
            const double rate = panel.svc.audio->sampleRate();
            panel.svc.decoder->load(*panel.svc.module, deck, file, rate, [safe](bool ok, juce::String message) {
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
        DjModulePanel& panel;
        int deck;
        juce::Label name, trackTitle, time, tempoText, analysisText;
        Overview overview;
        juce::TextButton load{"Load..."}, play{"Play"}, cue{"Cue"};
        juce::TextButton keylock{"Keylock"}, headphone{"Headphones"}, sync{"Sync"};
        std::array<juce::TextButton, ALIEN_DJ_HOT_CUES> pads;
        juce::TextButton loopAuto{"Loop 4"}, loopInButton{"In"}, loopOutButton{"Out"}, reloop{"Reloop"}, loopHalf{"1/2"}, loopDouble{"x2"};
        juce::TextButton jumpBack8{"-8"}, jumpBack4{"-4"}, jumpFwd4{"+4"}, jumpFwd8{"+8"};
        juce::Label jumpLabel{{}, "Beat jump"}, filterLabel{{}, "Filter"};
        juce::Label tempoLabel{{}, "Tempo"}, faderLabel{{}, "Volume"}, wetLabel{{}, "Dry/wet"};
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
                juce::AudioProcessorEditor* editor = processor.hasEditor() ? processor.createEditorIfNeeded() : nullptr;
                if (!editor) editor = new juce::GenericAudioProcessorEditor(processor);
                setUsingNativeTitleBar(true);
                setContentOwned(editor, true);
                setResizable(false, false);
                centreWithSize(getWidth(), getHeight());
                setVisible(true);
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

    void setupSlider(juce::Slider& slider, juce::Slider::SliderStyle style, double lo, double hi, double initial) {
        slider.setSliderStyle(style);
        slider.setRange(lo, hi, 0.0);
        slider.setValue(initial, juce::dontSendNotification);
        slider.setDoubleClickReturnValue(true, initial);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible(slider);
    }
    void timerCallback() override {
        svc.module->api().state(svc.module->instance(), &last);
        for (auto& d : decks) d->refresh(last);
        juce::String text;
        if (juce::Time::getMillisecondCounter() < transientUntil && transientStatus.isNotEmpty()) text = transientStatus;
        else if (!svc.audio->cueAvailable()) text = "Headphone cue needs a cue output pair (not the main outputs) on the audio device.";
        status.setText(text, juce::dontSendNotification);
        repaint(meterArea);
    }

    DjPanelServices svc;
    std::array<std::unique_ptr<DeckView>, ALIEN_DJ_DECKS> decks;
    juce::Label title, body, crossfaderLabel{{}, "Crossfader"}, masterLabel{{}, "Master"}, headphonesLabel{{}, "Headphone level"}, status;
    juce::Slider crossfader, master, headphones;
    juce::TextButton curveButton{"Sharp"}, quantizeButton{"Quantize"};
    juce::Rectangle<int> meterArea;
    AlienDjState last{};
    juce::String transientStatus;
    std::uint32_t transientUntil{};
};

}  // namespace alien::dj
