#pragma once
// Machine-local surround monitor preference (competitive gap C3, slice 1).
// Chooses how many device outputs to open and which discrete layout they represent.
// The mix remains stereo today: front L/R carry the master; other speakers stay silent
// until multichannel buses exist. Atmos is deferred.
#include "ChannelLayout.h"
#include <juce_core/juce_core.h>
#include <atomic>
#include <memory>

namespace alien {

inline juce::File surroundMonitorSettingsFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("SurroundMonitor.xml");
}

inline channel_layout::Id loadSurroundMonitorLayout(const juce::File& file = surroundMonitorSettingsFile()) {
    if (!file.existsAsFile()) return channel_layout::Id::stereo;
    auto xml = juce::parseXML(file);
    if (!xml || !xml->hasTagName("SurroundMonitor")) return channel_layout::Id::stereo;
    if (const auto named = channel_layout::named(xml->getStringAttribute("layout").toStdString()))
        return *named;
    return channel_layout::clamp(xml->getIntAttribute("layoutId", static_cast<int>(channel_layout::Id::stereo)));
}

inline bool saveSurroundMonitorLayout(channel_layout::Id layout,
                                      const juce::File& file = surroundMonitorSettingsFile()) {
    juce::XmlElement xml("SurroundMonitor");
    xml.setAttribute("layout", channel_layout::key(layout));
    xml.setAttribute("layoutId", static_cast<int>(layout));
    return file.getParentDirectory().createDirectory().wasOk() && xml.writeTo(file);
}

// Live monitor layout for the audio thread. Message thread writes; callback reads.
struct SurroundMonitorControls {
    std::atomic<int> layout{static_cast<int>(channel_layout::Id::stereo)};

    channel_layout::Id get() const noexcept {
        return channel_layout::clamp(layout.load(std::memory_order_relaxed));
    }
    void set(channel_layout::Id id) noexcept {
        layout.store(static_cast<int>(channel_layout::clamp(static_cast<int>(id))), std::memory_order_relaxed);
    }
};

// Enable physical outputs 1..N for the layout on the open device (message thread).
template<class DeviceManager>
juce::String applySurroundMonitorOutputs(DeviceManager& manager, channel_layout::Id layout) {
    if (manager.getCurrentAudioDevice() == nullptr) return {};
    auto setup = manager.getAudioDeviceSetup();
    juce::BigInteger mask;
    const int n = channel_layout::channelCount(layout);
    for (int c = 0; c < n; ++c) mask.setBit(c);
    setup.outputChannels = mask;
    setup.useDefaultOutputChannels = false;
    return manager.setAudioDeviceSetup(setup, true);
}

} // namespace alien
