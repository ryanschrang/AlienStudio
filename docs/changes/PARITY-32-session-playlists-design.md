# PARITY-32: Session-view playlists (design)

Status: design only, no code. This note is the format review the roadmap asks for before a new project format.

## What and why
Song tracks already have playlists (format 123: alternative arrangements of one track, one active, comping from an inactive one).
A Session track has no equivalent: its column of clips is one fixed set. A Session playlist is a named alternative column for one
Session track (take A / take B of a loop set, a verse set and a chorus set). One is active and is what the grid shows and plays;
the others are parked and can be switched in. The ROADMAP_STATUS row for PARITY-32 names this as the remaining gap.

## How the project holds a Session column today (read from main)
- `ProjectDocument::cells[scene][track]` holds a `library::ClipId` per cell; `clip(track, scene)` resolves content from the library.
- `ProjectDocument::prune()` keeps only clips that a cell, a Song placement or a rack pattern still names, then drops unused audio media.
  A clip that is parked anywhere else would be deleted by the next `prune()`. This is the main data-loss risk.
- A track is addressed by a stable id (`tracks[t].id`, universal `TrackId`); structural edits are in `TrackStructureCommands.h`
  (create, remove, move by adjacent swaps) and `SceneCommands.h` (insert, delete, swap scenes). Each edits `cells` directly.
- The file stores the grid by content (`ProjectData::clips[scene][track]`, `projectClipToVar`), not by clip id; linked cells are
  recovered because equal content is one clip.
- A Song region can play a Session cell: `Region::playsCell()` is `row` (track) plus `source` (scene). `bindRackClip` already refuses
  to rebind a cell a Song region plays.

## Model
`ProjectDocument::sessionPlaylists`: a list of `SessionPlaylist { std::uint32_t id; TrackId track; juce::String name; bool active;
std::vector<library::ClipId> column; }`.
- `column` has one entry per scene, in scene order, and is meaningful only while the playlist is parked. For the active playlist the
  column lives in `cells` as today, so every existing code path keeps working unchanged.
- A track has either no playlists (today's behaviour, nothing stored) or at least two, exactly one active, like Song playlists.
  Names are "Playlist N" by default, at most `maxPlaylistsPerTrack` (reuse `timeline::maxVersionsPerTrack`).
- Playlists are keyed by `TrackId`, not by track index, so moving a track needs no playlist edit.

## Invariants the document must check (`valid()` and on load)
1. Every playlist's `track` resolves to a Session track; per track exactly one is active when any exist.
2. Every parked `column` has exactly `sceneCount()` entries; every non-empty id exists in the library.
3. `prune()` adds every parked `column` id to its roots (and the media check walks parked columns too).
4. A frozen track has no playlist edits (same refusal as Song playlists).

## Operations (one Command Engine command each, one Undo step each, label added to `appendedLabels`)
- `NewSessionPlaylist{track}`: first call creates "Playlist 1" (the current column) and "Playlist 2" (empty), activates 2; later calls
  add an empty one. An option copies the active column instead of starting empty (clips duplicated, not linked).
- `SwitchSessionPlaylist{track, playlist}`: swaps the track's `cells` column with the chosen parked column and marks it active.
  Same scene count both sides, so no resizing.
- `RenameSessionPlaylist`, `DeleteSessionPlaylist` (deleting the active one activates its neighbour; deleting the second last
  leaves the track with a single column and removes the playlist records), then `prune()`.
- Refusals with a message: a frozen track, a track whose clip is being recorded into, a switch while a Song region plays a cell of
  this track (see below), over the limit, a name that is empty.

## Interactions to decide and handle
- **Track delete:** drop that track's playlists, then `prune()`. **Track move:** nothing (keyed by id).
- **Scene insert / delete / swap:** every parked column of every track gets the matching edit (insert an empty entry, erase an entry,
  swap two entries) in the same step, then `prune()`. This is the part most likely to be forgotten; one helper
  `forEachParkedColumn` used by the three scene commands keeps it in one place, with a test per command.
- **Song regions that play a cell:** a region names (track, scene). Switching a playlist changes the clip at that cell, so the Song
  would play different material. Recommended rule for slice 1: refuse the switch while any Song region (including parked regions
  and takes) plays a cell of that track, and say which one. A later slice can offer "switch and keep the Song as it is" by
  baking the region to a placement clip first.
- **Playing now:** switching while the track's clip plays stops that track's playing cell (as clearing a cell does today); queued
  launches for the track are cancelled. No automatic re-launch.
- **Linked clips:** a link is two cells with one clip id. Links across a switch (active and parked columns) are not kept; the
  copy option duplicates. Within one column links behave as today.
- **Rack pattern cells:** a cell bound to a rack pattern (`bindRackClip`) must not be parked, because the pattern slot is
  document-wide. Slice 1 refuses to create or switch playlists on a track that has a rack-bound cell.
- **Undo:** the commands snapshot the document the way Song playlist commands do; nothing new is needed for undo, but the limit on
  stored undo copies means big columns of audio are shared, not copied (library clips are shared pointers).

## File format 132
- New optional key `sessionPlaylists` at the project root, written only when at least one track has playlists:
  `[{ "id": n, "track": <universal track id>, "name": "...", "active": bool, "column": [ <clip as projectClipToVar>, ... ] }]`
  (one clip value per scene, an empty clip value for an empty cell). The active playlist stores no column (it is the grid).
- A reader below 132 that meets the key refuses with "Session playlists require format 132." (same pattern as format 123).
  Older projects load unchanged; a project without playlists writes no key, so it stays readable by older builds.
- Write order and parsing mirror `trackFoldersToVar` / `trackFoldersFromVar`; on read, rebuild library clips from content and the
  linked-clip recovery used for the grid.
- The format number 132 is free on main today (131 is MIDI-05). Check `gh pr list` and take the next free number at branch time.

## Slices
1. Model, invariants, `prune()` roots, file format 132, the four commands, scene and track structural edits, refusals,
   Command Engine tests (including a save/load round trip, Undo for each command, prune keeping parked clips, scene insert/delete/swap
   with parked columns, track delete, the refusal cases). No UI.
2. UI: a playlist menu on the Session track header (new, switch, rename, delete), the active name shown on the header.
3. Optional: copy-to-new, "switch and keep the Song as it is", Session-to-Song hand-off of a parked column.

## Tests to write first (slice 1)
- Create, switch, switch back: cells equal the original after two switches; one Undo per command.
- `prune()` after a switch keeps every parked clip (the data-loss test); a clip in no column is still pruned.
- Scene insert, delete and swap with parked columns on two tracks; track delete drops its playlists and their clips.
- Save and load: columns, names, which is active, linked clips inside one column; a project without playlists writes no key;
  a reader below 132 refuses the key; a corrupt column length is refused.
- Refusals: frozen track, rack-bound cell, Song region on the track, over the limit, empty name, bad track or playlist id.

## Not verified / open
- Nothing here is built or run. The Song-region rule and the rack-bound-cell rule are choices to confirm before slice 1.
- Audio cost of keeping several columns of audio clips loaded is not measured; parked audio stays in the library and in the file.
