#pragma once
#include <cstddef>
// The supported Session profile is 512 tracks and 128 scenes (LIVE-04: more than FL Studio's 500 mixer tracks). Alternate profiles
// can be compiled with the CMake ALIEN_SESSION_TRACKS and ALIEN_SESSION_SCENES settings.
#ifndef ALIEN_MAX_SESSION_TRACKS
#define ALIEN_MAX_SESSION_TRACKS 512
#endif
#ifndef ALIEN_MAX_SESSION_SCENES
#define ALIEN_MAX_SESSION_SCENES 128
#endif
namespace alien {
inline constexpr int maxSessionTracks = ALIEN_MAX_SESSION_TRACKS;
inline constexpr int maxSessionScenes = ALIEN_MAX_SESSION_SCENES;
// The supported release profile, which saved projects and the documentation assume today.
inline constexpr int supportedSessionTracks = 512;
inline constexpr int supportedSessionScenes = 128;
inline constexpr bool isSupportedCapacityProfile = maxSessionTracks == supportedSessionTracks
                                                && maxSessionScenes == supportedSessionScenes;
// Formats 8-31 numbered rack lanes after 16 rows. Each slot of the limit still costs a few tens of KiB
// whether used or not (docs/TRACK_CAPACITY_DESIGN.md), so the range stops at 1024.
static_assert(maxSessionTracks >= 16 && maxSessionTracks <= 1024,
              "Session track capacity must be between 16 and 1024");
static_assert(maxSessionScenes >= 32 && maxSessionScenes <= 256,
              "Session scene capacity must be between 32 and 256");
// Return track slots A-H: every track can send to each return in use, and each has its own FX rack.
// A slot keeps its letter while other returns come and go, so a track's send to it never moves.
// Eight is pre-allocated (docs/FEATURE_CHECKLIST.md, MIX-05: what each slot costs); returns A-D
// exist in a new project, and in every project saved before returns could be added and removed.
inline constexpr int maxReturns = 8;
inline constexpr int defaultReturns = 4;
// Group buses: a track's output can go to one of them instead of the master, and each has its own
// strip and FX rack. Every bus feeds only the master, so routing can never loop.
inline constexpr int maxBuses = 8;
inline constexpr std::size_t maxSessionPlaylistsPerTrack = 16, maxSessionPlaylistNameChars = 64;   // PARITY-32 Session playlists (format 134)
inline constexpr int maxVcas = 8;   // VCA faders (ROADMAP 7.2): each scales the faders of the tracks and buses assigned to it
}
