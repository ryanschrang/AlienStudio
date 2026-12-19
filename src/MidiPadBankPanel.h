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
        for (auto* child : std::array<juce::Component*, 15>{&mode, &banks, &padCount, &selectedScene, &track, &browse, &learn,
                &clear, &colour, &play, &status, &layout, &connect, &connectMpd, &connectFlkey}) addAndMakeVisible(child);
        mode.setName("Pad Bank MIDI mode");
        mode.addItem("Mouse only (drums)", 1);
        mode.addItem("Drum samples", 2);
        mode.addItem("Session clips", 3);
        mode.addItem("Synth / instrument", 4);
        mode.setSelectedId(static_cast<int>(input.getMode()) + 1, juce::dontSendNotification);
        mode.onChange = [this] {
            input.cancelLearn();
            status.setText({}, juce::dontSendNotification);
            if (onMode) onMode(static_cast<Mode>(mode.getSelectedId() - 1));
        };
        banks.setName("Session pad bank");
        banks.setTooltip("Select a page of consecutive Session scenes.");
        banks.onChange = [this] {
            const int id = banks.getSelectedId();
            if (id > 0) setFirstScene(id - 1);
        };
        padCount.setName("Pads per bank");
        for (int count : {4, 8, 12, 16}) padCount.addItem(juce::String(count) + " pads", count);
        padCount.setSelectedId(input.count(), juce::dontSendNotification);
        padCount.onChange = [this] { setPadCount(padCount.getSelectedId()); };
        selectedScene.setTooltip("Put the selected Session clip on Pad 1.");
        selectedScene.onClick = [this] { if (onUseSelectedScene) onUseSelectedScene(); };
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
        layout.addItem("Akai MPD218 (Ch 10, 36-51)", 2);
        layout.addItem("Novation Launchpad (Programmer)", 3);
        layout.addItem("Akai MPK mini IV (Ch 10, 36-51)", 4);
        layout.addItem("FLkey 2 Mini (Ch 10, 84-99)", 5);
        layout.setTooltip("Replaces MIDI assignments. Use MIDI Learn for other channels or pad layouts.");
        layout.onChange = [this] {
            const int id = layout.getSelectedId();
            if (id <= 0) return;
            const auto preset = static_cast<MidiPadBank::Layout>(id - 1);
            input.applyLayout(preset);
            if (preset == MidiPadBank::Layout::mpkMini || preset == MidiPadBank::Layout::mpd218
                || preset == MidiPadBank::Layout::flkey2Mini) setPadCount(16);
            else if (onSave) onSave();
            layout.setSelectedId(0, juce::dontSendNotification);
            status.setText("Controller layout loaded.", juce::dontSendNotification);
        };
        connect.setTooltip("Enable the MPK mini IV performance MIDI port.");
        connect.onClick = [this] {
            if (onConnectMpk) status.setText(onConnectMpk(), juce::dontSendNotification);
        };
        connectMpd.setName("Connect MPD218");
        connectMpd.setTooltip("Enable the MPD218 MIDI port and show all 16 pads in the current virtual bank.");
        connectMpd.onClick = [this] {
            if (!onConnectMpd) return;
            const auto result = onConnectMpd();
            if (result.startsWith("MPD218 connected.")) setPadCount(16);
            status.setText(result, juce::dontSendNotification);
            status.setTooltip(result);
        };
        connectFlkey.setName("Connect FLkey");
        connectFlkey.setTooltip("Enable the FLkey 2 Mini performance MIDI port and show all 16 pads.");
        connectFlkey.onClick = [this] {
            if (!onConnectFlkey) return;
            const auto result = onConnectFlkey();
            if (result.startsWith("FLkey 2 Mini connected.")) setPadCount(16);
            status.setText(result, juce::dontSendNotification);
            status.setTooltip(result);
        };
        browse.onClick = [this] { if (onBrowse) onBrowse(selected); };
        learn.onClick = [this] {
            input.learn(selected);
            status.setText("Press a hardware pad to learn its MIDI note.", juce::dontSendNotification);
        };
        clear.onClick = [this] {
            input.cancelLearn();
            input.setBinding(selected, MidiPadBank::unmapped);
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
        setSize(690, 376);
    }

    std::function<void(Mode)> onMode;
    std::function<void(int)> onFirstScene, onBrowse, onPlay;
    std::function<void()> onSave, onUseSelectedScene;
    std::function<juce::String()> onConnectMpk, onConnectMpd, onConnectFlkey;

    void setMode(Mode value) { mode.setSelectedId(static_cast<int>(value) + 1, juce::dontSendNotification); }
    void setFirstScene(int offset) {
        if (firstScene == offset) return;
        firstScene = offset;
        if (onFirstScene) onFirstScene(offset);
    }
    void visibilityChanged() override { if (!isVisible()) input.cancelLearn(); }
    void learned() { status.setText("MIDI pad learned.", juce::dontSendNotification); }

    void update(const juce::String& trackName, const std::array<juce::String, MidiPadBank::size>& labels,
                int scenes, bool canBrowse, unsigned hits) {
        const auto now = juce::Time::getMillisecondCounter();
        const auto current = input.getMode();
        track.setText(trackName, juce::dontSendNotification);
        const bool clips = current == Mode::clips;
        banks.setVisible(clips);
        selectedScene.setVisible(clips);
        if (clips) refreshBanks(scenes);
        browse.setEnabled(canBrowse && current != Mode::synth);
        browse.setTooltip(current == Mode::clips ? "Load an audio file into this pad's empty Session slot."
                                                  : "Load an audio file into this drum pad.");
        play.setButtonText(current == Mode::clips ? "Launch" : "Play");
        for (std::size_t i = 0; i < pads.size(); ++i) {
            if ((hits & (1u << i)) != 0) flashUntil[i] = now + 160;
            const bool flash = flashUntil[i] != 0 && static_cast<std::int32_t>(flashUntil[i] - now) > 0;
            auto& pad = pads[i];
            pad.setVisible(i < static_cast<std::size_t>(input.count()));
            const int key = input.binding(static_cast<int>(i));
            const auto binding = key == MidiPadBank::unassigned ? juce::String("Auto Akai / MIDI Learn")
                : key == MidiPadBank::unmapped ? juce::String("Unmapped") : "Ch " + juce::String(key / 128 + 1) + " / " + juce::String(key % 128);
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
        padCount.setBounds(header.removeFromRight(88));
        header.removeFromRight(8);
        banks.setBounds(header.removeFromRight(150));
        header.removeFromRight(6);
        selectedScene.setBounds(header.removeFromRight(116));
        track.setBounds(header);
        area.removeFromTop(8);
        const int rows = input.count() / 4;
        const int height = 242 / rows;
        for (int row = 0; row < rows; ++row) {
            auto cells = area.removeFromTop(height);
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
        tools.removeFromLeft(5);
        connectFlkey.setBounds(tools.removeFromLeft(116));
        auto footer = area.removeFromTop(38).reduced(0, 4);
        layout.setBounds(footer.removeFromRight(212));
        footer.removeFromRight(6);
        connectMpd.setBounds(footer.removeFromRight(110));
        footer.removeFromRight(6);
        connect.setBounds(footer.removeFromRight(101));
        footer.removeFromRight(6);
        status.setBounds(footer);
    }

private:
    void refreshBanks(int scenes) {
        const int count = input.count();
        setFirstScene(juce::jlimit(0, std::max(0, scenes - 1), firstScene));
        if (scenes != displayedScenes || count != displayedCount || firstScene != displayedScene) {
            displayedScenes = scenes;
            displayedCount = count;
            displayedScene = firstScene;
            banks.clear(juce::dontSendNotification);
            for (int bank = 0; bank <= (scenes - 1) / count; ++bank) {
                const int offset = MidiPadBank::sceneBankStart(bank, count);
                banks.addItem("Bank " + juce::String(bank + 1) + " (scene " + juce::String(offset + 1) + ")", offset + 1);
            }
            if (firstScene % count != 0)
                banks.addItem("From scene " + juce::String(firstScene + 1), firstScene + 1);
            banks.setSelectedId(firstScene + 1, juce::dontSendNotification);
        }
    }
    void setPadCount(int count) {
        input.setCount(count);
        padCount.setSelectedId(input.count(), juce::dontSendNotification);
        selected = std::min(selected, input.count() - 1);
        if (onSave) onSave();
        resized();
    }
    void updateSelection() { colour.setSelectedId(padColours[selected] + 1, juce::dontSendNotification); }
    MidiPadBank& input;
    std::array<int, MidiPadBank::size>& padColours;
    std::array<juce::TextButton, MidiPadBank::size> pads;
    std::array<std::uint32_t, MidiPadBank::size> flashUntil{};
    int selected{}, firstScene{}, displayedScenes{-1}, displayedCount{-1}, displayedScene{-1};
    juce::ComboBox mode, colour, layout, banks, padCount;
    juce::TextButton selectedScene{"Use selected clip"}, connect{"Connect Mini IV"}, connectMpd{"Connect MPD218"}, connectFlkey{"Connect FLkey"};
    juce::Label track, status;
    juce::TextButton browse{"Browse..."}, play{"Play"}, learn{"MIDI Learn"}, clear{"Unmap"};
};

} // namespace alien
