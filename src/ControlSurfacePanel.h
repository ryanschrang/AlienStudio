#pragma once

#include "LaunchpadX.h"
#include "MackieControl.h"
#include "MackieHui.h"
#include "Push2.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <functional>
#include <memory>
#include <type_traits>

namespace alien {

// Use a dedicated surface input and output. Performance MIDI uses the separate MIDI input panel.
class ControlSurfacePanel final : public juce::Component, private juce::MidiInputCallback {
public:
    using ClipState = launchpad_x::ClipState;
    std::function<ClipState(int track, int scene)> readClip;
    std::function<void(int track, int scene)> launchClip;
    std::function<void(int scene)> launchScene;
    struct McuOutput { double masterGain{}, maxMasterGain{2.0}; mcu::Transport transport; };
    std::function<mcu::Track(int row)> resolveMcuTrack;
    std::function<mcu::Strip(int row)> readMcuStrip;
    std::function<McuOutput()> readMcuOutput;
    std::function<void(const mcu::Action&)> performMcuAction;

    void resetMcuSession() {
        if (activeProfile != Profile::mackie && !useHui(activeProfile)) return;
        read.store(written.load(std::memory_order_acquire), std::memory_order_release);
        mixer.reset();
        huiInput.reset();
    }

    ControlSurfacePanel() {
        addAndMakeVisible(profile);
        profile.setName("Control surface profile");
        profile.addItem("Control surface off", static_cast<int>(Profile::off));
        profile.addItem("Launchpad X", static_cast<int>(Profile::launchpad));
        profile.addItem("Mackie Control (MCU)", static_cast<int>(Profile::mackie));
        profile.addItem("Mackie HUI", static_cast<int>(Profile::hui));
        profile.addItem("FLkey 2 (HUI)", static_cast<int>(Profile::flkey));
        profile.addItem("Ableton Push 2", static_cast<int>(Profile::push));
        profile.setTooltip("FLkey 2 (HUI) also supports the FLkey 2 Mini 25.");
        profile.setSelectedId(static_cast<int>(Profile::off), juce::dontSendNotification);
        profile.onChange = [this] {
            ports.setEnabled(selectedProfile() != Profile::off);
            refreshPorts(true);
        };

        addAndMakeVisible(ports);
        ports.setEnabled(false);
        ports.setTooltip("Choose the dedicated MIDI input and output for the control surface");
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
        if (selectedProfile() == Profile::off) return;
        if (++ticks % 20 == 0) refreshPorts(false);
        if (!input || !output) return;

        if (overrun.exchange(false, std::memory_order_acq_rel)) {
            read.store(written.load(std::memory_order_acquire), std::memory_order_release);
            if (activeProfile == Profile::mackie) {
                mixer.releaseControls();
                handshake = Handshake::optional;
                send(mcu::deviceQuery);
            } else if (useHui(activeProfile)) {
                mixer.releaseControls();
                huiInput.reset();
                sendHuiPing();
            }
        }
        if (useHui(activeProfile) && juce::Time::getMillisecondCounter() - lastHuiPing >= 1000)
            sendHuiPing();
        if (useSession(activeProfile)) session.resize(trackCount, sceneCount);
        else mixer.resize(trackCount);
        mcu::ActionBatch mcuActions;
        for (int n = 0; n < queueCapacity; ++n) {
            const auto index = read.load(std::memory_order_relaxed);
            if (index == written.load(std::memory_order_acquire)) break;
            const auto packet = queue[static_cast<std::size_t>(index)];
            read.store((index + 1) % queueCapacity, std::memory_order_release);
            if (useSession(activeProfile)) {
                if (packet.size != 3) continue;
                std::optional<launchpad_x::Midi> midi{{packet.bytes[0], packet.bytes[1], packet.bytes[2]}};
                if (activeProfile == Profile::push) midi = push2::toSession(*midi);
                if (!midi) continue;
                const auto action = session.handle(*midi);
                if (!action) continue;
                if (action->kind == launchpad_x::Action::clip && launchClip) launchClip(action->track, action->row);
                if (action->kind == launchpad_x::Action::scene && launchScene) launchScene(action->row);
            } else if (useHui(activeProfile)) {
                if (packet.size == 1 && packet.bytes[0] == 0xff) {
                    mcuActions = {};
                    mixer.releaseControls();
                    huiInput.reset();
                    sendHuiPing();
                } else if (packet.size == 3 && resolveMcuTrack && performMcuAction) {
                    const auto action = huiInput.handle({packet.bytes[0], packet.bytes[1], packet.bytes[2]},
                                                        mixer, resolveMcuTrack, activeProfile == Profile::flkey);
                    if (action) mcuActions.push(*action, performMcuAction);
                }
            } else {
                handleMcu(packet, mcuActions);
            }
        }
        if (performMcuAction) mcuActions.flush(performMcuAction);
        if (useSession(activeProfile)) {
            if (readClip) session.refresh(readClip, [this](const auto& message) {
                send(activeProfile == Profile::push ? push2::toDevice(message) : message);
            });
            status.setText("Tracks " + range(session.trackOffset(), trackCount, launchpad_x::bankSize)
                + " | Scenes " + range(session.sceneOffset(), sceneCount, launchpad_x::bankSize), juce::dontSendNotification);
        } else {
            if (handshake == Handshake::challenged || handshake == Handshake::rejected) {
                status.setText(handshake == Handshake::challenged ? "Waiting for MCU handshake" : "MCU handshake failed",
                               juce::dontSendNotification);
                return;
            }
            if (readMcuStrip && readMcuOutput) {
                const auto state = readMcuOutput();
                mixer.refresh(readMcuStrip, state.masterGain, state.maxMasterGain, state.transport,
                              [this](const auto& message) {
                                  if (!useHui(activeProfile)) {
                                      send(message);
                                  } else if constexpr (std::tuple_size_v<std::remove_cvref_t<decltype(message)>> == 3) {
                                      hui::feedback(message, activeProfile == Profile::hui, huiInput.panEnabled(),
                                                    [this](const auto& packet) { send(packet); });
                                  }
                              });
            }
            status.setText("Tracks " + range(mixer.trackOffset(), trackCount, mcu::stripCount), juce::dontSendNotification);
        }
    }

private:
    enum class Profile { off = 1, launchpad, mackie, hui, flkey, push };
    static bool useSession(Profile current) { return current == Profile::launchpad || current == Profile::push; }
    static bool useHui(Profile current) { return current == Profile::hui || current == Profile::flkey; }
    enum class Handshake { optional, challenged, confirmed, rejected };
    struct MidiPacket { std::array<std::uint8_t, 18> bytes{}; std::uint8_t size{}; };
    struct PortSelection { juce::String input, output; };
    static constexpr int queueCapacity = 256;
    static_assert(std::atomic<int>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

    Profile selectedProfile() const {
        switch (profile.getSelectedId()) {
        case static_cast<int>(Profile::launchpad): return Profile::launchpad;
        case static_cast<int>(Profile::mackie): return Profile::mackie;
        case static_cast<int>(Profile::hui): return Profile::hui;
        case static_cast<int>(Profile::flkey): return Profile::flkey;
        case static_cast<int>(Profile::push): return Profile::push;
        default: return Profile::off;
        }
    }
    PortSelection& portsFor(Profile current) { return selectedPorts[static_cast<std::size_t>(current) - 1]; }
    static juce::String range(int offset, int count, int width) {
        return count == 0 ? juce::String("0")
            : juce::String(offset + 1) + "-" + juce::String(std::min(count, offset + width));
    }

    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override {
        const int size = message.getRawDataSize();
        const auto* bytes = message.getRawData();
        if (size == 3) {
            const int kind = bytes[0] & 0xf0;
            if (kind != 0x80 && kind != 0x90 && kind != 0xb0 && kind != 0xe0) return;
        } else if (!(size == 1 && bytes[0] == 0xff) && ((size != 14 && size != 18) || bytes[0] != 0xf0)) {
            return;
        }
        const auto index = written.load(std::memory_order_relaxed);
        const auto next = (index + 1) % queueCapacity;
        if (next == read.load(std::memory_order_acquire)) {
            overrun.store(true, std::memory_order_release);
            return;
        }
        auto& packet = queue[static_cast<std::size_t>(index)];
        std::copy_n(bytes, size, packet.bytes.begin());
        packet.size = static_cast<std::uint8_t>(size);
        written.store(next, std::memory_order_release);
    }

    void handleMcu(const MidiPacket& packet, mcu::ActionBatch& actions) {
        if (packet.size == 3) {
            if (handshake == Handshake::challenged || handshake == Handshake::rejected || !resolveMcuTrack || !performMcuAction) return;
            if (const auto action = mixer.handle({packet.bytes[0], packet.bytes[1], packet.bytes[2]}, resolveMcuTrack))
                actions.push(*action, performMcuAction);
            return;
        }
        if (packet.size < 14) return;
        const auto bytes = std::span(packet.bytes).first(packet.size);
        if (const auto reply = mcu::connectionReply(bytes)) {
            std::copy_n(bytes.begin() + 6, handshakeSerial.size(), handshakeSerial.begin());
            actions = {};
            mixer.releaseControls();
            handshake = Handshake::challenged;
            send(*reply);
        } else if (handshake == Handshake::challenged
                   && std::equal(handshakeSerial.begin(), handshakeSerial.end(), bytes.begin() + 6)) {
            if (mcu::isSystemMessage(bytes, 0x03, 14)) {
                handshake = Handshake::confirmed;
                mixer.invalidateFeedback();
            } else if (mcu::isSystemMessage(bytes, 0x04, 14)) {
                handshake = Handshake::rejected;
            }
        }
    }

    template <std::size_t size>
    void send(const std::array<std::uint8_t, size>& bytes) {
        output->sendMessageNow(juce::MidiMessage(bytes.data(), static_cast<int>(size), 0.0));
    }

    void sendHuiPing() {
        send(hui::ping);
        lastHuiPing = juce::Time::getMillisecondCounter();
    }

    void close() {
        if (input) { input->stop(); input.reset(); }
        if (output) {
            if (activeProfile == Profile::launchpad) send(launchpad_x::dawMode(false));
            if (activeProfile == Profile::push) send(push2::userMode(false));
            output.reset();
        }
        read.store(0, std::memory_order_relaxed);
        written.store(0, std::memory_order_relaxed);
        overrun.store(false, std::memory_order_relaxed);
        session.reset();
        mixer.reset();
        huiInput.reset();
        handshake = Handshake::optional;
        activeProfile = Profile::off;
        activeInput.clear();
        activeOutput.clear();
    }

    static juce::String findPort(const juce::Array<juce::MidiDeviceInfo>& devices, const juce::String& preferred, Profile current) {
        juce::String candidate;
        for (const auto& device : devices) {
            if (preferred.isNotEmpty()) {
                if (device.identifier == preferred) return preferred;
                continue;
            }
            const auto name = device.name.toStdString();
            const bool matches = useHui(current) ? hui::isPortName(name, current == Profile::flkey)
                : current == Profile::launchpad ? launchpad_x::isDawPortName(name)
                : current == Profile::push ? push2::isUserPortName(name) : mcu::isPortName(name);
            if (!matches) continue;
            if (candidate.isNotEmpty()) return {}; // A name alone cannot distinguish two devices.
            candidate = device.identifier;
        }
        return candidate;
    }

    void refreshPorts(bool retry) {
        const auto current = selectedProfile();
        if (current == Profile::off) {
            close();
            status.setText({}, juce::dontSendNotification);
            return;
        }

        const auto nextInputs = juce::MidiInput::getAvailableDevices();
        const auto nextOutputs = juce::MidiOutput::getAvailableDevices();
        if (!retry && nextInputs == inputs && nextOutputs == outputs) return;
        inputs = nextInputs;
        outputs = nextOutputs;

        const auto& wanted = portsFor(current);
        const auto inputId = findPort(inputs, wanted.input, current);
        const auto outputId = findPort(outputs, wanted.output, current);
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
        activeProfile = current;
        input->start();
        if (current == Profile::launchpad) {
            send(launchpad_x::dawMode(true));
            send(launchpad_x::sessionLayout);
        } else if (current == Profile::push) {
            send(push2::userMode(true));
        } else if (useHui(current)) {
            sendHuiPing();
        } else {
            send(mcu::deviceQuery);
        }
        status.setText("Connected", juce::dontSendNotification);
    }

    void showPorts() {
        refreshPorts(false);
        juce::PopupMenu menu;
        const auto current = selectedProfile();
        const auto& wanted = portsFor(current);
        menu.addItem(1, "Automatic DAW ports", true, wanted.input.isEmpty() && wanted.output.isEmpty());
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
            [safe, current, inputSnapshot, outputSnapshot, outputStart](int result) {
                if (safe == nullptr || result <= 0 || current != safe->selectedProfile()) return;
                auto& selected = safe->portsFor(current);
                if (result == 1) selected = {};
                if (result >= 3 && result < outputStart) selected.input = inputSnapshot[result - 3].identifier;
                if (result >= outputStart && result - outputStart < outputSnapshot.size())
                    selected.output = outputSnapshot[result - outputStart].identifier;
                safe->refreshPorts(true);
            });
    }

    launchpad_x::Session session;
    mcu::Mixer mixer;
    hui::Input huiInput;
    Profile activeProfile{Profile::off};
    Handshake handshake{Handshake::optional};
    std::array<std::uint8_t, 7> handshakeSerial{};
    std::array<MidiPacket, queueCapacity> queue{};
    std::atomic<int> read{}, written{};
    std::atomic<bool> overrun{};
    std::unique_ptr<juce::MidiInput> input;
    std::unique_ptr<juce::MidiOutput> output;
    juce::Array<juce::MidiDeviceInfo> inputs, outputs;
    std::array<PortSelection, static_cast<std::size_t>(Profile::push)> selectedPorts;
    juce::String activeInput, activeOutput;
    unsigned ticks{};
    std::uint32_t lastHuiPing{};
    juce::ComboBox profile;
    juce::TextButton ports{"Ports..."};
    juce::Label status;
};

} // namespace alien
