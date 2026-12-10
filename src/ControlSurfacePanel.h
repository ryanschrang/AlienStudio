#pragma once

#include "LaunchpadX.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <functional>
#include <memory>

namespace alien {

// Uses the DAW interface so the controller's independent performance MIDI port can still play instruments.
class ControlSurfacePanel final : public juce::Component, private juce::MidiInputCallback {
public:
    using ClipState = launchpad_x::ClipState;
    std::function<ClipState(int track, int scene)> readClip;
    std::function<void(int track, int scene)> launchClip;
    std::function<void(int scene)> launchScene;

    ControlSurfacePanel() {
        addAndMakeVisible(profile);
        profile.setName("Control surface profile");
        profile.addItem("Control surface off", 1);
        profile.addItem("Launchpad X", 2);
        profile.setSelectedId(1, juce::dontSendNotification);
        profile.onChange = [this] {
            ports.setEnabled(profile.getSelectedId() == 2);
            refreshPorts(true);
        };

        addAndMakeVisible(ports);
        ports.setEnabled(false);
        ports.setTooltip("Choose the Launchpad X USB DAW input and output");
        ports.onClick = [this] { showPorts(); };
        addAndMakeVisible(status);
        status.setName("Control surface connection and bank");
    }

    ~ControlSurfacePanel() override { close(); }

    void resized() override {
        auto row = getLocalBounds();
        profile.setBounds(row.removeFromLeft(153));
        row.removeFromLeft(6);
        ports.setBounds(row.removeFromLeft(63));
        row.removeFromLeft(6);
        status.setBounds(row);
    }

    void tick(int trackCount, int sceneCount) {
        if (profile.getSelectedId() != 2) return;
        if (++ticks % 20 == 0) refreshPorts(false);
        if (!input || !output) return;

        session.resize(trackCount, sceneCount);
        for (int n = 0; n < queueCapacity; ++n) {
            const auto index = read.load(std::memory_order_relaxed);
            if (index == written.load(std::memory_order_acquire)) break;
            const auto action = session.handle(queue[static_cast<std::size_t>(index)]);
            read.store((index + 1) % queueCapacity, std::memory_order_release);
            if (!action) continue;
            if (action->kind == launchpad_x::Action::clip && launchClip) launchClip(action->track, action->row);
            if (action->kind == launchpad_x::Action::scene && launchScene) launchScene(action->row);
        }
        if (readClip) session.refresh(readClip, [this](const launchpad_x::Midi& midi) { send(midi); });
        const auto range = [](int offset, int count) {
            return count == 0 ? juce::String("0")
                : juce::String(offset + 1) + "–" + juce::String(std::min(count, offset + launchpad_x::bankSize));
        };
        status.setText("Tracks " + range(session.trackOffset(), trackCount)
            + " · Scenes " + range(session.sceneOffset(), sceneCount), juce::dontSendNotification);
    }

private:
    static constexpr int queueCapacity = 256;
    static_assert(std::atomic<int>::is_always_lock_free);

    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override {
        if (message.getRawDataSize() != 3) return;
        const auto* bytes = message.getRawData();
        if (bytes[0] != 0x90 && bytes[0] != 0xb0) return;
        if (bytes[2] == 0) return;
        const auto index = written.load(std::memory_order_relaxed);
        const auto next = (index + 1) % queueCapacity;
        if (next == read.load(std::memory_order_acquire)) return;
        queue[static_cast<std::size_t>(index)] = {bytes[0], bytes[1], bytes[2]};
        written.store(next, std::memory_order_release);
    }

    template <std::size_t size>
    void send(const std::array<std::uint8_t, size>& bytes) {
        output->sendMessageNow(juce::MidiMessage(bytes.data(), static_cast<int>(size), 0.0));
    }

    void close() {
        if (input) { input->stop(); input.reset(); }
        if (output) { send(launchpad_x::dawMode(false)); output.reset(); }
        read.store(0, std::memory_order_relaxed);
        written.store(0, std::memory_order_relaxed);
        session.reset();
        activeInput.clear();
        activeOutput.clear();
    }

    static juce::String findPort(const juce::Array<juce::MidiDeviceInfo>& devices, const juce::String& preferred) {
        juce::String candidate;
        for (const auto& device : devices) {
            if (preferred.isNotEmpty()) {
                if (device.identifier == preferred) return preferred;
                continue;
            }
            if (!launchpad_x::isDawPortName(device.name.toStdString())) continue;
            if (candidate.isNotEmpty()) return {}; // A name alone cannot distinguish two devices.
            candidate = device.identifier;
        }
        return candidate;
    }

    void refreshPorts(bool retry) {
        if (profile.getSelectedId() != 2) {
            close();
            status.setText({}, juce::dontSendNotification);
            return;
        }

        const auto nextInputs = juce::MidiInput::getAvailableDevices();
        const auto nextOutputs = juce::MidiOutput::getAvailableDevices();
        if (!retry && nextInputs == inputs && nextOutputs == outputs) return;
        inputs = nextInputs;
        outputs = nextOutputs;

        const auto inputId = findPort(inputs, wantedInput);
        const auto outputId = findPort(outputs, wantedOutput);
        if (!retry && input && output && inputId == activeInput && outputId == activeOutput) return;
        close();
        if (inputId.isEmpty() || outputId.isEmpty()) {
            status.setText("Choose DAW ports", juce::dontSendNotification);
            return;
        }

        auto nextInput = juce::MidiInput::openDevice(inputId, this);
        auto nextOutput = juce::MidiOutput::openDevice(outputId);
        if (!nextInput || !nextOutput) {
            status.setText("Could not open DAW ports", juce::dontSendNotification);
            return;
        }
        input = std::move(nextInput);
        output = std::move(nextOutput);
        activeInput = inputId;
        activeOutput = outputId;
        send(launchpad_x::dawMode(true));
        send(launchpad_x::sessionLayout);
        input->start();
        status.setText("Connected", juce::dontSendNotification);
    }

    void showPorts() {
        refreshPorts(false);
        juce::PopupMenu menu;
        menu.addItem(1, "Automatic DAW ports", true, wantedInput.isEmpty() && wantedOutput.isEmpty());
        menu.addItem(2, "Retry connection");
        // Pass the same snapshot to the callback so hot-plugging cannot change a menu item's meaning.
        const auto inputSnapshot = inputs;
        const auto outputSnapshot = outputs;
        const int outputStart = 3 + inputSnapshot.size();
        juce::PopupMenu inputMenu, outputMenu;
        for (int i = 0; i < inputSnapshot.size(); ++i)
            inputMenu.addItem(3 + i, inputSnapshot[i].name, true, activeInput == inputSnapshot[i].identifier);
        for (int i = 0; i < outputSnapshot.size(); ++i)
            outputMenu.addItem(outputStart + i, outputSnapshot[i].name, true, activeOutput == outputSnapshot[i].identifier);
        menu.addSubMenu("DAW input", inputMenu, !inputSnapshot.isEmpty());
        menu.addSubMenu("DAW output", outputMenu, !outputSnapshot.isEmpty());
        juce::Component::SafePointer<ControlSurfacePanel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&ports),
            [safe, inputSnapshot, outputSnapshot, outputStart](int result) {
                if (safe == nullptr || result <= 0) return;
                if (result == 1) { safe->wantedInput.clear(); safe->wantedOutput.clear(); }
                if (result >= 3 && result < outputStart) safe->wantedInput = inputSnapshot[result - 3].identifier;
                if (result >= outputStart && result - outputStart < outputSnapshot.size())
                    safe->wantedOutput = outputSnapshot[result - outputStart].identifier;
                safe->refreshPorts(true);
            });
    }

    launchpad_x::Session session;
    std::array<launchpad_x::Midi, queueCapacity> queue{};
    std::atomic<int> read{}, written{};
    std::unique_ptr<juce::MidiInput> input;
    std::unique_ptr<juce::MidiOutput> output;
    juce::Array<juce::MidiDeviceInfo> inputs, outputs;
    juce::String wantedInput, wantedOutput, activeInput, activeOutput;
    unsigned ticks{};
    juce::ComboBox profile;
    juce::TextButton ports{"Ports…"};
    juce::Label status;
};

} // namespace alien
