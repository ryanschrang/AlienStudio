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

// Startup runs before the engine registers its audio callback. JUCE fills a missing saved input
// device name when inputs are requested, so only request them for fresh or input-enabled setups.
template<class DeviceManager>
juce::String initialiseStartupAudio(DeviceManager& manager, const juce::XmlElement* saved) {
    constexpr int stereo = 2;
    const bool wantsInput = saved == nullptr
        || saved->getStringAttribute("audioInputDeviceName").isNotEmpty()
        || saved->getStringAttribute("audioDeviceName").isNotEmpty();  // JUCE's legacy duplex-device name
    auto error = manager.initialise(wantsInput ? stereo : 0, stereo, saved, true);
    if (error.isEmpty() && manager.getCurrentAudioDevice() != nullptr) return {};

    if (wantsInput)
        error = manager.initialise(0, stereo, nullptr, false);
    if (error.isNotEmpty()) return error;
    return manager.getCurrentAudioDevice() != nullptr ? juce::String{} : juce::String{"No audio output device is available."};
}

}  // namespace alien
