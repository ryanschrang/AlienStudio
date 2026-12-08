#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "MidiOutputDeviceManager.h"
#include "MidiOutputTarget.h"
#include "SessionCapacity.h"
#include <array>
#include <functional>

namespace alien {
// One MIDI output pipe per Session track slot (ToneEngine::midiOutputs).
inline constexpr std::size_t midiOutputTracks = static_cast<std::size_t>(maxSessionTracks);

class JuceMidiOutputBackend final : public MidiOutputBackend {
    class Connection final : public MidiOutputConnection, private juce::Thread {
    public:
        explicit Connection(MidiOutputPipe& p) : juce::Thread("Alien MIDI output"), pipe(p) {}
        bool open(const std::string& id) {
            output = juce::MidiOutput::openDevice(juce::String(id));
            return output != nullptr;
        }
        bool start() override {
            return output != nullptr && startThread(juce::Thread::Priority::high);
        }
        void stop() override {
            stopThread(-1); // The output handle is not destroyed until its sender has quiesced.
            if (output) {
                output->clearAllPendingMessages();
                output.reset();
            }
        }
        ~Connection() override { stop(); }

    private:
        void sendPanic() {
            if (!output) return;
            for (int channel = 1; channel <= 16; ++channel) {
                output->sendMessageNow(juce::MidiMessage::allSoundOff(channel));
                output->sendMessageNow(juce::MidiMessage::allNotesOff(channel));
                output->sendMessageNow(juce::MidiMessage::controllerEvent(channel, 64, 0));
            }
        }
        void send(const MidiOutputPipe::Event& event) {
            if (!output || event.session != pipe.session() || event.epoch != pipe.epoch()) return;
            const auto message = juce::MidiMessage(reinterpret_cast<const char*>(event.bytes.data()), event.size);
            output->sendMessageNow(message);
        }
        void run() override {
            auto appliedSession = pipe.session();
            auto appliedEpoch = pipe.epoch();
            MidiOutputPipe::Event event;
            while (!threadShouldExit()) {
                const auto latestSession = pipe.session();
                const auto latestEpoch = pipe.epoch();
                if (latestEpoch != appliedEpoch || latestSession != appliedSession) {
                    output->clearAllPendingMessages();
                    sendPanic();
                    appliedSession = latestSession;
                    appliedEpoch = latestEpoch;
                }
                if (pipe.popCompleted(event)) {
                    // Preserve the sample-time order in the bounded queue. Late
                    // events are sent immediately; future events wait here on
                    // the worker, never in the audio callback.
                    while (!threadShouldExit() && event.session == pipe.session() && event.epoch == pipe.epoch()) {
                        const auto remaining = event.timestampMs - juce::Time::getMillisecondCounterHiRes();
                        if (remaining <= 0.0) break;
                        wait(juce::jlimit(1, 10, static_cast<int>(std::ceil(remaining))));
                    }
                    if (!threadShouldExit()) send(event);
                } else wait(1);
            }
            sendPanic();
        }

        MidiOutputPipe& pipe;
        std::unique_ptr<juce::MidiOutput> output;
    };

public:
    std::vector<MidiOutputDevice> available() override {
        std::vector<MidiOutputDevice> result;
        for (const auto& d : juce::MidiOutput::getAvailableDevices())
            result.push_back({d.identifier.toStdString(), d.name.toStdString()});
        return result;
    }
    std::unique_ptr<MidiOutputConnection> open(const std::string& id, MidiOutputPipe& pipe) override {
        auto connection = std::make_unique<Connection>(pipe);
        if (!connection->open(id)) return {};
        return connection;
    }
};

class MidiOutputPanel final : public juce::Component {
public:
    explicit MidiOutputPanel(std::array<MidiOutputPipe, midiOutputTracks>& outputPipes, MidiOutputBackend* fakeBackend = nullptr)
        : pipes(outputPipes), backend(), deviceBackend(fakeBackend ? *fakeBackend : static_cast<MidiOutputBackend&>(backend)) {
        const auto available = deviceBackend.available();
        for (std::size_t i = 0; i < midiOutputTracks; ++i)
            managers[i] = std::make_unique<MidiOutputDeviceManager>(deviceBackend, pipes[i]);
        for (auto& outputManager : managers) outputManager->refresh(available);
        setName("Per-track MIDI output routing");
        addAndMakeVisible(label); label.setText("MIDI OUT", juce::dontSendNotification);
        addAndMakeVisible(track); track.setName("Track MIDI output target");
        for (std::size_t i = 0; i < midiOutputTracks; ++i) track.addItem("Track " + juce::String(static_cast<int>(i + 1)), static_cast<int>(i + 1));
        track.setSelectedId(1, juce::dontSendNotification);
        track.onChange = [this] { currentTrack = juce::jlimit(0, static_cast<int>(midiOutputTracks) - 1, track.getSelectedId() - 1); rebuild(); updateStatus(); };
        addAndMakeVisible(outputs); outputs.setName("MIDI output device");
        outputs.setTooltip("Choose the external MIDI port for this track. The internal instrument continues to play too.");
        outputs.onChange = [this] {
            auto target = targets[static_cast<std::size_t>(currentTrack)];
            const auto id = outputs.getSelectedId();
            if (id == 1) { target.deviceIdentifier.clear(); target.deviceName.clear(); }
            else if (id >= 2 && static_cast<std::size_t>(id - 2) < listed.size()) {
                const auto& device = listed[static_cast<std::size_t>(id - 2)];
                target.deviceIdentifier = device.identifier; target.deviceName = device.name;
                target.channel = channels.getSelectedId();
            } else return;
            if (onTargetChanged) onTargetChanged(currentTrack, target);
        };
        addAndMakeVisible(channels); channels.setName("Track MIDI output channel");
        for (int ch = 1; ch <= 16; ++ch) channels.addItem("Ch " + juce::String(ch), ch);
        channels.setTooltip("MIDI channel for every note and controller sent by this track.");
        channels.onChange = [this] {
            auto target = targets[static_cast<std::size_t>(currentTrack)];
            target.channel = channels.getSelectedId();
            if (onTargetChanged) onTargetChanged(currentTrack, target);
        };
        addAndMakeVisible(refresh); refresh.setButtonText("Refresh"); refresh.setName("Refresh and retry MIDI output");
        refresh.onClick = [this] { refreshDevices(true); };
        addAndMakeVisible(status); status.setName("MIDI output status");
        // The managers already hold the ports found at startup, so refreshDevices would see no change and leave the
        // list empty: fill it here.
        rebuild();
        updateStatus();
    }

    std::function<void(int, const MidiOutputTarget&)> onTargetChanged;

    void setTrackTargets(const std::array<MidiOutputTarget, midiOutputTracks>& next) {
        bool rebuildCurrent = false;
        for (std::size_t i = 0; i < midiOutputTracks; ++i) {
            const auto oldId = targets[i].deviceIdentifier;
            targets[i] = next[i];
            if (oldId != targets[i].deviceIdentifier) {
                if (targets[i].deviceIdentifier.isEmpty()) managers[i]->selectOff();
                else managers[i]->selectDevice(targets[i].deviceIdentifier.toStdString(), targets[i].deviceName.toStdString());
                if (static_cast<int>(i) == currentTrack) rebuildCurrent = true;
            }
        }
        if (rebuildCurrent) { rebuild(); updateStatus(); }
        else if (channels.getSelectedId() != targets[static_cast<std::size_t>(currentTrack)].channel)
            channels.setSelectedId(targets[static_cast<std::size_t>(currentTrack)].channel, juce::dontSendNotification);
    }

    void tick() {
        if (++ticks % 20 == 0) refreshDevices(false);
    }

    void resized() override {
        label.setBounds(0, 2, 58, 28);
        track.setBounds(60, 2, 88, 28);
        outputs.setBounds(152, 2, 220, 28);
        channels.setBounds(376, 2, 70, 28);
        refresh.setBounds(450, 2, 65, 28);
        status.setBounds(520, 2, juce::jmax(1, getWidth() - 520), 28);
    }

private:
    MidiOutputDeviceManager& manager() { return *managers[static_cast<std::size_t>(currentTrack)]; }
    void refreshDevices(bool retry) {
        bool changed = false;
        const auto available = deviceBackend.available();
        for (std::size_t i = 0; i < midiOutputTracks; ++i) {
            const auto previous = managers[i]->getState();
            const auto oldDevices = managers[i]->getDevices();
            managers[i]->refresh(available, retry);
            changed |= oldDevices != managers[i]->getDevices() || previous != managers[i]->getState();
        }
        if (changed || retry) rebuild();
        updateStatus();
    }
    void rebuild() {
        listed = manager().getDevices();
        outputs.clear(juce::dontSendNotification);
        outputs.addItem("None (off)", 1);
        int selected = 1;
        for (std::size_t i = 0; i < listed.size(); ++i) {
            auto title = juce::String(listed[i].name);
            int duplicateCount = 0;
            for (const auto& d : listed) if (d.name == listed[i].name) ++duplicateCount;
            if (duplicateCount > 1) title += " (port " + juce::String(static_cast<int>(i + 1)) + ")";
            outputs.addItem(title, static_cast<int>(i + 2));
            if (listed[i].identifier == manager().selectedIdentifier()) selected = static_cast<int>(i + 2);
        }
        if (!manager().selectedIdentifier().empty() && selected == 1) {
            outputs.addItem(juce::String(manager().selectedName()) + " (disconnected)", 10000);
            selected = 10000;
        }
        outputs.setSelectedId(selected, juce::dontSendNotification);
        channels.setSelectedId(targets[static_cast<std::size_t>(currentTrack)].channel, juce::dontSendNotification);
    }
    void updateStatus() {
        using State = MidiOutputDeviceManager::State;
        const auto state = manager().getState();
        const auto text = state == State::off ? juce::String("No MIDI output selected")
            : state == State::error ? juce::String("Open failed - Retry")
            : state == State::disconnected ? juce::String("Disconnected - waiting")
            : juce::String("Track ") + juce::String(currentTrack + 1) + " sends to " + manager().selectedName();
        status.setText("Track " + juce::String(currentTrack + 1) + ": " + text, juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, state == State::error || state == State::disconnected
            ? juce::Colour(0xffffc478) : juce::Colour(0xffc5d6df));
        status.setTooltip(state == State::error ? "Could not open this track's MIDI output. Click Refresh to retry."
            : state == State::disconnected ? "This track's output is disconnected. Notes are stopped; it will reconnect when the port returns."
            : "Track notes and controllers are queued to a dedicated output worker. Stopping or changing its port sends all-notes-off.");
    }

    std::array<MidiOutputPipe, midiOutputTracks>& pipes;
    JuceMidiOutputBackend backend;
    MidiOutputBackend& deviceBackend;
    std::array<std::unique_ptr<MidiOutputDeviceManager>, midiOutputTracks> managers;
    std::array<MidiOutputTarget, midiOutputTracks> targets{};
    std::vector<MidiOutputDevice> listed;
    juce::Label label, status;
    juce::ComboBox track, outputs, channels;
    juce::TextButton refresh;
    int currentTrack{};
    unsigned ticks{};
};

} // namespace alien
