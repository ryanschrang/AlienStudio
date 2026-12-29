#pragma once
#include "ClipLibrary.h"
#include <juce_core/juce_core.h>
#include <cstdint>
#include <vector>

// PARITY-32 (Session playlists, format 132): a named alternative column of Session clips for one Session track. Per
// track there are none (the usual case) or at least two with exactly one active. The active playlist's clips are the
// track's column in `ProjectDocument::cells`, so everything that reads the grid is unchanged; a parked playlist keeps
// its clips here, one entry per scene in scene order (an empty id for an empty cell).
// Parked clips are MIDI or audio (audio since format 163). A column holding a rack pattern cannot be parked (see session_playlist::refusal).
namespace alien {
struct SessionPlaylist {
    std::uint64_t track{};            // SessionTrack::id (the track's own identity, so moving a track changes nothing)
    juce::String name;
    bool active{};
    std::vector<library::ClipId> column;   // parked playlists only: sceneCount() entries; empty while active
    bool operator==(const SessionPlaylist& other) const {
        return track == other.track && name == other.name && active == other.active && column == other.column;
    }
};
} // namespace alien
