#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include "DjMidiTap.h"
#include "MidiInputDeviceManager.h"
#include "Midi2JuceUmp.h"
#include "MidiControllerProfile.h"
#include "MidiPadBank.h"
#include "StepInput.h"
#include "DrumSampler.h"
#include "SysExPanel.h"
#include "WindowChrome.h"

namespace alien {
class JuceMidiInputBackend final : public MidiInputBackend {
    class Connection final : public MidiInputConnection, private juce::MidiInputCallback {
    public:
        Connection(const std::atomic<const dj::MidiTap*>& tap, MidiInputPipe& p, MidiInputPipe::Token t, MidiControllerProfile& configured, MidiPadBank& bank,
                   MidiControllerFamily family, bool chromaticPort, sysex::Capture* librarian, step::Queue* steps)
            : djTap(tap), pipe(p), profile(configured), pads(bank), sysexCapture(librarian), stepQueue(steps), token(t),
              detectedFamily(family), chromaticPerformancePort(chromaticPort) {}
        bool open(const std::string& id) { input = juce::MidiInput::openDevice(juce::String(id), this); return input != nullptr; }
        ~Connection() override { stop(); }
        void start() override { if (input && !started) { started = true; input->start(); } }
        void stop() override { if (input && started) { input->stop(); started = false; } }
    private:
        void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override {
            const auto* bytes = message.getRawData();
            const double arrivalMs = midi2::arrivalMs(message.getTimeStamp(), juce::Time::getMillisecondCounterHiRes());
            const auto rawSize = message.getRawDataSize();
            if (rawSize > 0 && static_cast<std::uint8_t>(bytes[0]) == 0xf0 && sysexCapture != nullptr)
                sysexCapture->offer(reinterpret_cast<const std::uint8_t*>(bytes), static_cast<std::size_t>(rawSize));
            if (rawSize > 0 && static_cast<std::uint8_t>(bytes[0]) >= 0xf0) {
                pipe.pushSystem(token, reinterpret_cast<const std::uint8_t*>(bytes), static_cast<std::size_t>(rawSize), arrivalMs);
                return;
            }
            if (rawSize == 0) return;
            const int type = bytes[0] & 0xf0;
            if (type == 0xc0 || type == 0xd0) {
                if (rawSize == 2) pipe.push(token, bytes[0], bytes[1], 0, arrivalMs);
                return;
            }
            if (rawSize != 3) return;
            const int channel = bytes[0] & 0x0f;
            const int mapped = profile.translateForDevice(detectedFamily, bytes[0], bytes[1], bytes[2]);
            if (type == 0x80 || type == 0x90) {
                const bool on = type == 0x90 && bytes[2] != 0;
                // DJ-06: a pad the DJ window wants skips the Pad Bank and step entry.
                if (djClaim.claim(djTap.load(std::memory_order_acquire), channel, mapped, on)) {
                    pipe.push(token, bytes[0], mapped, bytes[2], arrivalMs);
                    return;
                }
                const auto route = heldPads.route(pads, channel, bytes[1], on, bytes[2], chromaticPerformancePort, mapped);
                if (route.releasePitch >= 0) pipe.push(token, 0x80 | channel, route.releasePitch, 0, arrivalMs);
                if (route.current == MidiPadBank::forward && stepQueue != nullptr)
                    stepQueue->offer(bytes[1], on ? bytes[2] / 127.0f : 0.0f);
                if (route.pitch >= 0) pipe.push(token, bytes[0], route.pitch, bytes[2], arrivalMs);
                return;
            }
            if (type == 0xa0) {
                const int pitch = heldPads.pressurePitch(channel, bytes[1], mapped);
                if (pitch >= 0) pipe.push(token, bytes[0], pitch, bytes[2], arrivalMs);
                return;
            }
            pipe.push(token, bytes[0], mapped, bytes[2], arrivalMs);
        }
        const std::atomic<const dj::MidiTap*>& djTap;
        dj::PadClaim djClaim;
        MidiInputPipe& pipe;
        MidiControllerProfile& profile;
        MidiPadBank& pads;
        MidiPadBank::HeldNotes heldPads;
        sysex::Capture* sysexCapture{};
        step::Queue* stepQueue{};
        MidiInputPipe::Token token;
        const MidiControllerFamily detectedFamily;
        const bool chromaticPerformancePort;
        std::unique_ptr<juce::MidiInput> input;
        bool started{};
    };
public:
    JuceMidiInputBackend(MidiControllerProfile& configured, MidiPadBank& bank, sysex::Capture* librarian = nullptr, step::Queue* steps = nullptr)
        : profile(configured), pads(bank), sysexCapture(librarian), stepQueue(steps) {}
    std::vector<MidiInputDevice> available() override {
        std::vector<MidiInputDevice> result;
        for (const auto& d : juce::MidiInput::getAvailableDevices())
            result.push_back({d.identifier.toStdString(), d.name.toStdString()});
        return result;
    }
    std::unique_ptr<MidiInputConnection> open(const std::string& id, MidiInputPipe& pipe, MidiInputPipe::Token token) override {
        std::string name=id;
        for(const auto& device:available()) if(device.identifier==id) {name=device.name;break;}
        auto connection = std::make_unique<Connection>(djTap, pipe, token, profile, pads, recognizeMidiController(name),
            isMpkPerformancePort(name) || isMpd218Port(name), sysexCapture, stepQueue);
        if (!connection->open(id)) return {};
        return connection;
    }
    void setDjTap(const dj::MidiTap* tap) noexcept { djTap.store(tap, std::memory_order_release); }
private:
    std::atomic<const dj::MidiTap*> djTap{};
    MidiControllerProfile& profile;
    MidiPadBank& pads;
    sysex::Capture* sysexCapture{};
    step::Queue* stepQueue{};
};

// Entire component and manager run on the message thread. MIDI callbacks only
// write compact messages into the pipe; the audio callback owns MIDI gates.
class MidiInputPanel final : public juce::Component {
public:
    explicit MidiInputPanel(MidiInputPipe& p, MidiInputBackend* fakeBackend = nullptr)
        : pipe(p), backend(profile, padBank, sysexCapture.get(), stepInput.get()), manager(fakeBackend ? *fakeBackend : backend, pipe) {
        umpSdk.setSysexSink([capture = sysexCapture](const std::uint8_t* data, std::size_t size) { capture->offer(data, size); });
        umpBackend.setSdk(&umpSdk);
        umpManager.refresh();
        setName("MIDI input and device management");
        addAndMakeVisible(label); label.setText("MIDI", juce::dontSendNotification);
        addAndMakeVisible(inputs); inputs.setName("MIDI input device");
        inputs.setTooltip("Select a USB MIDI input, None, or the built-in test input. All 16 MIDI channels play the current synth preset.");
        inputs.onChange = [this] {
            resetTestButtons();
            const int id = inputs.getSelectedId();
            if (id >= umpIdBase && static_cast<std::size_t>(id - umpIdBase) < listedUmp.size()) {
                const auto endpoint = listedUmp[static_cast<std::size_t>(id - umpIdBase)].identifier;
                manager.selectOff();   // the two kinds of input share the first port
                umpManager.selectEndpoint(endpoint);
                clearActivity(); rebuild(); updateStatus();
                return;
            }
            if (id != umpGoneId) umpManager.selectOff();
            if (id == 1) manager.selectOff();
            else if (id == 2) manager.selectTest();
            else if (id >= 3 && static_cast<std::size_t>(id - 3) < listed.size())
                manager.selectDevice(listed[static_cast<std::size_t>(id - 3)].identifier);
            profile.select(profile.requested(),manager.selectedName());
            clearActivity();
            rebuild(); updateStatus();
        };
        addAndMakeVisible(ports); ports.setButtonText("Ports…"); ports.setName("Enable MIDI input ports");
        ports.setTooltip("Enable several MIDI controllers at the same time");
        ports.onClick = [this] {
            manager.refresh();
            juce::PopupMenu menu;
            const auto& available = manager.getDevices();
            for (std::size_t i = 0; i < available.size(); ++i) {
                auto title = juce::String(available[i].name);
                int duplicates = 0;
                for (const auto& item : available) if (item.name == available[i].name) ++duplicates;
                if (duplicates > 1) title += " (port " + juce::String(static_cast<int>(i + 1)) + ")";
                menu.addItem(static_cast<int>(i + 1), title, true, manager.isEnabled(available[i].identifier));
            }
            if (available.empty()) menu.addItem(1, "No MIDI devices found", false);
            juce::Component::SafePointer<MidiInputPanel> safe(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&ports), [safe](int choice) {
                if (safe == nullptr || choice <= 0 || static_cast<std::size_t>(choice) > safe->manager.getDevices().size()) return;
                const auto id = safe->manager.getDevices()[static_cast<std::size_t>(choice - 1)].identifier;
                safe->umpManager.selectOff();
                safe->manager.enableDevice(id, !safe->manager.isEnabled(id));
                safe->manager.refresh(); safe->clearActivity(); safe->updateStatus(); safe->rebuild();
            });
        };
        addAndMakeVisible(refresh); refresh.setButtonText("Refresh"); refresh.setName("Refresh and retry MIDI input");
        refresh.setTooltip("Scan for controllers and reconnect the selected input; releases its held notes");
        refresh.onClick = [this] { refreshDevices(true); };
        addChildComponent(testNote); testNote.setButtonText("Test C4"); testNote.setName("MIDI test note C4");
        testNote.setTooltip("In Test input mode, hold this button to send C4 at velocity 100. Release to send note-off.");
        testNote.onStateChange = [this] {
            const bool down = testNote.isDown();
            if (!down) testBlocked = false;
            if (testBlocked) return;
            if (down != testDown) { testDown = down; manager.sendTest(down ? 0x90 : 0x80, 60, down ? 100 : 0); }
        };
        addChildComponent(sustain); sustain.setButtonText("Sustain"); sustain.setName("MIDI test sustain pedal");
        sustain.setTooltip("Test input CC64: enable, press/release Test C4, then disable to release the sustained note");
        sustain.onClick = [this] { manager.sendTest(0xb0, 64, sustain.getToggleState() ? 127 : 0); };
        addAndMakeVisible(status); status.setName("MIDI input status and activity");
        addAndMakeVisible(profileBox); profileBox.setName("MIDI controller profile");
        profileBox.setTooltip("Automatic recognizes Akai MPK mini, MPD218 and Novation FLkey 2 Mini performance ports.");
        profileBox.addItem("Automatic",1); profileBox.addItem("Generic MIDI",2);
        profileBox.addItem("Akai MPK mini",3); profileBox.addItem("MPK mini Plus",4); profileBox.addItem("MPK mini IV",5); profileBox.addItem("Akai MPD218",6);
        profileBox.addItem("FLkey 2 Mini",7);
        profileBox.setSelectedId(1,juce::dontSendNotification);
        profileBox.onChange=[this] {
            profile.select(static_cast<MidiControllerFamily>(profileBox.getSelectedId()-1),manager.selectedName());
            refreshAssignments();
            updateStatus();
        };
        addAndMakeVisible(assignment); assignment.setName("MIDI pad or knob assignment");
        refreshAssignments();
        assignment.onChange=[this]{syncAssignment();};
        addAndMakeVisible(mappingValue); mappingValue.setName("MIDI assignment number");
        mappingValue.setRange(0,127,1); mappingValue.setSliderStyle(juce::Slider::IncDecButtons);
        mappingValue.setTextBoxStyle(juce::Slider::TextBoxLeft,false,92,26);
        mappingValue.onValueChange=[this] {
            const int item=assignment.getSelectedId()-1,value=static_cast<int>(mappingValue.getValue());
            if(item>=0&&item<profile.numPads()) profile.setPadTarget(item,value);
            else if(item>=profile.numPads()) profile.setKnobTarget(item-profile.numPads(),value);
        };
        addAndMakeVisible(resetMappings); resetMappings.setButtonText("Reset map");
        resetMappings.onClick=[this]{profile.resetMappings();syncAssignment();};
        addAndMakeVisible(openPads);
        openPads.onClick = [this] { if (onOpenPadBank) onOpenPadBank(); };
        addAndMakeVisible(openSysEx); openSysEx.setName("SysEx librarian");
        openSysEx.setTooltip("Capture, save and send SysEx dumps (.syx)");
        openSysEx.onClick = [this] { showSysEx(); };
        rebuild(); syncAssignment(); updateStatus();
    }
    ~MidiInputPanel() override { delete sysexWindow.getComponent(); }
    std::function<void()> onOpenPadBank;
    // DJ-06: how many inputs can send right now (the test input counts).
    void setDjTap(const dj::MidiTap* tap) noexcept { backend.setDjTap(tap); }   // DJ-06
    int connectedInputs() const {
        int count = manager.getState() == MidiInputDeviceManager::State::test || umpManager.isConnected() ? 1 : 0;
        for (const auto& device : manager.getDevices()) if (manager.isConnected(device.identifier)) ++count;
        return count;
    }
    step::Queue& stepNotes() { return *stepInput; }
    MidiPadBank& pads() noexcept { return padBank; }
    juce::String connectMpkPads() { return connectPadController("MPK mini IV", isMpkPerformancePort); }
    juce::String connectMpd218Pads() { return connectPadController("MPD218", isMpd218Port); }
    juce::String connectFlkeyPads() {
        return connectPadController("FLkey 2 Mini", isFlkey2MiniPerformancePort, "Choose a layout or use MIDI Learn.");
    }
private:
    juce::String connectPadController(const juce::String& name, bool (*matches)(std::string),
                                      const char* successHint = "Hit a pad in Note mode.") {
        umpManager.selectOff();
        manager.refresh();
        const auto& devices = manager.getDevices();
        const MidiInputDevice* performance = nullptr;
        for (const auto& device : devices) {
            if (!matches(device.name)) continue;
            if (performance != nullptr) return "Choose your " + name + " MIDI port in MIDI settings.";
            performance = &device;
        }
        if (performance == nullptr) return "No " + name + " performance port found. Check USB and refresh MIDI settings.";
        const auto id = performance->identifier;
        if (!manager.isEnabled(id)) {
            const auto& enabled = manager.enabledIdentifiers();
            if (std::none_of(enabled.begin(), enabled.end(), [](const auto& port) { return !port.empty(); })) {
                resetTestButtons();
                manager.selectDevice(id);
            } else if (!manager.enableDevice(id, true)) {
                return "Free an input slot in MIDI settings to connect the " + name + ".";
            }
        }
        clearActivity();
        rebuild();
        updateStatus();
        return manager.isConnected(id) ? name + " connected. " + successHint
                                       : "Could not open the " + name + " port. Close other MIDI apps and press Refresh.";
    }
public:
    void resetTestButtons() {
        if (testDown) manager.sendTest(0x80, 60, 0);
        if (sustain.getToggleState()) manager.sendTest(0xb0, 64, 0);
        testDown = false;
        testBlocked = testNote.isDown();
        sustain.setToggleState(false, juce::dontSendNotification);
    }
    void tick() {
        if (++ticks % 20 == 0) refreshDevices(false); // Main timer runs at 20 Hz.
        const auto count = pipe.activity();
        if (count != lastActivity) { lastActivity = count; activityUntil = juce::Time::getMillisecondCounter() + 200; }
        updateStatus();
    }
    void refreshDevices(bool retry = false) {
        const auto previous = manager.getState();
        manager.refresh(retry);
        const auto previousUmp = umpManager.getState();
        if (retry) umpBackend.invalidateProbe();
        umpManager.refresh(retry);
        const bool changed = previous != manager.getState() || previousUmp != umpManager.getState();
        if (retry || changed) clearActivity();
        if (listed != manager.getDevices() || listedUmp != receivingUmp() || changed) rebuild();
        updateStatus();
    }
    void resized() override {
        label.setBounds(0,2,36,28); inputs.setBounds(38,2,160,28);
        ports.setBounds(202,2,66,28); refresh.setBounds(272,2,65,28); testNote.setBounds(344,2,64,28);
        sustain.setBounds(414,2,78,28);
        openPads.setBounds(std::max(0, getWidth() - 96), 38, 96, 28);
        openSysEx.setBounds(std::max(0, getWidth() - 172), 38, 72, 28);
        const int start=manager.getState()==MidiInputDeviceManager::State::test?498:344;
        status.setBounds(start,2,juce::jmax(1,getWidth()-start),28);
        auto mapping = juce::Rectangle<int>(38, 38, std::max(0, getWidth() - 216), 28);
        const int width = mapping.getWidth();
        profileBox.setBounds(mapping.removeFromLeft(width * 34 / 100).withTrimmedRight(4));
        assignment.setBounds(mapping.removeFromLeft(width * 23 / 100).withTrimmedRight(4));
        mappingValue.setBounds(mapping.removeFromLeft(width * 24 / 100).withTrimmedRight(4));
        resetMappings.setBounds(mapping);
    }
private:
    void showSysEx() {
        if (sysexWindow != nullptr) { sysexWindow->toFront(true); return; }
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(new SysExPanel(sysexCapture));
        options.dialogTitle = "SysEx librarian";
        options.dialogBackgroundColour = juce::Colour(0xff17242c);
        options.useNativeTitleBar = true;
        options.resizable = true;
        sysexWindow = ui::launchThemedDialog(options);
    }
    void refreshAssignments() {
        const int pads = profile.numPads(), knobs = profile.numKnobs();
        const bool assignable = pads + knobs > 0;
        assignment.setEnabled(assignable);
        mappingValue.setEnabled(assignable);
        resetMappings.setEnabled(assignable);
        assignment.setTextWhenNothingSelected(assignable ? "" : "Use MIDI Learn");
        // FLkey custom assignments are programmed on the device or learned by the destination.
        if (assignment.getNumItems() != pads + knobs) {
            const bool mpd = pads == MidiControllerProfile::mpdPadCount;
            auto label = [mpd](const juce::String& kind, int index, int bankSize) {
                return kind + (mpd ? " " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + index / bankSize)) : juce::String{})
                    + " " + juce::String(index % bankSize + 1);
            };
            assignment.clear(juce::dontSendNotification);
            for (int i = 0; i < pads; ++i) assignment.addItem(label("Pad", i, 16), i + 1);
            for (int i = 0; i < knobs; ++i) assignment.addItem(label("Knob", i, mpd ? 6 : 8), pads + i + 1);
            assignment.setSelectedId(1, juce::dontSendNotification);
        }
        syncAssignment();
    }
    void syncAssignment() {
        const int item=assignment.getSelectedId()-1;
        const int value=item<profile.numPads()?profile.padTarget(item):
            profile.knobTarget(item-profile.numPads());
        if(value>=0) mappingValue.setValue(value,juce::dontSendNotification);
    }
    void clearActivity() {
        lastActivity = pipe.activity();
        lastOverflow = pipe.overflowCount();
        activityUntil = overflowUntil = 0;
    }
    void rebuild() {
        profile.select(profile.requested(), manager.selectedName());
        refreshAssignments();
        listed = manager.getDevices();
        const auto activePorts = std::count_if(manager.enabledIdentifiers().begin(), manager.enabledIdentifiers().end(), [](const auto& id) { return !id.empty(); });
        ports.setButtonText("Ports (" + juce::String(static_cast<int>(activePorts)) + ")");
        inputs.clear(juce::dontSendNotification);
        inputs.addItem("None (off)", 1); inputs.addItem("Test input (no controller)", 2);
        int selected = manager.getState() == MidiInputDeviceManager::State::test ? 2 : 1;
        for (std::size_t i = 0; i < listed.size(); ++i) {
            auto title = juce::String(listed[i].name);
            int duplicateCount = 0;
            for (const auto& d : listed) if (d.name == listed[i].name) ++duplicateCount;
            if (duplicateCount > 1) title += " (port " + juce::String(static_cast<int>(i + 1)) + ")";
            inputs.addItem(title, static_cast<int>(i + 3));
            if (listed[i].identifier == manager.selectedIdentifier()) selected = static_cast<int>(i + 3);
        }
        if (!manager.selectedIdentifier().empty() && selected == 1) {
            inputs.addItem(juce::String(manager.selectedName()) + " (disconnected)", 10000);
            selected = 10000;
        }
        listedUmp = receivingUmp();
        for (std::size_t i = 0; i < listedUmp.size(); ++i) {
            inputs.addItem(juce::String(listedUmp[i].name) + " (MIDI 2.0)", umpIdBase + static_cast<int>(i));
            if (listedUmp[i].identifier == umpManager.selectedIdentifier()) selected = umpIdBase + static_cast<int>(i);
        }
        if (!umpManager.selectedIdentifier().empty() && selected < umpIdBase) {
            inputs.addItem(juce::String(umpManager.selectedName()) + " (disconnected)", umpGoneId);
            selected = umpGoneId;
        }
        inputs.setSelectedId(selected, juce::dontSendNotification);
        const bool test = manager.getState() == MidiInputDeviceManager::State::test;
        testNote.setVisible(test); sustain.setVisible(test); resized();
    }
    void updateStatus() {
        using State = MidiInputDeviceManager::State;
        const auto state = manager.getState();
        const auto now = juce::Time::getMillisecondCounter();
        const bool active = activityUntil != 0 && static_cast<std::int32_t>(activityUntil - now) > 0;
        if (!active) activityUntil = 0;
        juce::String message;
        using UmpState = midi2::UmpInputDeviceManager::State;
        if (umpManager.getState() != UmpState::off)
            message = umpManager.getState() == UmpState::connected ? (active ? "Key input" : "MIDI 2.0 input connected")
                : umpManager.getState() == UmpState::disconnected ? "Disconnected - waiting" : "Open failed - Retry";
        else if (state == State::off) message = "No MIDI selected";
        else if (state == State::error) message = "Open failed - Retry";
        else if (state == State::disconnected) message = "Disconnected - waiting";
        else if(active) {
            switch(profile.lastActivity()) {
            case MidiActivityKind::pad: message="Pad "+juce::String(profile.lastControl()+1);break;
            case MidiActivityKind::knob: message="Knob/CC "+juce::String(profile.lastControl()+1);break;
            case MidiActivityKind::modulation: message="Modulation";break;
            case MidiActivityKind::sustain: message="Sustain";break;
            case MidiActivityKind::pitchBend: message="Pitch bend";break;
            default: message="Key input";break;
            }
        } else if(state==State::test) message="Test input ready";
        else if (state == State::connected) {
            const auto activePorts = std::count_if(manager.enabledIdentifiers().begin(), manager.enabledIdentifiers().end(), [](const auto& id) { return !id.empty(); });
            message = juce::String(static_cast<int>(activePorts)) + " MIDI input port" + (activePorts == 1 ? " connected" : "s connected");
        } else message=juce::String(midiControllerFamilyName(profile.active()))+" connected";
        status.setText(message, juce::dontSendNotification);
        status.setColour(juce::Label::textColourId, active ? juce::Colour(0xff7ee8a2)
            : state == State::error || state == State::disconnected ? juce::Colour(0xffffc478) : juce::Colour(0xffc5d6df));
        juce::String tip = state == State::error ? "Could not open the selected MIDI input. Close other MIDI applications and click Refresh to retry."
            : state == State::disconnected ? "Controller disconnected. Its notes were released. Reconnect the same port to resume automatically, or select another input."
            : "MIDI notes and CC64 sustain play the current synth preset independently of computer/mouse piano and sequencer notes.";
        const auto ump = umpBackend.probe();
        tip += " UMP: ";
        tip += midi2::availabilityMessage(ump);
        status.setTooltip(tip);
        if (pipe.overflowCount() != lastOverflow) {
            lastOverflow = pipe.overflowCount();
            overflowUntil = juce::Time::getMillisecondCounter() + 2000;
        }
        if (overflowUntil != 0 && static_cast<std::int32_t>(overflowUntil - now) <= 0) overflowUntil = 0;
        if ((state != State::off || umpManager.isConnected()) && overflowUntil != 0) {
            status.setText("MIDI overload - notes reset", juce::dontSendNotification);
            status.setColour(juce::Label::textColourId, juce::Colour(0xffffc478));
        }
    }
    std::vector<midi2::UmpEndpoint> receivingUmp() const {
        std::vector<midi2::UmpEndpoint> result;
        for (const auto& endpoint : umpManager.getEndpoints())
            if (endpoint.umpCapable && endpoint.canReceive) result.push_back(endpoint);
        return result;
    }
    static constexpr int umpIdBase = 5000, umpGoneId = 10001;
    MidiInputPipe& pipe;
    MidiControllerProfile profile;
    MidiPadBank padBank;
    std::shared_ptr<step::Queue> stepInput{std::make_shared<step::Queue>()};   // before the backend that feeds it
    std::shared_ptr<sysex::Capture> sysexCapture{std::make_shared<sysex::Capture>()};   // before the backend that feeds it
    JuceMidiInputBackend backend;
    MidiInputDeviceManager manager;
    midi2::JuceUmpSdk umpSdk;   // before the backend and manager that use it
    midi2::WindowsUmpInputBackend umpBackend;
    midi2::UmpInputDeviceManager umpManager{umpBackend, pipe};
    std::vector<midi2::UmpEndpoint> listedUmp;
    std::vector<MidiInputDevice> listed;
    juce::Label label, status;
    juce::ComboBox inputs,profileBox,assignment;
    juce::Slider mappingValue;
    juce::TextButton ports{"Ports…"},refresh,testNote,resetMappings,openPads{"Pad Bank..."}, openSysEx{"SysEx..."};
    juce::Component::SafePointer<juce::DialogWindow> sysexWindow;
    juce::ToggleButton sustain;
    bool testDown{}, testBlocked{};
    unsigned ticks{};
    std::uint32_t activityUntil{}, overflowUntil{};
    std::uint64_t lastActivity{}, lastOverflow{};
};
}
