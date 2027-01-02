#pragma once
#include "MidiOutputPanel.h"

// The MIDI OUT list shows the ports present when the app starts, and Refresh lists ones that appear later.
static void checkMidiOutputPanel() {
    struct Backend final : alien::MidiOutputBackend {
        struct Connection final : alien::MidiOutputConnection {
            bool start() override { return true; } void stop() override {}
        };
        std::vector<alien::MidiOutputDevice> devices{{"gs", "Microsoft GS Wavetable Synth"}, {"mpk", "MPK mini IV"}};
        std::vector<alien::MidiOutputDevice> available() override { return devices; }
        std::unique_ptr<alien::MidiOutputConnection> open(const std::string&, alien::MidiOutputPipe&) override {
            return std::make_unique<Connection>();
        }
    } backend;
    std::array<alien::MidiOutputPipe, alien::midiOutputTracks> pipes;
    alien::MidiOutputPanel panel(pipes, &backend);
    panel.setBounds(0, 0, 800, 32);
    juce::ComboBox* outputs = nullptr;
    juce::ToggleButton* midi2 = nullptr;
    for (auto* c : panel.getChildren()) {
        if (c->getName() == "MIDI output device") outputs = dynamic_cast<juce::ComboBox*>(c);
        if (c->getName() == "UMP MIDI 2.0 encode") midi2 = dynamic_cast<juce::ToggleButton*>(c);
    }
    require(outputs != nullptr, "the MIDI output list is there");
    require(midi2 != nullptr, "the MIDI 2.0 UMP opt-in toggle is there");
    require(outputs->getNumItems() == 3 && outputs->getItemText(2) == "MPK mini IV" && outputs->getSelectedId() == 1,
        "ports present at startup are listed after None");
    for (int i = 0; i < 25; ++i) panel.tick();
    require(outputs->getNumItems() == 3, "a refresh with the same ports keeps them listed");
    backend.devices.push_back({"loop", "Loop port"});
    for (int i = 0; i < 20; ++i) panel.tick();
    require(outputs->getNumItems() == 4 && outputs->getItemText(3) == "Loop port", "a port that appears later is listed");
    int changes = 0;
    panel.onTargetChanged = [&](int track, const alien::MidiOutputTarget& target) {
        ++changes;
        require(track == 0 && target.deviceIdentifier == "mpk", "choosing a listed port targets it");
    };
    outputs->setSelectedId(3, juce::sendNotificationSync);
    require(changes == 1, "choosing a port reports it once");

    // PARITY-19: the Clock and Timecode toggles show the track's output options and report a change once.
    juce::ToggleButton* clock = nullptr;
    juce::ToggleButton* timecode = nullptr;
    for (auto* c : panel.getChildren()) {
        if (c->getName() == "Send MIDI clock") clock = dynamic_cast<juce::ToggleButton*>(c);
        if (c->getName() == "Send MIDI Time Code") timecode = dynamic_cast<juce::ToggleButton*>(c);
    }
    require(clock != nullptr && timecode != nullptr, "the clock and timecode toggles are there");
    std::array<alien::MidiOutputTarget, alien::midiOutputTracks> targets{};
    panel.setTrackTargets(targets);
    require(!clock->isEnabled() && !timecode->isEnabled(), "a track with no output cannot send clock or timecode");
    targets[0] = {"mpk", "MPK mini IV", 1};
    targets[0].sendTimecode = true;
    panel.setTrackTargets(targets);
    require(clock->isEnabled() && !clock->getToggleState() && timecode->getToggleState(), "the toggles follow the track");
    int optionChanges = 0;
    panel.onOptionsChanged = [&](int track, const alien::MidiOutputTarget& target) {
        ++optionChanges;
        require(track == 0 && target.sendClock && target.sendTimecode, "a click keeps the other option");
    };
    clock->setToggleState(true, juce::sendNotificationSync);
    require(optionChanges == 1, "a toggle reports once");

    // UMP-capable fixture endpoints appear alongside MIDI 1.0 ports; open refuses cleanly when not UMP-capable.
    alien::midi2::FixtureUmpOutputBackend ump;
    ump.setEndpoints({{"ump-synth", "Fixture UMP", true}, {"no-ump", "Plain", false}});
    Backend midi1;
    midi1.devices = {{"gs", "Microsoft GS Wavetable Synth"}};
    std::array<alien::MidiOutputPipe, alien::midiOutputTracks> umpPipes;
    alien::MidiOutputPanel umpPanel(umpPipes, &midi1, &ump);
    umpPanel.setBounds(0, 0, 900, 32);
    juce::ComboBox* umpOutputs = nullptr;
    for (auto* c : umpPanel.getChildren())
        if (c->getName() == "MIDI output device") umpOutputs = dynamic_cast<juce::ComboBox*>(c);
    require(umpOutputs != nullptr && umpOutputs->getNumItems() == 3, "MIDI 1.0 plus one UMP-capable endpoint are listed");
    require(umpOutputs->getItemText(2).contains("UMP"), "UMP endpoints are marked in the list");
    int umpChanges = 0;
    umpPanel.onTargetChanged = [&](int, const alien::MidiOutputTarget& target) {
        ++umpChanges;
        require(alien::midi2::isUmpOutputId(target.deviceIdentifier.toStdString()), "choosing UMP stores a ump: id");
    };
    umpOutputs->setSelectedId(3, juce::sendNotificationSync);
    require(umpChanges == 1, "choosing a UMP endpoint reports it once");

    // The app's bridge takes the MIDI 2.0 backend of each system, and none of the MIDI 1.0 ones.
    using Bridge = alien::midi2::JuceUmpSdk;
    static_assert(Bridge::carriesUmp(juce::ump::Backend::wms) && Bridge::carriesUmp(juce::ump::Backend::coremidi)
        && Bridge::carriesUmp(juce::ump::Backend::alsa));
    static_assert(!Bridge::carriesUmp(juce::ump::Backend::winmm) && !Bridge::carriesUmp(juce::ump::Backend::winrt)
        && !Bridge::carriesUmp(juce::ump::Backend::android));

    // Without a ready UMP backend, UMP targets are not listed and open refuses.
    alien::midi2::WindowsUmpOutputBackend refused;
    refused.setProbeOverride(alien::midi2::Availability::sdkRuntimeUnavailable);
    Backend midiOnly;
    std::array<alien::MidiOutputPipe, alien::midiOutputTracks> refusedPipes;
    alien::MidiOutputPanel refusedPanel(refusedPipes, &midiOnly, &refused);
    juce::ComboBox* refusedOutputs = nullptr;
    for (auto* c : refusedPanel.getChildren())
        if (c->getName() == "MIDI output device") refusedOutputs = dynamic_cast<juce::ComboBox*>(c);
    require(refusedOutputs != nullptr && refusedOutputs->getNumItems() == 3, "refused UMP probe lists only MIDI 1.0 ports");
    juce::Label* refusedStatus = nullptr;
    for (auto* c : refusedPanel.getChildren())
        if (c->getName() == "MIDI output status") refusedStatus = dynamic_cast<juce::Label*>(c);
    require(refusedStatus != nullptr && refusedStatus->getTooltip().contains("UMP"),
        "status tooltip reports UMP availability when the backend refuses");

    std::cout << "MIDI output list (startup ports, later ports, UMP endpoints, refuse) passed\n";
}
