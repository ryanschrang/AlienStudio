#pragma once
// The SysEx librarian window: capture dumps from the MIDI inputs that are on, keep them in .syx files and send them
// to a MIDI output. Message thread only.
#include "SysExLibrary.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace alien {

class SysExPanel final : public juce::Component, private juce::ListBoxModel, private juce::Timer {
public:
    explicit SysExPanel(std::shared_ptr<sysex::Capture> source) : capture(std::move(source)) {
        setName("SysEx librarian");
        for (auto* c : std::initializer_list<juce::Component*>{&receive, &load, &save, &remove, &clear, &list, &outputs, &send, &status})
            addAndMakeVisible(*c);
        receive.setButtonText("Capture");
        receive.setTooltip("Keep the SysEx that arrives on the MIDI inputs that are on, then start the dump on your device");
        receive.onClick = [this] {
            capture->setArmed(receive.getToggleState());
            say(receive.getToggleState() ? "Waiting. Start the dump on your device." : "Capture is off.");
        };
        load.setButtonText("Load...");
        load.onClick = [this] { chooseFile(false); };
        save.setButtonText("Save...");
        save.onClick = [this] { chooseFile(true); };
        remove.setButtonText("Remove");
        remove.onClick = [this] {
            const int row = list.getSelectedRow();
            if (row < 0 || row >= getNumRows()) return;
            messages.erase(messages.begin() + row);
            refresh();
        };
        clear.setButtonText("Clear");
        clear.onClick = [this] { messages.clear(); refresh(); };
        list.setModel(this);
        list.setRowHeight(22);
        for (const auto& device : juce::MidiOutput::getAvailableDevices()) {
            ids.add(device.identifier);
            outputs.addItem(device.name, ids.size());
        }
        outputs.setTextWhenNothingSelected("MIDI output");
        outputs.setTextWhenNoChoicesAvailable("No MIDI outputs");
        send.setButtonText("Send all");
        send.setTooltip("Send every message in the list to the chosen output, in order");
        send.onClick = [this] { sendAll(); };
        say("Choose your controller or synth in the MIDI row, then press Capture, or load a .syx file.");
        setSize(520, 360);
        startTimerHz(10);
    }
    ~SysExPanel() override {
        capture->setArmed(false);
        list.setModel(nullptr);
    }
    void resized() override {
        auto area = getLocalBounds().reduced(8);
        auto top = area.removeFromTop(28);
        for (auto* c : std::initializer_list<juce::Component*>{&receive, &load, &save, &remove, &clear})
            c->setBounds(top.removeFromLeft(100).withTrimmedRight(4));
        status.setBounds(area.removeFromBottom(24));
        auto bottom = area.removeFromBottom(36).withTrimmedTop(8);
        send.setBounds(bottom.removeFromRight(100));
        outputs.setBounds(bottom.withTrimmedRight(8));
        list.setBounds(area.withTrimmedTop(8));
    }

private:
    int getNumRows() override { return static_cast<int>(messages.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
        if (row < 0 || row >= getNumRows()) return;
        if (selected) g.fillAll(juce::Colour(0xff2d4f5c));
        g.setColour(juce::Colours::white);
        g.drawText(juce::String(row + 1) + ".  " + sysex::describe(messages[static_cast<std::size_t>(row)]), 6, 0, width - 12, height,
                   juce::Justification::centredLeft);
    }
    void timerCallback() override {
        auto arrived = capture->take();
        if (arrived.empty()) return;
        int added = 0;
        for (auto& message : arrived) {
            if (messages.size() >= sysex::maxMessages) break;
            messages.push_back(std::move(message));
            ++added;
        }
        refresh();
        say("Captured " + juce::String(added) + (added == 1 ? " message." : " messages."));
    }
    void refresh() {
        list.updateContent();
        list.repaint();
    }
    void say(const juce::String& text) { status.setText(text, juce::dontSendNotification); }
    void chooseFile(bool saving) {
        if (saving && messages.empty()) { say("There is nothing to save."); return; }
        chooser = std::make_unique<juce::FileChooser>(saving ? "Save the SysEx dump" : "Load a SysEx dump",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.syx");
        const int flags = juce::FileBrowserComponent::canSelectFiles
            | (saving ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                      : juce::FileBrowserComponent::openMode);
        juce::Component::SafePointer<SysExPanel> safe(this);
        chooser->launchAsync(flags, [safe, saving](const juce::FileChooser& picked) {
            auto file = picked.getResult();
            if (safe == nullptr || file == juce::File()) return;
            if (saving) {
                if (file.getFileExtension().isEmpty()) file = file.withFileExtension("syx");
                const auto error = sysex::save(file, safe->messages);
                safe->say(error.isEmpty() ? "Saved " + file.getFileName() + "." : error);
                return;
            }
            auto loaded = sysex::load(file);
            if (loaded.error.isNotEmpty()) { safe->say(loaded.error); return; }
            safe->messages = std::move(loaded.messages);
            safe->refresh();
            safe->say("Loaded " + file.getFileName() + ".");
        });
    }
    void sendAll() {
        const int index = outputs.getSelectedId() - 1;
        if (messages.empty()) { say("There is nothing to send."); return; }
        if (index < 0 || index >= ids.size()) { say("Choose a MIDI output first."); return; }
        const auto output = juce::MidiOutput::openDevice(ids[index]);
        if (output == nullptr) { say("Could not open that output. It may be in use by a track or another program."); return; }
        for (const auto& message : messages) {
            output->sendMessageNow(juce::MidiMessage(message.data(), static_cast<int>(message.size())));
            juce::Thread::sleep(20);   // slow hardware drops messages sent back to back
        }
        say("Sent " + juce::String(getNumRows()) + (getNumRows() == 1 ? " message." : " messages."));
    }

    std::shared_ptr<sysex::Capture> capture;
    std::vector<sysex::Message> messages;
    juce::ToggleButton receive;
    juce::TextButton load, save, remove, clear, send;
    juce::ListBox list;
    juce::ComboBox outputs;
    juce::Label status;
    juce::StringArray ids;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace alien
