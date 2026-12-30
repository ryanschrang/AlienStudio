#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Midi2JuceUmp.h"
#include "Midi2UmpOutput.h"
#include "MidiOutputDeviceManager.h"
#include "MidiOutputTarget.h"
#include "SessionCapacity.h"
#include <array>
#include <atomic>
#include <cmath>
#include <functional>
#include <utility>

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
            result.push_back({d.identifier.toStdString(), d.name.toStdString(), false});
        return result;
    }
    std::unique_ptr<MidiOutputConnection> open(const std::string& id, MidiOutputPipe& pipe) override {
        auto connection = std::make_unique<Connection>(pipe);
        if (!connection->open(id)) return {};
        return connection;
    }
};

// Worker that drains MidiOutputPipe through Midi2UmpOutput encode into a UMP connection.
class UmpMidiOutputConnection final : public MidiOutputConnection, private juce::Thread {
public:
    UmpMidiOutputConnection(MidiOutputPipe& p, std::unique_ptr<midi2::UmpOutputConnection> connection,
                            std::atomic<std::uint8_t>& modeFlag)
        : juce::Thread("Alien UMP MIDI output"), pipe(p), ump(std::move(connection)), mode(modeFlag) {}
    bool start() override { return ump != nullptr && startThread(juce::Thread::Priority::high); }
    void stop() override {
        stopThread(-1);
        if (ump) {
            sendPanic();
            ump->close();
            ump.reset();
        }
    }
    ~UmpMidiOutputConnection() override { stop(); }

private:
    midi2::UmpMode currentMode() const noexcept {
        return mode.load(std::memory_order_acquire) != 0 ? midi2::UmpMode::midi2 : midi2::UmpMode::midi1;
    }
    void sendPanic() {
        if (!ump) return;
        const auto umpMode = currentMode();
        for (int channel = 0; channel < 16; ++channel) {
            const std::uint8_t soundOff[3] = {static_cast<std::uint8_t>(0xb0 | channel), 120, 0};
            const std::uint8_t notesOff[3] = {static_cast<std::uint8_t>(0xb0 | channel), 123, 0};
            const std::uint8_t sustain[3] = {static_cast<std::uint8_t>(0xb0 | channel), 64, 0};
            midi2::sendMidi1Bytes(*ump, soundOff, 3, umpMode);
            midi2::sendMidi1Bytes(*ump, notesOff, 3, umpMode);
            midi2::sendMidi1Bytes(*ump, sustain, 3, umpMode);
        }
    }
    void send(const MidiOutputPipe::Event& event) {
        if (!ump || event.session != pipe.session() || event.epoch != pipe.epoch()) return;
        midi2::sendMidi1Bytes(*ump, event.bytes.data(), event.size, currentMode());
    }
    void run() override {
        auto appliedSession = pipe.session();
        auto appliedEpoch = pipe.epoch();
        MidiOutputPipe::Event event;
        while (!threadShouldExit()) {
            const auto latestSession = pipe.session();
            const auto latestEpoch = pipe.epoch();
            if (latestEpoch != appliedEpoch || latestSession != appliedSession) {
                sendPanic();
                appliedSession = latestSession;
                appliedEpoch = latestEpoch;
            }
            if (pipe.popCompleted(event)) {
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
    std::unique_ptr<midi2::UmpOutputConnection> ump;
    std::atomic<std::uint8_t>& mode;
};

// MIDI 1.0 ports via JUCE; UMP-capable endpoints via Midi2UmpOutput (#886).
class HybridMidiOutputBackend final : public MidiOutputBackend {
public:
    HybridMidiOutputBackend(MidiOutputBackend& midi1, midi2::UmpOutputBackend& ump,
                            std::atomic<std::uint8_t>& modeFlag)
        : midi1Backend(midi1), umpBackend(ump), mode(modeFlag) {}

    std::vector<MidiOutputDevice> available() override {
        auto result = midi1Backend.available();
        lastUmp = umpBackend.probe();
        if (lastUmp != midi2::Availability::ready) return result;
        for (const auto& endpoint : umpBackend.available()) {
            if (!endpoint.umpCapable) continue;
            result.push_back({midi2::makeUmpOutputId(endpoint.identifier),
                              endpoint.name + " (UMP)",
                              true});
        }
        return result;
    }

    std::unique_ptr<MidiOutputConnection> open(const std::string& id, MidiOutputPipe& pipe) override {
        if (!midi2::isUmpOutputId(id)) return midi1Backend.open(id, pipe);
        lastUmp = umpBackend.probe();
        if (lastUmp != midi2::Availability::ready) return {};
        auto connection = umpBackend.open(std::string(midi2::stripUmpOutputId(id)));
        lastUmp = connection ? midi2::Availability::ready : umpBackend.lastRefuse();
        if (!connection) {
            if (lastUmp == midi2::Availability::ready) lastUmp = midi2::Availability::openFailed;
            return {};
        }
        return std::make_unique<UmpMidiOutputConnection>(pipe, std::move(connection), mode);
    }

    midi2::Availability lastUmpAvailability() const noexcept { return lastUmp; }
    midi2::UmpOutputBackend& ump() noexcept { return umpBackend; }

private:
    MidiOutputBackend& midi1Backend;
    midi2::UmpOutputBackend& umpBackend;
    std::atomic<std::uint8_t>& mode;
    midi2::Availability lastUmp{midi2::Availability::osNotSupported};
};

class MidiOutputPanel final : public juce::Component {
public:
    explicit MidiOutputPanel(std::array<MidiOutputPipe, midiOutputTracks>& outputPipes,
                             MidiOutputBackend* fakeBackend = nullptr,
                             midi2::UmpOutputBackend* fakeUmpBackend = nullptr)
        : pipes(outputPipes),
          midi1Owned(),
          umpOwned(),
          midi1Ref(fakeBackend ? *fakeBackend : static_cast<MidiOutputBackend&>(midi1Owned)),
          umpRef(fakeUmpBackend ? *fakeUmpBackend : static_cast<midi2::UmpOutputBackend&>(umpOwned)),
          hybrid(midi1Ref, umpRef, umpMidi2Mode),
          deviceBackend(hybrid) {
        umpOwned.setSdk(&umpSdk);   // before the first listing, so MIDI 2.0 outputs are in it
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
        outputs.setTooltip("Choose the external MIDI port for this track. UMP-capable endpoints are marked (UMP). The internal instrument continues to play too.");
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
        addAndMakeVisible(umpMidi2); umpMidi2.setButtonText("MIDI 2"); umpMidi2.setName("UMP MIDI 2.0 encode");
        umpMidi2.setTooltip("Opt-in: when this track sends to a UMP output, encode as MIDI 2.0 channel-voice packets. Off keeps MIDI 1.0 protocol in UMP. Ignored for MIDI 1.0 ports.");
        umpMidi2.onClick = [this] {
            umpMidi2Mode.store(umpMidi2.getToggleState() ? 1 : 0, std::memory_order_release);
        };
        addAndMakeVisible(refresh); refresh.setButtonText("Refresh"); refresh.setName("Refresh and retry MIDI output");
        refresh.onClick = [this] { refreshDevices(true); };
        addAndMakeVisible(status); status.setName("MIDI output status");
        addOption(clock, "Clock", "Send MIDI clock",
            "Send MIDI clock and start/stop to this track's output, so external gear follows the project tempo.");
        addOption(timecode, "Timecode", "Send MIDI Time Code",
            "Send MIDI Time Code (30 frames a second) to this track's output, so video or tape gear follows the position.");
        // The managers already hold the ports found at startup, so refreshDevices would see no change and leave the
        // list empty: fill it here.
        rebuild();
        updateStatus();
    }

    std::function<void(int, const MidiOutputTarget&)> onTargetChanged;
    std::function<void(int, const MidiOutputTarget&)> onOptionsChanged;   // PARITY-19: clock or timecode switched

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
        showOptions();
    }

    void tick() {
        if (++ticks % 20 == 0) refreshDevices(false);
    }

    bool umpMidi2Enabled() const noexcept { return umpMidi2Mode.load(std::memory_order_acquire) != 0; }
    HybridMidiOutputBackend& hybridBackend() noexcept { return hybrid; }

    void resized() override {
        label.setBounds(0, 2, 58, 28);
        track.setBounds(60, 2, 80, 28);
        outputs.setBounds(144, 2, 200, 28);
        channels.setBounds(348, 2, 64, 28);
        umpMidi2.setBounds(416, 2, 62, 28);
        refresh.setBounds(482, 2, 60, 28);
        status.setBounds(546, 2, juce::jmax(1, getWidth() - 546), 28);
        clock.setBounds(60, 34, 90, 28);
        timecode.setBounds(154, 34, 110, 28);
    }

private:
    void addOption(juce::ToggleButton& toggle, const char* text, const char* name, const char* tip) {
        addAndMakeVisible(toggle); toggle.setButtonText(text); toggle.setName(name); toggle.setTooltip(tip);
        toggle.onClick = [this] {
            auto target = targets[static_cast<std::size_t>(currentTrack)];
            target.sendClock = clock.getToggleState();
            target.sendTimecode = timecode.getToggleState();
            if (onOptionsChanged) onOptionsChanged(currentTrack, target);
        };
    }
    void showOptions() {
        const auto& target = targets[static_cast<std::size_t>(currentTrack)];
        const bool on = target.deviceIdentifier.isNotEmpty();
        clock.setEnabled(on); timecode.setEnabled(on);
        clock.setToggleState(target.sendClock, juce::dontSendNotification);
        timecode.setToggleState(target.sendTimecode, juce::dontSendNotification);
    }
    MidiOutputDeviceManager& manager() { return *managers[static_cast<std::size_t>(currentTrack)]; }
    void refreshDevices(bool retry) {
        bool changed = false;
        if (retry) {
            if (auto* windows = dynamic_cast<midi2::WindowsUmpOutputBackend*>(&umpRef))
                windows->invalidateProbe();
        }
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
        showOptions();
    }
    void updateStatus() {
        using State = MidiOutputDeviceManager::State;
        const auto state = manager().getState();
        const bool umpTarget = midi2::isUmpOutputId(manager().selectedIdentifier());
        juce::String text;
        if (state == State::off) text = "No MIDI output selected";
        else if (state == State::error) {
            text = "Open failed - Retry";
            if (umpTarget) {
                text += " (";
                text += midi2::availabilityMessageOut(hybrid.lastUmpAvailability());
                text += ")";
            }
        } else if (state == State::disconnected) text = "Disconnected - waiting";
        else {
            text = "Track " + juce::String(currentTrack + 1) + " sends to " + manager().selectedName();
            if (umpTarget) text += umpMidi2Enabled() ? " [UMP MIDI 2]" : " [UMP]";
        }
        status.setText("Track " + juce::String(currentTrack + 1) + ": " + text, juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, state == State::error || state == State::disconnected
            ? juce::Colour(0xffffc478) : juce::Colour(0xffc5d6df));
        juce::String tip = state == State::error
            ? (umpTarget
                   ? juce::String(midi2::availabilityMessageOut(hybrid.lastUmpAvailability()))
                         + " Click Refresh to retry."
                   : juce::String("Could not open this track's MIDI output. Click Refresh to retry."))
            : state == State::disconnected
                ? "This track's output is disconnected. Notes are stopped; it will reconnect when the port returns."
                : "Track notes and controllers are queued to a dedicated output worker. Stopping or changing its port sends all-notes-off.";
        tip += " UMP: ";
        tip += midi2::availabilityMessageOut(umpRef.probe());
        status.setTooltip(tip);
    }

    std::array<MidiOutputPipe, midiOutputTracks>& pipes;
    JuceMidiOutputBackend midi1Owned;
    midi2::JuceUmpSdk umpSdk;
    midi2::WindowsUmpOutputBackend umpOwned;
    MidiOutputBackend& midi1Ref;
    midi2::UmpOutputBackend& umpRef;
    std::atomic<std::uint8_t> umpMidi2Mode{0};
    HybridMidiOutputBackend hybrid;
    MidiOutputBackend& deviceBackend;
    std::array<std::unique_ptr<MidiOutputDeviceManager>, midiOutputTracks> managers;
    std::array<MidiOutputTarget, midiOutputTracks> targets{};
    std::vector<MidiOutputDevice> listed;
    juce::Label label, status;
    juce::ComboBox track, outputs, channels;
    juce::ToggleButton umpMidi2, clock, timecode;
    juce::TextButton refresh;
    int currentTrack{};
    unsigned ticks{};
};

} // namespace alien
