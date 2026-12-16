#pragma once
// PARITY-19 (slice 1): the opt-in OSC listener. Off unless Alien Studio's OscRemote.xml (beside AudioDevice.xml in
// the application-data folder) says enabled="1"; then it listens on that UDP port and hands each accepted message
// to `onAction` on the message thread. The audio thread is never involved. JUCE's receiver listens on every network
// interface and OSC has no authentication, so anyone on the network can send these few controls: leave it off on
// untrusted networks.
#include "OscControl.h"
#include <juce_core/juce_core.h>
#include <juce_osc/juce_osc.h>
#include <functional>

namespace alien {

struct OscSettings {
    bool enabled{false};
    int port{9000};
    static bool validPort(int p) noexcept { return p >= 1024 && p <= 65535; }
    bool operator==(const OscSettings&) const = default;
};

inline juce::File oscSettingsFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio").getChildFile("OscRemote.xml");
}
// A missing, unreadable or invalid file means off (and the default port).
inline OscSettings loadOscSettings(const juce::File& file) {
    OscSettings settings;
    if (!file.existsAsFile()) return settings;
    auto xml = juce::parseXML(file);
    if (!xml || !xml->hasTagName("OSC")) return settings;
    const int port = xml->getIntAttribute("port", settings.port);
    if (OscSettings::validPort(port)) settings.port = port;
    settings.enabled = xml->getIntAttribute("enabled", 0) == 1;
    return settings;
}

class OscRemote final : private juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback> {
public:
    // Called on the message thread with each accepted action.
    std::function<void(const osc_control::Action&)> onAction;
    std::function<int()> trackCount = [] { return 0; };

    // False when the port cannot be bound. A second start closes the first.
    bool start(int port) {
        stop();
        if (!OscSettings::validPort(port) || !receiver.connect(port)) return false;
        receiver.addListener(this);
        listening = true; boundPort = port;
        return true;
    }
    void stop() {
        if (!listening) return;
        receiver.removeListener(this);
        receiver.disconnect();
        listening = false;
    }
    bool isListening() const noexcept { return listening; }
    int port() const noexcept { return boundPort; }
    ~OscRemote() override { stop(); }

private:
    void handle(const juce::OSCMessage& message) {
        if (!onAction) return;
        std::vector<osc_control::Argument> args;
        for (const auto& a : message) {
            if (a.isInt32()) args.push_back({true, static_cast<double>(a.getInt32())});
            else if (a.isFloat32()) args.push_back({true, static_cast<double>(a.getFloat32())});
            else args.push_back({false, 0.0});
            if (args.size() > 4) break;
        }
        if (auto action = osc_control::parse(message.getAddressPattern().toString().toStdString(), args, trackCount())) onAction(*action);
    }
    void oscMessageReceived(const juce::OSCMessage& message) override { handle(message); }
    void oscBundleReceived(const juce::OSCBundle& bundle) override { handleBundle(bundle, 0); }
    // Nested bundles are followed a few levels only, so a hostile packet cannot recurse deeply.
    void handleBundle(const juce::OSCBundle& bundle, int depth) {
        for (const auto& element : bundle) {
            if (element.isMessage()) handle(element.getMessage());
            else if (element.isBundle() && depth < 4) handleBundle(element.getBundle(), depth + 1);
        }
    }
    juce::OSCReceiver receiver;
    bool listening{false};
    int boundPort{0};
};

}
