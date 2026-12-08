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
    for (auto* c : panel.getChildren()) if (c->getName() == "MIDI output device") outputs = dynamic_cast<juce::ComboBox*>(c);
    require(outputs != nullptr, "the MIDI output list is there");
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
    std::cout << "MIDI output list (startup ports, later ports, choosing one) passed\n";
}
