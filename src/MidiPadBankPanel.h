#pragma once
#include "MidiPadBank.h"
#include "StudioTheme.h"
#include "SessionCapacity.h"
#include <array>
#include <functional>

namespace alien {

class MidiPadBankPanel final : public juce::Component {
public:
    using Mode = MidiPadBank::Mode;
    MidiPadBankPanel(MidiPadBank& bank, std::array<int, MidiPadBank::size>& colours)
        : input(bank), padColours(colours) {
        for (auto* child : std::array<juce::Component*, 10>{&mode, &firstScene, &track, &browse, &learn,
                &clear, &colour, &play, &status, &layout}) addAndMakeVisible(child);
        mode.setName("Pad Bank MIDI mode");
        mode.addItem("MIDI off", 1);
        mode.addItem("Drum samples", 2);
        mode.addItem("Session clips", 3);
        mode.setSelectedId(static_cast<int>(input.getMode()) + 1, juce::dontSendNotification);
        mode.onChange = [this] {
            input.cancelLearn();
            status.setText({}, juce::dontSendNotification);
            if (onMode) onMode(static_cast<Mode>(mode.getSelectedId() - 1));
        };
        firstScene.setName("First Session scene");
        firstScene.setSliderStyle(juce::Slider::IncDecButtons);
        firstScene.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 95, 26);
        firstScene.setTextValueSuffix(" first");
        firstScene.setRange(1, maxSessionScenes, 1);
        firstScene.setValue(1, juce::dontSendNotification);
        firstScene.onValueChange = [this] { if (onFirstScene) onFirstScene(sceneOffset()); };
        firstScene.setTooltip("The first of eight consecutive Session scenes on the selected track.");
        colour.setName("Selected pad colour");
        constexpr std::array names{"Mint", "Violet", "Amber", "Pink", "Blue", "Lime", "Orange", "Cyan"};
        for (int i = 0; i < static_cast<int>(names.size()); ++i) colour.addItem(names[i], i + 1);
        colour.onChange = [this] {
            padColours[selected] = colour.getSelectedId() - 1;
            if (onSave) onSave();
        };
        layout.setName("Load hardware pad layout");
        layout.setTextWhenNothingSelected("Controller layouts...");
        layout.addItem("Akai APC Mini MK2 (Session)", 1);
        layout.addItem("Akai MPD218 (channel 10, notes 36-43)", 2);
        layout.addItem("Novation Launchpad (Programmer)", 3);
        layout.setTooltip("Replaces MIDI assignments. Use MIDI Learn for other channels or pad layouts.");
        layout.onChange = [this] {
            const int id = layout.getSelectedId();
            if (id <= 0) return;
            input.applyLayout(static_cast<MidiPadBank::Layout>(id - 1));
            layout.setSelectedId(0, juce::dontSendNotification);
            status.setText("Controller layout loaded.", juce::dontSendNotification);
            if (onSave) onSave();
        };
        browse.onClick = [this] { if (onBrowse) onBrowse(selected); };
        learn.onClick = [this] {
            input.learn(selected);
            status.setText("Press a hardware pad to learn its MIDI note.", juce::dontSendNotification);
        };
        clear.onClick = [this] {
            input.cancelLearn();
            input.setBinding(selected, -1);
            status.setText({}, juce::dontSendNotification);
            if (onSave) onSave();
        };
        play.onClick = [this] { if (onPlay) onPlay(selected); };
        for (int i = 0; i < MidiPadBank::size; ++i) {
            auto& pad = pads[static_cast<std::size_t>(i)];
            addAndMakeVisible(pad);
            pad.setName("Pad " + juce::String(i + 1));
            pad.onClick = [this, i] {
                input.cancelLearn();
                selected = i;
                status.setText({}, juce::dontSendNotification);
                updateSelection();
                if (onPlay) onPlay(i);
            };
        }
        updateSelection();
        setSize(624, 282);
    }

    std::function<void(Mode)> onMode;
    std::function<void(int)> onFirstScene, onBrowse, onPlay;
    std::function<void()> onSave;

    int sceneOffset() const { return static_cast<int>(firstScene.getValue()) - 1; }
    void visibilityChanged() override { if (!isVisible()) input.cancelLearn(); }
    void learned() { status.setText("MIDI pad learned.", juce::dontSendNotification); }

    void update(const juce::String& trackName, const std::array<juce::String, MidiPadBank::size>& labels,
                int scenes, bool canBrowse, unsigned hits) {
        const auto now = juce::Time::getMillisecondCounter();
        const auto current = input.getMode();
        track.setText(trackName, juce::dontSendNotification);
        firstScene.setVisible(current == Mode::clips);
        firstScene.setRange(1, std::max(1, scenes), 1);
        browse.setEnabled(canBrowse);
        browse.setTooltip(current == Mode::clips ? "Load an audio file into this pad's empty Session slot."
                                                  : "Load an audio file into this drum pad.");
        play.setButtonText(current == Mode::clips ? "Launch" : "Play");
        for (std::size_t i = 0; i < pads.size(); ++i) {
            if ((hits & (1u << i)) != 0) flashUntil[i] = now + 160;
            const bool flash = flashUntil[i] != 0 && static_cast<std::int32_t>(flashUntil[i] - now) > 0;
            auto& pad = pads[i];
            const int key = input.binding(static_cast<int>(i));
            const auto binding = key < 0 ? juce::String("Unmapped")
                : "Ch " + juce::String(key / 128 + 1) + " / " + juce::String(key % 128);
            const auto paint = ui::trackColour(padColours[i]);
            const auto face = flash ? paint.brighter(0.18f) : paint.darker(i == static_cast<std::size_t>(selected) ? 0.10f : 0.45f);
            if (pad.findColour(juce::TextButton::buttonColourId) != face)
                pad.setColour(juce::TextButton::buttonColourId, face);
            const auto ink = face.contrasting();
            if (pad.findColour(juce::TextButton::textColourOffId) != ink)
                pad.setColour(juce::TextButton::textColourOffId, ink);
            pad.setButtonText(labels[i].isEmpty() ? "Pad " + juce::String(i + 1) : labels[i]);
            pad.setTooltip("Pad " + juce::String(i + 1) + " / " + binding + " / " + labels[i]);
        }
        updateSelection();
    }

    void resized() override {
        auto area = getLocalBounds().reduced(12);
        auto header = area.removeFromTop(28);
        mode.setBounds(header.removeFromLeft(148));
        header.removeFromLeft(8);
        firstScene.setBounds(header.removeFromRight(142));
        track.setBounds(header);
        area.removeFromTop(8);
        for (int row = 0; row < 2; ++row) {
            auto cells = area.removeFromTop(65);
            const int width = cells.getWidth() / 4;
            for (int col = 0; col < 4; ++col)
                pads[static_cast<std::size_t>(row * 4 + col)].setBounds(cells.removeFromLeft(width).reduced(3));
        }
        area.removeFromTop(6);
        auto tools = area.removeFromTop(28);
        for (auto* button : {&browse, &play, &learn, &clear}) {
            button->setBounds(tools.removeFromLeft(94));
            tools.removeFromLeft(5);
        }
        colour.setBounds(tools.removeFromLeft(118));
        auto footer = area.removeFromTop(38).reduced(0, 4);
        layout.setBounds(footer.removeFromRight(212));
        status.setBounds(footer);
    }

private:
    void updateSelection() { colour.setSelectedId(padColours[selected] + 1, juce::dontSendNotification); }
    MidiPadBank& input;
    std::array<int, MidiPadBank::size>& padColours;
    std::array<juce::TextButton, MidiPadBank::size> pads;
    std::array<std::uint32_t, MidiPadBank::size> flashUntil{};
    int selected{};
    juce::ComboBox mode, colour, layout;
    juce::Slider firstScene;
    juce::Label track, status;
    juce::TextButton browse{"Browse..."}, play{"Play"}, learn{"MIDI Learn"}, clear{"Unmap"};
};

} // namespace alien
