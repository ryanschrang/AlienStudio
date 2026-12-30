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

// How many outputs to ask for when opening a device. Stereo is the default; surround
// monitor layouts (C3) pass 4/5/6/8 so physical 1..N can carry a discrete layout.
inline int clampStartupOutputChannels(int channels) noexcept {
    if (channels < 1) return 2;
    if (channels > 64) return 64;
    return channels;
}

// Startup runs before the engine registers its audio callback. JUCE fills a missing saved input
// device name when inputs are requested, so only request them for fresh or input-enabled setups.
// `outputChannels` is the preferred count (2 for stereo, up to 8 for 7.1). A saved setup that
// already lists devices still wins for device choice; the count is what a fresh open requests.
template<class DeviceManager>
juce::String initialiseStartupAudio(DeviceManager& manager, const juce::XmlElement* saved,
                                    int outputChannels = 2) {
    constexpr int stereoIn = 2;
    const int outs = clampStartupOutputChannels(outputChannels);
    const bool wantsInput = saved == nullptr
        || saved->getStringAttribute("audioInputDeviceName").isNotEmpty()
        || saved->getStringAttribute("audioDeviceName").isNotEmpty();  // JUCE's legacy duplex-device name
    // JUCE's own default after a failed ASIO device is another ASIO driver, so it is not asked for one; the
    // caller's search (src/AudioOutputFallback.h) then opens a Windows audio device.
    const bool savedAsio = saved != nullptr && saved->getStringAttribute("deviceType") == "ASIO";
    auto error = manager.initialise(wantsInput ? stereoIn : 0, outs, saved, !savedAsio);
    if (error.isEmpty() && manager.getCurrentAudioDevice() != nullptr) return {};
    if (savedAsio) return error.isNotEmpty() ? error : juce::String{"The saved ASIO device is not available."};

    if (wantsInput)
        error = manager.initialise(0, outs, nullptr, false);
    if (error.isNotEmpty() && outs > 2) {
        // Device may not offer the surround count; fall back to stereo so the app still opens.
        error = manager.initialise(wantsInput ? stereoIn : 0, 2, saved, true);
        if (error.isNotEmpty() && wantsInput)
            error = manager.initialise(0, 2, nullptr, false);
    }
    if (error.isNotEmpty()) return error;
    return manager.getCurrentAudioDevice() != nullptr ? juce::String{} : juce::String{"No audio output device is available."};
}

}  // namespace alien
