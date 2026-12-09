#pragma once
// The audio device setup (driver, device, channels, rate, buffer), remembered between launches. It belongs to this
// computer, not to a project.
#include <juce_core/juce_core.h>
#include <memory>

namespace alien {

inline juce::File audioDeviceSettingsFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("AudioDevice.xml");
}

// Null when there is no usable saved setup, so the default devices open.
inline std::unique_ptr<juce::XmlElement> loadAudioDeviceSettings(const juce::File& file) {
    if (!file.existsAsFile()) return nullptr;
    auto xml = juce::parseXML(file);
    if (!xml || !xml->hasTagName("DEVICESETUP")) return nullptr;
    return xml;
}

// A null state (the user never chose a device) writes nothing.
inline bool saveAudioDeviceSettings(const juce::File& file, const juce::XmlElement* state) {
    if (state == nullptr) return false;
    return file.getParentDirectory().createDirectory().wasOk() && state->writeTo(file);
}

}  // namespace alien
