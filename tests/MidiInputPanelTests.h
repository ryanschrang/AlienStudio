#pragma once
#include "MidiInputPanel.h"
#include "MidiPadBankPanel.h"

static void checkMidiInputPanel() {
    struct Backend final : alien::MidiInputBackend {
        struct Connection final : alien::MidiInputConnection {
            void start() override {} void stop() override {}
        };
        std::vector<alien::MidiInputDevice> devices{{"a", "USB Keys"}, {"b", "USB Keys"}};
        bool fail{};
        std::string lastOpened;
        std::vector<alien::MidiInputDevice> available() override { return devices; }
        std::unique_ptr<alien::MidiInputConnection> open(const std::string& id, alien::MidiInputPipe&, alien::MidiInputPipe::Token) override {
            lastOpened = id;
            if (fail) return {};
            return std::make_unique<Connection>();
        }
    } backend;
    alien::MidiInputPipe pipe;
    alien::MidiInputPanel panel(pipe, &backend);
    juce::Component host;
    host.setBounds(0, 0, 680, 120); host.addAndMakeVisible(panel); panel.setBounds(10, 10, 660, 72);
    host.addToDesktop(0); host.setVisible(true); host.getPeer()->handleFocusGain(); pump();
    auto control = [&](const juce::String& name) -> juce::Component* {
        for (auto* c : panel.getChildren()) if (c->getName() == name) return c;
        require(false, "missing accessible MIDI input control"); return nullptr;
    };
    auto* inputs = dynamic_cast<juce::ComboBox*>(control("MIDI input device"));
    auto* status = dynamic_cast<juce::Label*>(control("MIDI input status and activity"));
    auto* test = dynamic_cast<juce::Button*>(control("MIDI test note C4"));
    auto* sustain = dynamic_cast<juce::Button*>(control("MIDI test sustain pedal"));
    auto* retry = dynamic_cast<juce::Button*>(control("Refresh and retry MIDI input"));
    require(inputs && status && test && sustain && retry && inputs->getNumItems() == 4,
        "MIDI UI lists None, test input and friendly device names");
    require(inputs->getItemText(2) != inputs->getItemText(3), "equal-name controllers have distinguishable port labels");
    inputs->setSelectedId(2, juce::sendNotificationSync); pump();
    require(test->isShowing() && sustain->isShowing(), "hardware-free test controls appear only for Test input");
    int ons{}, offs{};
    auto send = [&](int note, float v, int) { if (note >= 0) { if (v > 0) ++ons; else ++offs; } };
    sustain->triggerClick(); pump();
    test->triggerClick();
    for (int i = 0; i < 12; ++i) pump(); // JUCE's simulated button press includes a timed down/up flash.
    pipe.process(send); panel.tick();
    require(ons == 1 && offs == 0 && pipe.isNoteOn(60) && status->getText().containsIgnoreCase("Key input"),
        "test button uses real MIDI note/CC64 path and activity indicator");
    sustain->triggerClick(); pump(); pipe.process(send);
    require(offs == 1 && !pipe.isNoteOn(60), "test sustain off releases the note");
    inputs->grabKeyboardFocus(); host.getPeer()->handleKeyPress(juce::KeyPress(juce::KeyPress::tabKey)); pump();
    require(panel.hasKeyboardFocus(true) && !inputs->hasKeyboardFocus(false), "MIDI controls preserve accessible Tab navigation");
    inputs->setSelectedId(3, juce::sendNotificationSync); pump();
    require(!test->isShowing() && status->getText().containsIgnoreCase("connected"), "selecting hardware hides simulator controls");
    backend.devices.erase(backend.devices.begin()); panel.refreshDevices();
    require(inputs->getText().containsIgnoreCase("disconnected") && status->getText().containsIgnoreCase("disconnected"),
        "unplug retains selected controller with an explicit disconnected state");
    backend.devices.push_back({"a", "USB Keys"}); panel.refreshDevices();
    require(!inputs->getText().containsIgnoreCase("disconnected"), "reconnection restores the same identifier after list reorder");
    backend.fail = true; inputs->setSelectedId(3, juce::sendNotificationSync); pump();
    require(status->getText().containsIgnoreCase("failed"), "open error is visible with retry guidance");
    backend.fail = false; retry->triggerClick(); pump();
    require(status->getText().containsIgnoreCase("connected"), "Refresh retries a failed open");
    backend.devices.push_back({"daw", "MIDIIN2 (MPK mini IV)"});
    backend.devices.push_back({"performance", "MPK mini IV"});
    require(panel.connectMpkPads().contains("connected") && backend.lastOpened == "performance",
            "Connect Mini IV chooses the Windows performance endpoint");
    backend.devices.push_back({"mpd", "Akai Professional MPD218"});
    require(panel.connectMpd218Pads().contains("connected") && backend.lastOpened == "mpd",
            "Connect MPD218 enables its own MIDI endpoint");
    backend.devices.push_back({"novDaw", "MIDIIN2 (FLkey Mini MK2 MIDI)"});
    backend.devices.push_back({"novPerformance", "FLkey Mini MK2 25 MIDI In"});
    require(panel.connectFlkeyPads().contains("connected") && backend.lastOpened == "novPerformance",
            "Connect FLkey enables the performance endpoint instead of the HUI port");
    auto* profile = dynamic_cast<juce::ComboBox*>(control("MIDI controller profile"));
    auto* assignments = dynamic_cast<juce::ComboBox*>(control("MIDI pad or knob assignment"));
    require(profile && assignments && profile->getNumItems() == 7, "profile picker contains MPD218 and FLkey Mini");
    profile->setSelectedId(6, juce::sendNotificationSync);
    require(assignments->getNumItems() == 66 && assignments->getItemText(47) == "Pad C 16"
        && assignments->getItemText(65) == "Knob C 6", "MPD editor shows all hardware banks");
    profile->setSelectedId(5, juce::sendNotificationSync);
    require(assignments->getNumItems() == 24, "switching to MPK restores its assignment count");
    profile->setSelectedId(7, juce::sendNotificationSync);
    require(assignments->getNumItems() == 0 && !assignments->isEnabled(),
            "FLkey profile directs custom controls to MIDI Learn");
    for (auto* c : panel.getChildren()) if (c->isVisible())
        require(panel.getLocalBounds().contains(c->getBounds()), "MIDI controls fit the smallest app width");
    host.removeFromDesktop();
    std::cout << "PASS: MIDI selector, simulated sustain, activity, hot-plug, errors/retry and accessible layout\n";
}

static void checkMidiPadBankPanel() {
    using Bank = alien::MidiPadBank;
    Bank bank;
    std::array<int, Bank::size> colours{};
    alien::MidiPadBankPanel padBank(bank, colours);
    auto find = [&](const juce::String& name) -> juce::Component* {
        for (auto* control : padBank.getChildren()) if (control->getName() == name) return control;
        require(false, "pad bank control is accessible");
        return nullptr;
    };
    auto* mode = dynamic_cast<juce::ComboBox*>(find("Pad Bank MIDI mode"));
    auto* count = dynamic_cast<juce::ComboBox*>(find("Pads per bank"));
    auto* banks = dynamic_cast<juce::ComboBox*>(find("Session pad bank"));
    auto* first = dynamic_cast<juce::TextButton*>(find("Pad 1"));
    auto* last = dynamic_cast<juce::TextButton*>(find("Pad 16"));
    require(mode && count && banks && first && last, "pad bank controls exist");
    padBank.onMode = [&](Bank::Mode selected) { bank.setMode(selected); };
    int launches = 0, drums = 0, synths = 0, padIndex = -1, sceneOffset = -1;
    padBank.onPlay = [&](int index) {
        padIndex = index;
        if (bank.getMode() == Bank::Mode::clips) ++launches;
        if (bank.getMode() == Bank::Mode::drums) ++drums;
        if (bank.getMode() == Bank::Mode::synth) ++synths;
    };
    padBank.onFirstScene = [&](int offset) { sceneOffset = offset; };
    padBank.onUseSelectedScene = [&] { padBank.setFirstScene(12); };
    std::array<juce::String, Bank::size> labels{};
    auto refresh = [&] { padBank.update("Track 1", labels, 32, true, 0); };
    refresh();
    require(!last->isVisible(), "8 pads initially hide Bank B");
    auto* layout = dynamic_cast<juce::ComboBox*>(find("Load hardware pad layout"));
    auto* connectMpd = dynamic_cast<juce::TextButton*>(find("Connect MPD218"));
    require(layout && connectMpd, "MPD layout and connection controls are visible");
    layout->setSelectedId(2, juce::sendNotificationSync);
    require(bank.count() == 16 && bank.binding(15) == 9 * 128 + 51, "MPD layout uses sixteen pads");
    count->setSelectedId(8, juce::sendNotificationSync);
    padBank.onConnectMpd = [] { return juce::String("MPD218 connected. Hit a pad in Note mode."); };
    connectMpd->onClick();
    require(bank.count() == 16, "MPD quick connection shows all sixteen physical pads");
    auto* connectFlkey = dynamic_cast<juce::TextButton*>(find("Connect FLkey"));
    require(connectFlkey && padBank.getLocalBounds().contains(connectFlkey->getBounds()),
            "FLkey connection button fits the Pad Bank");
    count->setSelectedId(8, juce::sendNotificationSync);
    padBank.onConnectFlkey = [] { return juce::String("FLkey 2 Mini connected. Choose a layout or use MIDI Learn."); };
    connectFlkey->onClick();
    require(bank.count() == 16 && bank.binding(15) == 9 * 128 + 51,
            "FLkey quick connection shows all 16 pads while retaining bindings");
    layout->setSelectedId(5, juce::sendNotificationSync);
    require(bank.count() == 16 && bank.binding(0) == 9 * 128 + 84 && bank.binding(15) == 9 * 128 + 99,
            "FLkey chromatic layout maps channel 10");
    count->setSelectedId(16, juce::sendNotificationSync);
    refresh();
    require(last->isVisible() && padBank.getLocalBounds().contains(last->getBounds()), "16 pads display both MPK banks");
    mode->setSelectedId(3, juce::sendNotificationSync);
    refresh();
    banks->setSelectedId(17, juce::sendNotificationSync);
    require(sceneOffset == 16, "page two maps from scene 17");
    for (auto* control : padBank.getChildren()) {
        auto* button = dynamic_cast<juce::TextButton*>(control);
        if (button && button->getButtonText() == "Use selected clip") button->onClick();
    }
    require(sceneOffset == 12, "the selected clip is moved to the first virtual pad");
    first->onClick();
    mode->setSelectedId(2, juce::sendNotificationSync);
    last->onClick();
    require(padIndex == 15, "clicking the last visible pad plays pad 16");
    mode->setSelectedId(4, juce::sendNotificationSync);
    first->onClick();
    require(launches == 1 && drums == 1 && synths == 1, "clicks dispatch clip, drum sample and instrument play actions");
}
