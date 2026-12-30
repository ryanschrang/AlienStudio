// Discrete channel layouts and surround monitor prefs (competitive gap C3, slice 1).
#include "AudioDeviceSettings.h"
#include "ChannelLayout.h"
#include "SurroundMonitor.h"
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using namespace alien;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static void layoutTables() {
    require(channel_layout::count == 6, "six discrete layouts before Atmos");
    require(channel_layout::channelCount(channel_layout::Id::mono) == 1, "mono");
    require(channel_layout::channelCount(channel_layout::Id::stereo) == 2, "stereo");
    require(channel_layout::channelCount(channel_layout::Id::quad) == 4, "quad");
    require(channel_layout::channelCount(channel_layout::Id::fivePointZero) == 5, "5.0");
    require(channel_layout::channelCount(channel_layout::Id::fivePointOne) == 6, "5.1");
    require(channel_layout::channelCount(channel_layout::Id::sevenPointOne) == 8, "7.1");
    require(channel_layout::maxChannels == 8, "7.1 is the widest discrete layout");
    require(!channel_layout::isSurround(channel_layout::Id::stereo), "stereo is not surround");
    require(channel_layout::isSurround(channel_layout::Id::fivePointOne), "5.1 is surround");
    require(std::string(channel_layout::speaker(channel_layout::Id::fivePointOne, 3)) == "LFE", "5.1 slot 3 is LFE");
    require(std::string(channel_layout::speaker(channel_layout::Id::sevenPointOne, 6)) == "Lrs", "7.1 rear left");
    require(std::string(channel_layout::speaker(channel_layout::Id::stereo, 2)).empty(), "past the end is empty");
    require(channel_layout::frontRightIndex(channel_layout::Id::mono) < 0, "mono has no right");
    require(channel_layout::named("5.1") == channel_layout::Id::fivePointOne, "key parse");
    require(channel_layout::named("5_1") == channel_layout::Id::fivePointOne, "alias parse");
    require(!channel_layout::named("atmos"), "Atmos is not a discrete layout here");
    require(channel_layout::clamp(-1) == channel_layout::Id::stereo, "invalid clamps to stereo");
    require(channel_layout::clamp(99) == channel_layout::Id::stereo, "out of range clamps to stereo");
}

static void packing() {
    constexpr std::uint64_t stereo = 0b11;
    constexpr std::uint64_t fiveOne = 0b111111;
    constexpr std::uint64_t sevenOne = 0b11111111;
    require(channel_layout::layoutOutputsActive(stereo, channel_layout::Id::stereo), "stereo mask");
    require(!channel_layout::layoutOutputsActive(stereo, channel_layout::Id::fivePointOne), "5.1 needs six");
    require(channel_layout::layoutOutputsActive(fiveOne, channel_layout::Id::fivePointOne), "5.1 mask");
    require(channel_layout::callbackChannel(fiveOne, channel_layout::Id::fivePointOne, 0) == 0, "L packs to 0");
    require(channel_layout::callbackChannel(fiveOne, channel_layout::Id::fivePointOne, 4) == 4, "Ls packs to 4");
    require(channel_layout::callbackChannel(0b1011111, channel_layout::Id::fivePointOne, 0) < 0,
            "a hole in the first six refuses the layout");
    require(channel_layout::layoutOutputsActive(sevenOne, channel_layout::Id::sevenPointOne), "7.1 mask");
    require(channel_layout::callbackChannel(0, channel_layout::Id::stereo, 0) < 0, "offline mask refuses packing");
}

static void monitorPrefs() {
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getNonexistentChildFile("alien-surround-monitor", "");
    const auto file = folder.getChildFile("SurroundMonitor.xml");
    require(loadSurroundMonitorLayout(file) == channel_layout::Id::stereo, "missing file is stereo");
    require(saveSurroundMonitorLayout(channel_layout::Id::fivePointOne, file), "save 5.1");
    require(loadSurroundMonitorLayout(file) == channel_layout::Id::fivePointOne, "load 5.1");
    require(saveSurroundMonitorLayout(channel_layout::Id::sevenPointOne, file), "save 7.1");
    require(loadSurroundMonitorLayout(file) == channel_layout::Id::sevenPointOne, "load 7.1");
    require(file.replaceWithText("<SurroundMonitor layout=\"nope\"/>"), "write junk layout");
    require(loadSurroundMonitorLayout(file) == channel_layout::Id::stereo, "unknown key falls back");
    require(file.replaceWithText("not xml"), "write garbage");
    require(loadSurroundMonitorLayout(file) == channel_layout::Id::stereo, "damaged file falls back");
    SurroundMonitorControls live;
    live.set(channel_layout::Id::quad);
    require(live.get() == channel_layout::Id::quad, "live control stores quad");
    live.set(channel_layout::clamp(100));
    require(live.get() == channel_layout::Id::stereo, "live control clamps");
    folder.deleteRecursively();
    require(surroundMonitorSettingsFile().getFileName() == "SurroundMonitor.xml", "prefs file name");
}

static void startupOutputCount() {
    struct Manager {
        struct Attempt { int input, output; };
        std::vector<Attempt> attempts;
        juce::String initialise(int in, int out, const juce::XmlElement*, bool) {
            attempts.push_back({in, out});
            return {};
        }
        const Manager* getCurrentAudioDevice() const { return this; }
    };
    Manager stereo;
    require(initialiseStartupAudio(stereo, nullptr).isEmpty() && stereo.attempts[0].output == 2,
            "default startup still asks for stereo outs");
    Manager surround;
    require(initialiseStartupAudio(surround, nullptr, channel_layout::channelCount(channel_layout::Id::fivePointOne)).isEmpty()
                && surround.attempts[0].output == 6,
            "5.1 monitor asks for six outs");
    Manager wide;
    require(initialiseStartupAudio(wide, nullptr, channel_layout::channelCount(channel_layout::Id::sevenPointOne)).isEmpty()
                && wide.attempts[0].output == 8,
            "7.1 monitor asks for eight outs");
    Manager refused;
    // First attempt with 6 outs fails; duplex retry with 6 fails; stereo duplex then works.
    struct FallingManager {
        int calls{};
        juce::String initialise(int, int out, const juce::XmlElement*, bool) {
            ++calls;
            return out > 2 ? juce::String("no surround") : juce::String{};
        }
        const FallingManager* getCurrentAudioDevice() const { return this; }
    } falling;
    require(initialiseStartupAudio(falling, nullptr, 6).isEmpty() && falling.calls >= 2,
            "a device without surround falls back toward stereo");
    // A saved ASIO device that will not open must not let JUCE pick another ASIO driver: report the error,
    // so the app's own search moves on to a Windows audio device.
    juce::XmlElement savedAsio("DEVICESETUP");
    savedAsio.setAttribute("deviceType", "ASIO");
    savedAsio.setAttribute("audioDeviceName", "Interface");
    struct AsioManager {
        juce::String result;
        int calls{};
        bool mayOpenAnother{};
        juce::String initialise(int, int, const juce::XmlElement* saved, bool useDefaultOnFailure) {
            ++calls;
            mayOpenAnother = mayOpenAnother || saved == nullptr || useDefaultOnFailure;
            return result;
        }
        const AsioManager* getCurrentAudioDevice() const { return result.isEmpty() ? this : nullptr; }
    } unplugged, present;
    unplugged.result = "device not found";
    require(initialiseStartupAudio(unplugged, &savedAsio, 8) == "device not found" && unplugged.calls == 1
                && !unplugged.mayOpenAnother,
            "a failed saved ASIO device is reported, not replaced by another ASIO driver");
    require(initialiseStartupAudio(present, &savedAsio).isEmpty() && present.calls == 1, "a saved ASIO device that opens is kept");
    require(clampStartupOutputChannels(0) == 2 && clampStartupOutputChannels(100) == 64,
            "startup output count is clamped");
}

int main() {
    layoutTables();
    packing();
    monitorPrefs();
    startupOutputCount();
    std::cout << "ChannelLayoutTests OK\n";
    return 0;
}
