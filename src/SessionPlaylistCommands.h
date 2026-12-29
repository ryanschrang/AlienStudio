#pragma once
#include "ProjectDocument.h"

// PARITY-32 (Session playlists, format 132): create, switch, rename and delete the alternative clip columns of a Session
// track. One shared apply/refusal pair serves Preview and the live document, as in track_structure.
// A switch changes what the track's column launches, so it is refused while a Song region plays a cell of that track.
// MIDI and audio clips can be parked; a column with a rack-bound clip cannot.
namespace alien::session_playlist {
enum class Kind { create, switchTo, rename, remove };
struct Edit { Kind kind{}; int track{-1}, playlist{-1}; juce::String name; };   // playlist: its place among the track's playlists

inline juce::String clean(const juce::String& text) { return text.trim().substring(0, static_cast<int>(maxSessionPlaylistNameChars)); }

inline bool songPlaysTrack(const ProjectDocument& d, int track) {
    for (const auto* list : {&d.timeline.regions, &d.timeline.frozenOriginals, &d.timeline.takes, &d.timeline.parked})
        for (const auto& r : *list) if (r.playsCell() && r.row == track) return true;
    return false;
}
inline bool playsRackPattern(const ProjectDocument& d, int track) {
    for (int s = 0; s < d.sceneCount(); ++s) if (d.clip(track, s).rackClip != 0) return true;
    return false;
}
inline juce::String refusal(const ProjectDocument& d, const Edit& e) {
    if (e.track < 0 || e.track >= d.trackCount())
        return "There is no track " + juce::String(e.track + 1) + " (the project has " + juce::String(d.trackCount()) + ").";
    const auto& track = d.tracks[static_cast<std::size_t>(e.track)];
    if (track.settings.frozen()) return "A frozen track's clips cannot change. Unfreeze the track first.";
    const auto list = d.playlistsOf(track.id);
    if (e.kind == Kind::create) {
        if (list.size() >= maxSessionPlaylistsPerTrack) return "A track can have at most " + juce::String(static_cast<int>(maxSessionPlaylistsPerTrack)) + " playlists.";
        if (list.empty() && clean(e.name).isEmpty() && e.name.isNotEmpty()) return "A playlist name cannot be blank.";
        if (playsRackPattern(d, e.track)) return "A track with a Channel Rack clip cannot have playlists yet.";
        if (songPlaysTrack(d, e.track)) return "A Song clip plays this track's Session clips. Remove it before adding a playlist.";
        return {};
    }
    if (e.playlist < 0 || e.playlist >= static_cast<int>(list.size())) return "The track has no playlist " + juce::String(e.playlist + 1) + ".";
    if (e.kind == Kind::rename) return clean(e.name).isEmpty() ? juce::String("A playlist name cannot be blank.") : juce::String{};
    if (e.kind == Kind::remove) return list[static_cast<std::size_t>(e.playlist)]->active ? juce::String("Switch to another playlist before deleting this one.") : juce::String{};
    if (list[static_cast<std::size_t>(e.playlist)]->active) return {};   // already showing: nothing to do
    if (songPlaysTrack(d, e.track)) return "A Song clip plays this track's Session clips. Remove it before switching playlists.";
    if (playsRackPattern(d, e.track)) return "A playlist cannot keep a Channel Rack clip yet. Clear it before switching playlists.";
    return {};
}
inline juce::String apply(ProjectDocument& d, const Edit& e) {
    if (const auto why = refusal(d, e); why.isNotEmpty()) return why;
    const auto id = d.tracks[static_cast<std::size_t>(e.track)].id;
    const auto column = [&] {
        std::vector<library::ClipId> ids;
        for (int s = 0; s < d.sceneCount(); ++s) ids.push_back(d.cells[static_cast<std::size_t>(s)][static_cast<std::size_t>(e.track)]);
        return ids;
    };
    const auto setColumn = [&](const std::vector<library::ClipId>& ids) {
        for (int s = 0; s < d.sceneCount(); ++s) d.cells[static_cast<std::size_t>(s)][static_cast<std::size_t>(e.track)] = ids[static_cast<std::size_t>(s)];
    };
    const auto find = [&](int place) -> SessionPlaylist* { return d.playlistsOf(id)[static_cast<std::size_t>(place)]; };
    if (e.kind == Kind::rename) { find(e.playlist)->name = clean(e.name); return {}; }
    if (e.kind == Kind::remove) {
        const auto* target = find(e.playlist);
        d.sessionPlaylists.erase(d.sessionPlaylists.begin() + (target - d.sessionPlaylists.data()));
        if (d.playlistsOf(id).size() == 1) d.playlistsTrackDeleted(id);   // one playlist left is no playlist
        d.prune();
        return {};
    }
    if (e.kind == Kind::create) {
        if (d.playlistsOf(id).empty()) d.sessionPlaylists.push_back({id, "Playlist 1", true, {}});
        // Park the showing playlist's clips and start the new one empty.
        for (auto* p : d.playlistsOf(id)) if (p->active) { p->active = false; p->column = column(); }
        const auto count = static_cast<int>(d.playlistsOf(id).size());
        const auto made = clean(e.name);
        d.sessionPlaylists.push_back({id, made.isNotEmpty() ? made : "Playlist " + juce::String(count + 1), true, {}});
        setColumn(std::vector<library::ClipId>(static_cast<std::size_t>(d.sceneCount())));
        return {};
    }
    auto* target = find(e.playlist);
    if (target->active) return {};
    const auto incoming = target->column;
    for (auto* p : d.playlistsOf(id)) if (p->active) { p->active = false; p->column = column(); }
    target = find(e.playlist);   // the park above may not move entries, but re-find after any edit
    target->active = true; target->column.clear();
    setColumn(incoming);
    return {};
}
} // namespace alien::session_playlist
