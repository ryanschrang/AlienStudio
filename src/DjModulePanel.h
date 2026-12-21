#pragma once
// The window behind Tools > DJ module...: the two decks, the crossfader and the master and headphone levels
// (DJ-02), or, when the module is not running, why and what to do (DJ-01). The window only sends commands and
// reads the module's state; the audio runs in the module through DjHostAudio.
#include "DjControlMap.h"
#include "DjDeckView.h"
#include "DjMidiTap.h"
#include "DjSamplerView.h"
#include "StudioTheme.h"
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::dj {

class DjModulePanel final : public juce::Component, public DeckHost, private juce::Timer {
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
            decks[static_cast<std::size_t>(d)] = std::make_unique<detail::DeckView>(*this, d);
            decks[static_cast<std::size_t>(d)]->setComponentID("deck" + juce::String(d));
            addAndMakeVisible(*decks[static_cast<std::size_t>(d)]);
        }
        setupSlider(crossfader, juce::Slider::LinearHorizontal, 0.0, 1.0, 0.5);
        crossfader.onValueChange = [this] { send(ALIEN_DJ_CMD_CROSSFADER, 0, crossfader.getValue()); };
        setupSlider(master, juce::Slider::LinearHorizontal, 0.0, 1.5, 1.0);
        master.onValueChange = [this] { send(ALIEN_DJ_CMD_MASTER, 0, master.getValue()); };
        setupSlider(headphones, juce::Slider::LinearHorizontal, 0.0, 1.5, 1.0);
        headphones.onValueChange = [this] { send(ALIEN_DJ_CMD_CUE_LEVEL, 0, headphones.getValue()); };
        setupSlider(headphoneMix, juce::Slider::LinearHorizontal, 0.0, 1.0, 0.0);
        headphoneMix.setTooltip("Headphones: left is the cued decks, right is the main mix");
        headphoneMix.onValueChange = [this] { send(ALIEN_DJ_CMD_HEADPHONE_MIX, 0, headphoneMix.getValue()); };
        sampler = std::make_unique<detail::SamplerView>(*this);
        sampler->setComponentID("sampler");
        addAndMakeVisible(*sampler);
        recordButton.onClick = [this] { toggleRecording(); };
        if (svc.recorder) addAndMakeVisible(recordButton);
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
        for (auto* label : {&crossfaderLabel, &masterLabel, &headphonesLabel, &mixLabel, &status}) {
            label->setColour(juce::Label::textColourId, ui::colours::textDim);
            addAndMakeVisible(*label);
        }
        status.setColour(juce::Label::textColourId, ui::colours::warning);
        addAndMakeVisible(curveButton);
        deckSwitch.onClick = [this] { switchDeck(); };
        deckSwitch.setTooltip("Which deck a controller's shared knobs and pads work");
        addAndMakeVisible(deckSwitch);
        registerControls();
        setSize(1200, 1080);
        startTimerHz(30);
    }
    ~DjModulePanel() override { stopTimer(); releaseHeld(); }

    // DJ-06: controllers and keys work the on-screen controls.
    const controls::Registry& controls() const noexcept { return registry; }
    controls::Map& controlMap() noexcept { return bindings; }
    int focusedDeck() const noexcept { return focused; }
    void refreshNow() { if (decks[0]) timerCallback(); }
    void apply(const MidiTap::Event& event) {
        if (event.reset) { releaseHeld(); return; }
        const int code = (event.note ? 16 * 128 : 0) + event.channel * 128 + event.number;
        const bool down = event.note ? event.value > 0 : event.value >= 64;
        if (const auto found = held.find(code); found != held.end()) {
            if (!down) { press(found->second.first, found->second.second, false); held.erase(found); }
            return;
        }
        const auto* binding = bindings.find(event.note, event.channel, event.number);
        if (!binding) return;
        const int deck = binding->deck == controls::deckFocused ? focused : binding->deck;
        const auto* target = registry.find(binding->id, deck);
        if (!target) return;
        if (target->continuous()) {
            if (!event.note && pickups[{binding->id, deck}].accept(event.value / 127.0, target->get())) target->set(event.value / 127.0);
        } else if (down) {
            held[code] = {binding->id, deck};
            press(binding->id, deck, true);
        }
    }
    void releaseHeld() {
        const auto was = held;
        held.clear();
        for (const auto& [code, control] : was) press(control.first, control.second, false);
    }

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
        auto mixer = area.removeFromBottom(136);
        area.removeFromBottom(8);
        const int half = (area.getWidth() - 12) / 2;
        sampler->setBounds(area.removeFromBottom(40));
        area.removeFromBottom(6);
        decks[0]->setBounds(area.removeFromLeft(half));
        area.removeFromLeft(12);
        decks[1]->setBounds(area);
        auto left = mixer.removeFromLeft(mixer.getWidth() * 2 / 3);
        auto recordRow = mixer.removeFromBottom(28);
        recordButton.setBounds(recordRow.removeFromRight(160).reduced(8, 1));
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
        row(mixLabel, headphoneMix);
        deckSwitch.setBounds(recordRow.removeFromRight(160).reduced(8, 1));
    }

    void send(int type, int deck, double value, int index = 0) override {
        const AlienDjCommand command{type, deck, value, index, 0};
        svc.module->api().command(svc.module->instance(), &command);
    }
    const AlienDjState& state() const noexcept override { return last; }
    const DjPanelServices& services() const noexcept override { return svc; }
    void setStatus(const juce::String& text) override { transientStatus = text; transientUntil = juce::Time::getMillisecondCounter() + 6000; }

private:
    void press(const std::string& id, int deck, bool down) {
        if (const auto* target = registry.find(id, deck); target && target->press) target->press(down);
    }
    void switchDeck() {
        focused = 1 - focused;
        pickups.clear();   // the knobs now point somewhere else
        deckSwitch.setButtonText(focused == 0 ? "Controls: Deck A" : "Controls: Deck B");
    }
    void registerControls() {
        for (auto& d : decks) d->registerControls(registry);
        sampler->registerControls(registry);
        registry.slider("crossfader", controls::deckNone, crossfader);
        registry.slider("master", controls::deckNone, master);
        registry.slider("headphonelevel", controls::deckNone, headphones);
        registry.slider("cuemix", controls::deckNone, headphoneMix);
        registry.button("curve", controls::deckNone, curveButton);
        registry.button("quantize", controls::deckNone, quantizeButton);
        if (svc.recorder) registry.button("record", controls::deckNone, recordButton);
        registry.button("deckswitch", controls::deckNone, deckSwitch);
    }
    void setupSlider(juce::Slider& slider, juce::Slider::SliderStyle style, double lo, double hi, double initial) override {
        slider.setSliderStyle(style);
        slider.setRange(lo, hi, 0.0);
        slider.setValue(initial, juce::dontSendNotification);
        slider.setDoubleClickReturnValue(true, initial);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible(slider);
    }
    // DJ-07: the set is recorded by the app, so it carries on if this window is closed.
    void toggleRecording() {
        if (!svc.recorder) return;
        if (svc.recorder->recording()) { finishRecording(); return; }
        const auto name = "DJ set " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S") + ".wav";
        chooser = std::make_unique<juce::FileChooser>("Record the set to",
            juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile(name), "*.wav");
        juce::Component::SafePointer<DjModulePanel> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& c) {
            if (!safe || c.getResult() == juce::File{}) return;
            juce::String error;
            if (!safe->svc.recorder->start(c.getResult().withFileExtension("wav"), safe->svc.audio->sampleRate(), error)) safe->setStatus(error);
        });
    }
    void finishRecording() {
        const auto result = svc.recorder->stop();
        setStatus(result.error.isNotEmpty() ? result.error.trim() : "Saved " + result.file.getFullPathName());
    }
    void refreshRecording() {
        if (!svc.recorder) return;
        if (svc.recorder->ended()) finishRecording();
        const bool on = svc.recorder->recording();
        const int seconds = static_cast<int>(svc.recorder->seconds());
        const auto text = on ? "Stop  " + juce::String(seconds / 60) + ":" + juce::String(seconds % 60).paddedLeft('0', 2) : juce::String("Record");
        if (recordButton.getButtonText() != text) recordButton.setButtonText(text);
        recordButton.setColour(juce::TextButton::buttonColourId, on ? ui::colours::danger : ui::colours::control);
    }
    void timerCallback() override {
        refreshRecording();
        svc.module->api().state(svc.module->instance(), &last);
        for (auto& d : decks) d->refresh(last);
        sampler->refresh(last);
        juce::String text;
        if (juce::Time::getMillisecondCounter() < transientUntil && transientStatus.isNotEmpty()) text = transientStatus;
        else if (!svc.audio->cueAvailable()) text = "Headphone cue needs a cue output pair (not the main outputs) on the audio device.";
        status.setText(text, juce::dontSendNotification);
        repaint(meterArea);
    }

    DjPanelServices svc;
    std::array<std::unique_ptr<detail::DeckView>, ALIEN_DJ_DECKS> decks;
    std::unique_ptr<detail::SamplerView> sampler;
    juce::Label title, body, crossfaderLabel{{}, "Crossfader"}, masterLabel{{}, "Master"}, headphonesLabel{{}, "Headphone level"}, status;
    juce::Slider crossfader, master, headphones, headphoneMix;
    juce::Label mixLabel{{}, "Cue / Master mix"};
    juce::TextButton recordButton{"Record"};
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TextButton curveButton{"Sharp"}, quantizeButton{"Quantize"};
    juce::Rectangle<int> meterArea;
    AlienDjState last{};
    juce::String transientStatus;
    std::uint32_t transientUntil{};
    controls::Registry registry;
    controls::Map bindings;
    std::map<std::pair<std::string, int>, controls::Pickup> pickups;
    std::map<int, std::pair<std::string, int>> held;   // pads and buttons down, by source
    int focused{};
    juce::TextButton deckSwitch{"Controls: Deck A"};
};

}  // namespace alien::dj
