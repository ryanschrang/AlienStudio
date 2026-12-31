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
// These numbers are saved in projects, so they do not follow the compiled track limit (LIVE-04). The
// first 32 tracks keep the layout every saved project uses; later tracks take two numbers each after
// the buses: before its FX, then after.
inline constexpr int numberedTracks = 32;
inline constexpr int trackPostTapBase = trackPreTapBase + numberedTracks;   // + track: after its FX, before its fader
inline constexpr int busTapBase = trackPostTapBase + numberedTracks;   // + bus: after the bus strip
inline constexpr int laterTrackTapBase = busTapBase + maxBuses;
inline constexpr int internalTapCount = laterTrackTapBase + 2 * (maxSessionTracks > numberedTracks ? maxSessionTracks - numberedTracks : 0);
inline constexpr int trackPreTap(int track) noexcept { return track < numberedTracks ? trackPreTapBase + track : laterTrackTapBase + 2 * (track - numberedTracks); }
inline constexpr int trackPostTap(int track) noexcept { return track < numberedTracks ? trackPostTapBase + track : laterTrackTapBase + 2 * (track - numberedTracks) + 1; }

enum class InternalKind { master, trackPreFx, trackPostFx, bus };
struct InternalSource { InternalKind kind{}; int index{}; };   // index: the track or bus slot

inline constexpr bool isInternalInput(int input) noexcept { return input >= internalInputBase; }
inline constexpr int internalInputForTap(int tap) noexcept { return internalInputBase + 2 * tap; }
// The tap an input number names, or -1 for a hardware input or a number that names nothing.
inline constexpr int internalTapOf(int input) noexcept {
    if (input < internalInputBase || (input - internalInputBase) % 2 != 0) return -1;
    const int tap = (input - internalInputBase) / 2;
    if (tap >= internalTapCount) return -1;
    // A build with fewer than 32 tracks has numbers that name a track it does not have.
    if (tap >= trackPreTapBase && tap < busTapBase && (tap - trackPreTapBase) % numberedTracks >= maxSessionTracks) return -1;
    return tap;
}
inline constexpr int internalInput(InternalKind kind, int index = 0) noexcept {
    switch (kind) {
    case InternalKind::master: return internalInputForTap(resamplingTap);
    case InternalKind::trackPreFx: return internalInputForTap(trackPreTap(index));
    case InternalKind::trackPostFx: return internalInputForTap(trackPostTap(index));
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
    if (tap < laterTrackTapBase) return InternalSource{InternalKind::bus, tap - busTapBase};
    const int later = tap - laterTrackTapBase;
    return InternalSource{later % 2 == 0 ? InternalKind::trackPreFx : InternalKind::trackPostFx, numberedTracks + later / 2};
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
