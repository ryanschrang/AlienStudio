#pragma once
// Internal audio as a track's recording input (ROADMAP 7.2, slice 2): "Resampling" (the master), another
// track before or after its FX, or a group bus. A track's input number below maxTrackInputs is a
// hardware channel, as always; from internalInputBase up it names one of these taps. A tap is a stereo
// pair, so its number is the left side and the next number is the right, exactly like two hardware channels.
#include "SessionCapacity.h"
#include <optional>

namespace alien {
inline constexpr int internalInputBase = 1000;
inline constexpr int resamplingTap = 0;                                  // the master, after its FX and fader
inline constexpr int trackPreTapBase = 1;                                // + track: the track's audio before its FX
inline constexpr int trackPostTapBase = trackPreTapBase + maxSessionTracks;   // + track: after its FX, before its fader
inline constexpr int busTapBase = trackPostTapBase + maxSessionTracks;   // + bus: after the bus strip
inline constexpr int internalTapCount = busTapBase + maxBuses;

enum class InternalKind { master, trackPreFx, trackPostFx, bus };
struct InternalSource { InternalKind kind{}; int index{}; };   // index: the track or bus slot

inline constexpr bool isInternalInput(int input) noexcept { return input >= internalInputBase; }
inline constexpr int internalInputForTap(int tap) noexcept { return internalInputBase + 2 * tap; }
// The tap an input number names, or -1 for a hardware input or a number that names nothing.
inline constexpr int internalTapOf(int input) noexcept {
    if (input < internalInputBase || (input - internalInputBase) % 2 != 0) return -1;
    const int tap = (input - internalInputBase) / 2;
    return tap < internalTapCount ? tap : -1;
}
inline constexpr int internalInput(InternalKind kind, int index = 0) noexcept {
    switch (kind) {
    case InternalKind::master: return internalInputForTap(resamplingTap);
    case InternalKind::trackPreFx: return internalInputForTap(trackPreTapBase + index);
    case InternalKind::trackPostFx: return internalInputForTap(trackPostTapBase + index);
    case InternalKind::bus: return internalInputForTap(busTapBase + index);
    }
    return -1;
}
inline std::optional<InternalSource> decodeInternalInput(int input) noexcept {
    const int tap = internalTapOf(input);
    if (tap < 0) return std::nullopt;
    if (tap == resamplingTap) return InternalSource{InternalKind::master, 0};
    if (tap < trackPostTapBase) return InternalSource{InternalKind::trackPreFx, tap - trackPreTapBase};
    if (tap < busTapBase) return InternalSource{InternalKind::trackPostFx, tap - trackPostTapBase};
    return InternalSource{InternalKind::bus, tap - busTapBase};
}
// A track's input setting: a hardware channel (a stereo pair also takes the next one), or an internal tap, always stereo.
inline constexpr bool validTrackInput(int input, bool stereo, int hardwareChannels) noexcept {
    if (isInternalInput(input)) return stereo && internalTapOf(input) >= 0;
    return input >= 0 && input + (stereo ? 1 : 0) < hardwareChannels;
}
// Whether a track can record now: an internal source always can; a hardware input needs the device to have it enabled.
inline constexpr bool inputUsable(int input, bool stereo, int deviceInputs) noexcept {
    return isInternalInput(input) ? validTrackInput(input, stereo, 0) : input >= 0 && input + (stereo ? 1 : 0) < deviceInputs;
}
} // namespace alien
