#pragma once
// PARITY-19: opt-in OSC listener and optional feedback sender. Off unless Alien Studio's OscRemote.xml (beside
// AudioDevice.xml in the application-data folder) says enabled="1"; then it listens on that UDP port and hands each
// accepted message to `onAction` on the message thread. Feedback (when feedbackEnabled="1") sends transport/tempo
// and mute/solo mirrors to feedbackHost:feedbackPort. The audio thread is never involved. JUCE's receiver listens on
// every network interface and OSC has no authentication, so anyone on the network can send these few controls: leave
// it off on untrusted networks.
#include "OscControl.h"
#include <juce_core/juce_core.h>
#include <juce_osc/juce_osc.h>
#include <functional>
#include <memory>

namespace alien {

struct OscSettings {
    bool enabled{false};
    int port{9000};
    bool feedbackEnabled{false};
    juce::String feedbackHost{"127.0.0.1"};
    int feedbackPort{9001};
    // When Sync: OSC is selected, follow /tempo /beat /transport play|stop on the listen port.
    bool clockFollowEnabled{true};
    // Custom addresses, each standing for one built-in address (<Map from="/fader1" to="/track/1/volume"/>).
    osc_control::AddressMap addressMap;

    static bool validPort(int p) noexcept { return p >= 1024 && p <= 65535; }
    // Hostname or dotted IPv4; no spaces; keep it short enough for a settings field.
    static bool validHost(const juce::String& host) noexcept {
        const auto trimmed = host.trim();
        return trimmed.isNotEmpty() && trimmed.length() <= 253 && !trimmed.containsAnyOf(" \t\r\n");
    }
    bool operator==(const OscSettings&) const = default;
};

inline juce::File oscSettingsFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio").getChildFile("OscRemote.xml");
}

// A missing, unreadable or invalid file means off (and the default ports/host).
inline OscSettings loadOscSettings(const juce::File& file) {
    OscSettings settings;
    if (!file.existsAsFile()) return settings;
    auto xml = juce::parseXML(file);
    if (!xml || !xml->hasTagName("OSC")) return settings;
    const int port = xml->getIntAttribute("port", settings.port);
    if (OscSettings::validPort(port)) settings.port = port;
    settings.enabled = xml->getIntAttribute("enabled", 0) == 1;
    settings.feedbackEnabled = xml->getIntAttribute("feedbackEnabled", 0) == 1;
    settings.clockFollowEnabled = xml->getIntAttribute("clockFollow", 1) == 1;
    const auto host = xml->getStringAttribute("feedbackHost", settings.feedbackHost).trim();
    if (OscSettings::validHost(host)) settings.feedbackHost = host;
    const int feedbackPort = xml->getIntAttribute("feedbackPort", settings.feedbackPort);
    if (OscSettings::validPort(feedbackPort)) settings.feedbackPort = feedbackPort;
    // A mapping that is refused (bad address, a repeat, past the limit) is skipped; the others still load.
    for (auto* map : xml->getChildWithTagNameIterator("Map")) {
        const osc_control::AddressMapping mapping{map->getStringAttribute("from").toStdString(), map->getStringAttribute("to").toStdString()};
        if (osc_control::checkMapping(settings.addressMap, mapping) == osc_control::MappingError::none) settings.addressMap.push_back(mapping);
    }
    return settings;
}

inline bool saveOscSettings(const juce::File& file, const OscSettings& settings) {
    if (!OscSettings::validPort(settings.port) || !OscSettings::validPort(settings.feedbackPort)
        || !OscSettings::validHost(settings.feedbackHost))
        return false;
    for (std::size_t i = 0; i < settings.addressMap.size(); ++i) {
        const osc_control::AddressMap before(settings.addressMap.begin(), settings.addressMap.begin() + static_cast<std::ptrdiff_t>(i));
        if (osc_control::checkMapping(before, settings.addressMap[i]) != osc_control::MappingError::none) return false;
    }
    auto xml = std::make_unique<juce::XmlElement>("OSC");
    xml->setAttribute("enabled", settings.enabled ? 1 : 0);
    xml->setAttribute("port", settings.port);
    xml->setAttribute("feedbackEnabled", settings.feedbackEnabled ? 1 : 0);
    xml->setAttribute("feedbackHost", settings.feedbackHost.trim());
    xml->setAttribute("feedbackPort", settings.feedbackPort);
    xml->setAttribute("clockFollow", settings.clockFollowEnabled ? 1 : 0);
    for (const auto& mapping : settings.addressMap) {
        auto* map = xml->createNewChildElement("Map");
        map->setAttribute("from", juce::String(mapping.from));
        map->setAttribute("to", juce::String(mapping.to));
    }
    return file.getParentDirectory().createDirectory().wasOk() && xml->writeTo(file);
}

class OscRemote final : private juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback> {
public:
    // Called on the message thread with each accepted action / clock message.
    std::function<void(const osc_control::Action&)> onAction;
    std::function<void(const osc_control::ClockAction&)> onClock;
    std::function<int()> trackCount = [] { return 0; };
    // Custom addresses (message thread only, like every callback here).
    osc_control::AddressMap addressMap;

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
        if (!onAction && !onClock) return;
        std::vector<osc_control::Argument> args;
        for (const auto& a : message) {
            if (a.isInt32()) args.push_back({true, static_cast<double>(a.getInt32())});
            else if (a.isFloat32()) args.push_back({true, static_cast<double>(a.getFloat32())});
            else args.push_back({false, 0.0});
            if (args.size() > 4) break;
        }
        const auto received = message.getAddressPattern().toString().toStdString();
        const auto& address = osc_control::resolve(addressMap, received);
        if (onClock) {
            if (auto clock = osc_control::parseClock(address, args)) onClock(*clock);
        }
        if (onAction) {
            if (auto action = osc_control::parse(address, args, trackCount())) onAction(*action);
        }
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

// Message-thread OSC feedback sender. Connects to one peer; send() is a no-op when disconnected.
class OscFeedback {
public:
    bool connect(const juce::String& host, int port) {
        disconnect();
        if (!OscSettings::validHost(host) || !OscSettings::validPort(port)) return false;
        if (!sender.connect(host.trim(), port)) return false;
        connected = true;
        peerHost = host.trim();
        peerPort = port;
        return true;
    }
    void disconnect() {
        if (!connected) return;
        sender.disconnect();
        connected = false;
        peerHost = {};
        peerPort = 0;
    }
    bool isConnected() const noexcept { return connected; }
    juce::String host() const { return peerHost; }
    int port() const noexcept { return peerPort; }

    osc_control::AddressMap addressMap;   // feedback is mirrored on the user's own addresses

    bool send(const osc_control::Feedback& report) {
        if (!connected) return false;
        bool sent = true;
        for (const auto& message : osc_control::feedbackMessages(addressMap, report))
            sent = sender.send(juce::OSCMessage(message.address.c_str(), message.value)) && sent;
        return sent;
    }

    ~OscFeedback() { disconnect(); }

private:
    juce::OSCSender sender;
    bool connected{false};
    juce::String peerHost;
    int peerPort{0};
};

}
