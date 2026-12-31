#pragma once
#include "TrackMask.h"
#include <atomic>
#include <bit>
#include <cstdint>

namespace alien {

inline constexpr int cueOnMain = -1;
inline constexpr int cueMuted = -2;
inline constexpr int noAltSpeakers = -1;
inline constexpr int physicalOutputLimit = 64;
inline constexpr float monitorDimGain = 0.1f; // -20 dB

struct CueOutputControls {
    std::atomic<std::uint64_t> activeChannels{};
    AtomicTrackMask pflTracks; // Mixer track slots currently cued for this project.
    std::atomic<int> target{cueOnMain}; // Zero-based physical channel at the start of a stereo pair.
    // Dim solo: the linear gain of the tracks a solo would silence; 0 silences them. Monitoring only, so it
    // is never saved in a project and an export does not use it.
    std::atomic<float> soloDim{0.0f};
    // Control Room keys on the main monitor (REQ-27). Monitoring only, like dim solo: never saved, and meters,
    // exports, Cue and direct outputs do not hear them.
    std::atomic<bool> monitorDim{}, monitorMute{}, monitorMono{};
    // Speaker sets (REQ-27): while on, the monitor plays on the pair that starts at this zero-based physical channel
    // instead of the main speakers. With that pair not open on the device, the main speakers keep playing.
    std::atomic<bool> altSpeakers{};
    std::atomic<int> altPair{noAltSpeakers};
};

// JUCE packs active device channels into consecutive callback buffers. The first
// two buffers belong to Main, even when some lower physical channels are disabled.
inline int hardwareCallbackChannel(std::uint64_t activeChannels, int physicalFirst) noexcept {
    if (physicalFirst < 2 || physicalFirst >= physicalOutputLimit - 1 || physicalFirst % 2 != 0) return -1;
    const auto pair = std::uint64_t{3} << physicalFirst;
    if ((activeChannels & pair) != pair) return -1;
    const auto beforePair = (std::uint64_t{1} << physicalFirst) - 1;
    const int channel = std::popcount(activeChannels & beforePair);
    return channel >= 2 ? channel : -1;
}

} // namespace alien
