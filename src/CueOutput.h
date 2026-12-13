#pragma once
#include <atomic>
#include <bit>
#include <cstdint>

namespace alien {

inline constexpr int cueOnMain = -1;
inline constexpr int cueMuted = -2;
inline constexpr int physicalOutputLimit = 64;

struct CueOutputControls {
    std::atomic<std::uint64_t> activeChannels{};
    std::atomic<std::uint64_t> pflTracks{}; // Mixer track slots currently cued for this project.
    std::atomic<int> target{cueOnMain}; // Zero-based physical channel at the start of a stereo pair.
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
