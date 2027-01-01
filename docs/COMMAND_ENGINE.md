# Command Engine

Roadmap workstream T1-02, checklist ID CMD-01. This note covers structural tracks, volume/pan, mute/solo, Session clips, Session scenes and what later
slices need. See [T1_02_COMPLETION.md](T1_02_COMPLETION.md) for the completion audit; CMD-01 remains partial.

## Why

Every user operation should become a named, undoable command with typed arguments. One command
layer then serves undo/redo, macros, key bindings, MIDI controller scripts, user scripts and,
much later, the Workflow Assistant, which would plan and preview through the same commands
instead of driving the UI.

## Design

Code: `src/CommandEngine.h`, tests: `tests/CommandEngineTests.cpp`.

- **Command.** A `std::variant` of small argument structs (`CreateTrack`, `DeleteTrack`,
  `MoveTrack`, `RenameTrack`, `ColorTrack`, `SetTrackVolume`, `SetTrackPan`, `SetTrackMute`, `SetTrackSolo`, `CreateClip`, `DuplicateClip`, `MakeClipUnique`). `name()` gives the stable name (for example
  `"RenameTrack"`) and `label()` the undo-menu text. `arguments()` and `parse()` convert a command
  to and from its name plus a JSON-style object (`{"track": 1, "name": "Bass"}`), so scripts and
  macros can store and replay commands. `parse()` refuses unknown names, missing or mistyped
  arguments and unknown argument names. Tracks are numbered from zero.
- **Refusal and document edit.** `refusal(doc, command)` says why a command cannot be applied
  (no such track, last track, track limit, blank name, colour outside the palette).
  `applyTo(doc, command)` makes the same change to a bare `ProjectDocument` that the controller's
  operation makes, with no engine involved.
- **Execute.** `CommandEngine::execute(command)` is a batch of one.
- **Batch.** `CommandEngine::batch(commands, label)` first previews the whole batch. If any
  command would be refused, it returns that command's index and reason and touches nothing: not
  the document, the engine, playback or the history (the redo stack survives). Otherwise it runs
  each command through the existing `ProjectController` operation (`addTrack`, `deleteTrack`,
  `moveTrack`, `renameTrack`, `setTrackColour`, `setTrackVolume`, `setTrackPan`, `setTrackMute`, `setTrackSolo`) and calls `commit(label)` once, which makes the
  batch one `DocumentHistory` step. If the controller still refuses a command part way (it should
  not, since the preview accepted it), `ProjectController::revertTo()` restores the document
  captured before the batch and nothing is committed.
- **Preview.** `CommandEngine::preview(commands)` applies the commands to a copy of the document
  and returns the resulting document plus one line per command ("Delete track 1 \"Track 1\"").
  The project, engine and history are never touched. Tests check that preview predicts
  `execute` exactly (`sameContent`, selection included) for every track command.
- **Undo/redo** stay the snapshot history in `DocumentHistory`; `CommandEngine::undo()`/`redo()`
  call the controller. There is no second undo stack.
- A command that changes nothing (rename to the same name, move to the same place) succeeds with
  `changed == false` and records no undo step, as the snapshot history already did.
- `MoveTrack {track, to}` is a real move (the tracks in between shift by one), done as adjacent
  swaps with the controller's `moveTrack(t, +-1)` and recorded as one undo step.

Controller additions are `setTrackColour()` with `trackColourCount`, `revertTo()`,
and the validated, uncommitted setters `setTrackVolume()` / `setTrackPan()` / `setTrackMute()` / `setTrackSolo()`.
The command engine records the final history step. No project format change.

### Track volume and pan

`SetTrackVolume {track, gain}` uses linear gain from 0 to 2: 0 silences the fader,
1 is unity and 2 is twice unity. `SetTrackPan {track, pan}` uses -1 for left,
0 for centre and 1 for right. Tracks are zero-based. Their argument objects are
`{"track": 0, "gain": 0.5}` and `{"track": 0, "pan": -0.25}` respectively.
Numbers may be integers or decimals; strings, booleans, null, missing/unknown
arguments and non-finite values are refused. Ranges are checked before narrowing
to the float values stored by the mixer.

Preview changes only its copied document. Execute writes the document and only
the addressed engine atomic through the controller, preserving the other track
settings. The caller commits once per batch. A repeated value (including a double
that rounds to the same stored float) adds no history entry. A later invalid
command prevents every earlier write; undo and redo restore document and controls.
These commands can follow CreateTrack or MoveTrack in the same batch.

CommandEngineTests covers these contracts, argument round trips and boundary
values. Build/test results are recorded in the feature PR. Real hardware listening
and automation interaction remain manual checks.

### Track mute and solo

`SetTrackMute {track, muted}` and `SetTrackSolo {track, soloed}` set explicit states.
JSON arguments are `{"track": 0, "muted": true}` and `{"track": 1, "soloed": false}`.
The state must be a boolean: numeric 0/1, strings, null and missing/unknown arguments
are refused. Solo is additive; it does not clear another track's solo state or change mute.
Preview, batch refusal, no-op detection and undo/redo follow the volume/pan contracts.
Only the addressed document field and live engine control change. Session's left-click
mute light, right-click solo light and S button now execute these named commands. A
successful command sends a refresh-only notification to the mixer, without a second
legacy commit; busy refusal sends no edit notification. Session volume/pan gestures also use named commands (see below).
Master volume now uses SetMasterVolume; bus, return and send controls retain their direct editing paths.

CommandEngineTests covers true/false JSON round trips, strict types, side-effect-free
preview, live controls, preserved mix/other solo states, busy/invalid-target refusal,
redo preservation and sequential create/reorder batches. Manual listening remains pending.
SessionViewTests drives the actual controls and checks one-step undo/redo, dirty state,
additive solo, busy refusal, refresh notifications and unchanged selection/queued launches.

### Session volume and pan gestures

The Session strip's volume/pan drag, Shift fine adjustment, mouse wheel and
double-click reset execute `SetTrackVolume` / `SetTrackPan`. Each accepted change
updates the document, the addressed live atomic, dirty state and history through
the same command path. The host receives only a refresh notification; Session
controls no longer invoke the Mixer's legacy edit/commit callback. Other mix
controls, selection and queued clip launches retain their values.

`execute` and `batch` accept an optional history grouping key. Ordinary keys use
the existing 1.5-second window, used for repeated wheel edits on the same control.
A drag supplies a unique key with `continuous=true`; adjacent updates merge even
after a pause. Releasing and starting another drag creates a new key. A reset
has no grouping key, so it is a separate command. Unrelated intervening edits
and undo break adjacency: grouping never absorbs someone else's command.

Busy commands and unchanged values write nothing and preserve redo. A drag that
becomes busy or whose row is replaced/reordered stops accepting queued events;
changes already accepted remain undoable. Gestures preserve the existing ranges,
whole-percent rounding, centre/unity snapping and fine movement. No saved format
or engine-capacity change. Bus, return and send controls remain later command slices.

CommandEngineTests covers grouping, refusal and interleaved commands.
SessionViewTests drives real handlers, including a pause beyond the timed window,
separate drags, wheel/reset, undo/redo, no-ops, busy transitions and stale rows.
Exact build/test results belong in the PR; listening remains a manual check.

### Known limits of these slices

- The Session track menu, rename box and add-track button use named commands. Commands own
  the undo commit; the view refreshes structure/title without invoking the legacy edit-commit callback.
  Scene edits now use commands too. Master volume uses commands; bus/return/send controls retain their controller paths. SessionViewTests covers
  menu add/move/delete, one-step undo/redo, busy refusal and host refresh notifications.
- `applyTo()` repeats the document half of the controller's track operations so a preview can run
  without an engine. The preview-equals-execute tests guard against drift. A later slice could
  move those document edits into one shared place that both use.
- Recording state, frozen tracks and the live drum route are handled exactly as the controller
  handles them today (deleting a track during a take abandons the take).

## Future commands

This table is historical: several commands listed as needing work (returns, buses, inserting a device, tempo,
song sections and chords) now exist. `src/CommandEngine.h` is the current list.

| Command | Maps onto today | Needs new work |
| --- | --- | --- |
| CreateTrack, DeleteTrack, MoveTrack, RenameTrack, ColorTrack | Done in this slice | - |
| CreateClip | Implemented for an empty Session MIDI cell | Song placement creation and asynchronous audio import remain |
| DuplicateClip | Implemented for independent MIDI/audio/offline/rack Session copies with explicit source/destination cells | Song placement command duplication remains |
| MakeClipUnique | Implemented for MIDI/audio/offline/rack Session content | Song placement command wrappers remain |
| SetTrackVolume, SetTrackPan | Implemented: command setters write document then the addressed engine control | Session and Mixer track UI adopted; other parameter targets remain |
| SetParameter (other targets) | Track and master volume use dedicated commands; other mixer targets still use controller readback/commit | Remaining targets need command wrappers |
| AutomateParameter | `AddAutomationPoint`, `MoveAutomationPoint`, `RemoveAutomationPoint`, `SetAutomationRead` on track, send, plugin and macro lanes | Implemented |
| CreateSend | Up to eight dynamic returns with per-track send level and pre/post (`TrackSettings`) | Command wrappers for return creation and send settings |
| CreateBus, RouteTrack, CreateGroup, AddToGroup | Existing group buses and track output routing (T1-05) | Pure Preview and noncommitting command/controller adapters; UI adoption |
| InsertDevice, MoveDevice, RemoveDevice | `setPluginRacks` records rack edits after `PluginHost` changes the live instances | Plugin instances are runtime state; needs a host-side command path |
| SetTempo | `setBpm` (whole BPM, unfreezes frozen tracks) | Tempo map (T1-01, TEMPO-01) |
| SetChord | Piano roll chord stamping on clip notes only | Chord track |
| SetArrangementSection | Timeline markers (`addMarker`, `moveMarker`, `removeMarker`) | Arrangement sections |

### Mixer track controls

Mixer track volume, pan, mute and solo execute the same named commands as Session.
Each slider drag uses a unique continuous history key, so even a paused drag is
one Undo step; a later drag or discrete edit starts another step. The command
updates document and engine together. The host notification only refreshes the
other view. Busy projects refuse these edits, and queued events from a strip
whose track identity no longer matches its row are ignored. Instrument, send,
return and bus controls retain their existing edit paths.

## Session clip creation and duplication commands

Use the Session **Copy / link** menu to create an empty MIDI clip, duplicate an existing MIDI/audio/rack clip
into the next free cell on its track (wrapping through existing scenes), or make
linked content independent. A full track needs a free cell/new scene before
duplicating; these actions never overwrite occupied cells or silently add scenes.
Allocated empty MIDI clips are displayed as clips and survive save/reopen and
clipboard copying through the existing saved pattern-identity field. No project
format version changes. Ordinary unallocated empty cells remain empty.

| Name | Arguments (zero-based) | Behavior |
| --- | --- | --- |
| CreateClip | `track`, `scene` | Allocate a default-length, empty MIDI clip in an unused cell |
| DuplicateClip | `track`, `scene`, `toTrack`, `toScene` | Independent copy of the current MIDI/audio/rack source into an unused cell |
| MakeClipUnique | `track`, `scene` | Detach shared MIDI/audio content (already-independent is a no-op), or copy a rack source |

Preview and execution use pure document operations in MidiClipCommands.h (creation)
and SessionClipCommands.h (all-type duplication).
Previews do not consume live identities. Create/duplicate select the destination;
Undo restores the selection before the batch, while Redo selects the final
destination. The history step has optional separate Undo focus, leaving all
existing commands' focus behavior intact. Ordinary independence keeps selection and
playing voices unchanged. The host refreshes without making another commit.

Busy projects, recording/count-in, frozen destinations, invalid addresses and
occupied destinations are refused. DuplicateClip and MakeClipUnique support audio/offline-audio
and rack cells; duplication is described below and independence uses the clipboard reducer. A stale menu checks captured track/scene/clip identities before
acting. CommandEngineTests and SessionViewTests cover Preview/live agreement,
sequential batches, atomic refusal, no-op/redo preservation, link independence,
empty-clip persistence, focus and actual menu actions. Audio imports, Song
placement command wrappers and remaining rack/channel edits remain later work.

## Session scene commands

`CreateScene {}`, `DuplicateScene {scene}`, `MoveScene {scene, to}`,
`RenameScene {scene, name}` and `DeleteScene {scene}` use zero-based addresses.
Move is an absolute destination. Duplication inserts an independent copy after
its source, including audio/MIDI clips and independent Channel Rack sources.
Scene limits, last-scene protection and frozen original references are checked
before execution. Recording/count-in and busy state refuse the entire batch.

Session's add-scene button, scene menu and rename prompt use the commands;
notifications refresh the host without a second commit. Deferred menus reject
replaced/reordered rows; a pending rename follows its captured scene identity.
Previews allocate runtime object IDs only in a local scoped stream, including
existing track-creation previews. They no longer consume global UI identities.

The document reducer is in SceneCommands.h; live execution retains existing
controller playback/structure handling. The completion audit records the
remaining command families and UI migrations. No project-format change.

## Session clip deletion

`DeleteClip {track, scene}` uses zero-based Session cell addresses. The existing
**Clear clip** button invokes this command for MIDI, online/offline audio, rack
assignments and explicitly empty MIDI clips. It removes the addressed cell, not
the shared content of linked cells or the rack pattern. Existing cell-based Song
placements become silent; independent placement/rack sources are preserved.
Selection and unrelated queued launches/transport remain unchanged. The addressed
live ordinary cell receives an empty launch through the existing mailbox. Clearing
a rack assignment does not stop the shared rack source already playing.

Preview and execution share SessionClipCommands.h; Preview has no engine/history
side effects. Batch validates every command before live effects and records one
Undo/Redo step. Undo restores clip identities, links and immutable media. An absent
cell succeeds without a history entry or discarding redo. Invalid addresses,
frozen tracks, busy state and recording/count-in refuse live deletion. No project
format change. The host reloads its piano roll after success without emitting a
second edit; the button also enables clearing allocated clips with zero notes.

## Clipboard paste and all-type independence

`PasteClip {track, scene}` and `PasteLinkedClip {track, scene}` replace a Session
cell. They use the clipboard captured at the start of each Preview/Batch call;
serialized arguments contain the destination address, not the clipboard or media.
Replaying a parsed paste uses the current clipboard. Copy is a non-undoable
clipboard action; it is not part of a command batch. Preview/live comparison
requires unchanged clipboard/document input between calls. Pure `refusal` and
`applyTo` accept an explicit Clipboard context; missing context refuses paste.

PasteClip uses ordinary MIDI/audio content as it was when copied, even if the
original cell was edited or removed. PasteLinkedClip resolves the remembered
source identity in the sequential document and uses its current shared content;
a deleted/pruned source refuses. Explicit empty clips and offline audio are kept.
Rack paste retains existing behavior: it copies or links the current shared rack
source by identity, rather than storing a rack-pattern snapshot in the clipboard.
MakeClipUnique supports MIDI, audio and rack cells. Independent ordinary content
is a no-op; rack independence creates a new rack source. Rack capacity and Song
cell-binding failures roll back the pure reducer, so Preview refuses before any
live publication. Paste preserves selection and unrelated playback requests.

All three menu actions use commands and refresh-only host callbacks. Stale
track/scene/cell identities refuse; busy state, recording/count-in and frozen
destinations refuse. No project format changes. New audio imports and remaining rack/channel edit wrappers remain follow-ups.

## Session clip movement

`MoveClip {track, scene, toTrack, toScene}` moves a Session cell into an empty
cell and selects its destination. The Copy / link menu offers **Move clip to**,
grouped by destination track and scene. MIDI (including explicitly empty clips),
audio/offline audio and rack assignments retain the exact clip identity, linked
content and media. The shared rack pattern is not copied or deleted. No project
format change. Moves use the same pure reducer for Preview and live execution.
Batch applies sequential moves as one Undo/Redo step, including before/after
selection. A same-cell move is a no-op preserving redo.

Occupied or invalid destinations, empty sources, frozen source/destination tracks,
busy state and recording/count-in refuse. Moving does not rewrite Song: source
or destination cell references in Song regions, takes or frozen originals refuse;
make those placements independent first. Independent placement clips and rack
placements keep their sources. The popup validates both captured source and
destination track/scene/cell identities before applying its command.

Moving never launches the destination automatically. An already-requested ordinary
source is republished empty; an already-requested ordinary destination receives
its moved content. Another scene's queued request or pending stop is preserved.
Shared rack playback continues by source identity; moving an assignment does not
transfer running rack voices between tracks. A requested ordinary destination
receives a stop if its new assignment is rack content. Native listening and held
notes still require manual Windows acceptance separate from automated tests.

## All-type DuplicateClip

`DuplicateClip {track, scene, toTrack, toScene}` keeps its stable arguments and now
supports audio/offline audio and rack clips as well as MIDI. **Duplicate clip to
free cell** in Copy / link chooses the next eligible empty cell on the same track,
wrapping through existing scenes. It does not add scenes, overwrite cells, launch
the copy or change the clipboard. The destination is selected. Undo restores the
prior selection; Redo selects the final destination of a batch.

Ordinary audio/MIDI copies get independent library clip/pattern identities and
preserve clip metadata, while immutable decoded/streamed media is shared. Rack
copies allocate a new independent pattern/source while retaining current rack
editor selection and channel routing. The pure reducer is shared by Preview and
execution. Sequential batches check rack capacity before live effects, and
invalid later commands refuse the whole batch. Rack destinations referenced by
cell-based Song regions/takes/frozen originals refuse (as rack assignment does).
Occupied/invalid/frozen destinations, missing sources, busy and recording/count-in
states refuse. Reading a frozen source into another unfrozen track is allowed.
No project format change. Another scene's queued request and pending stops remain
untouched; an already-requested destination receives its new ordinary content or
an ordinary stop for a rack assignment. Rack playback does not start automatically.

CommandEngineTests and SessionViewTests cover pure/live identity agreement,
clipboard isolation, media sharing, offline copies, rack capacity, selection and
history, stale source menus, guards and actual audio/rack duplicate menu actions.
Manual Windows listening and streamed-media acceptance remain separate from CI.

## Rack pattern creation and Session assignment

`CreateRackPattern {}` appends and selects an empty Channel Rack pattern.
The Channel Rack New pattern button/menu invokes this named command. It keeps
Session selection and channel/plugin routing unchanged. It does not instantiate
plugins, issue a rack-launch request or add a Session cell.

`AssignRackClip {track, scene, clip}` binds an existing rack source to a Session
cell, replacing its old cell reference without rewriting other linked cells.
The Copy / link assignment submenu invokes the command with a stable source ID,
so a missing source refuses instead of resolving another pattern by slot. JSON
`clip` is a positive canonical decimal **string**, including for small identities,
to preserve all 64 bits in scripts. Numeric, signed, padded and overflowing values
refuse parsing. Source existence is validated against the sequential document.

Both commands share RackCommands.h for pure Preview and live execution. Batch
validates all commands before live effects and records one Undo/Redo step.
Preview neither consumes live IDs nor creates plugin instances. Assignment to
the same source is a no-op preserving redo. Assign preserves Session selection
and clipboard; it stops only the addressed ordinary track as the existing UI
assignment did. Shared rack voices are not launched or transferred automatically.
The source and destination popup identities are revalidated before assignment.

Busy projects and recording/count-in refuse both commands. Creation refuses at
the rack pattern limit or when a rack channel routes to a frozen track, retaining
the existing editRack protection. Assignment refuses frozen/missing destinations,
missing source IDs and cell-based Song/take/frozen-original references. Undo
restores the pattern bank, editor pattern selection and replaced cell content.
No project format change. Clone/rename/delete/step/channel command migration and
asynchronous audio import plans remain unfinished; T1-02 is still partial.

## Remove Session clip audio

`RemoveClipAudio {track, scene}` migrates the existing Session **Remove audio**
button to the Command Engine. Preview uses the same pure document edit as live
execution; sequential Batch is one Undo/Redo step and missing audio is a no-op
preserving redo. Online and offline audio use the same path without decoding or
file access. Host notifications refresh the piano roll/UI without another commit.

Existing linked behavior is preserved: remaining MIDI notes/custom loop content
edits the shared clip pattern, removing audio from its links while retaining notes
and identities. A default empty remainder instead clears only the addressed cell;
other linked audio cells keep their content. Undo restores exact media references
and sharing. Invalid/frozen cells and busy/recording/count-in edits refuse. If a
shared pattern would be edited, frozen linked tracks also refuse before mutation.
Only affected currently requested cells are republished; other queued launches,
pending stops and transport are preserved. No project format change. Asynchronous
imports still need a separate prepared-result boundary and remain unfinished.

## Prepared Session audio import results

`SessionAudioImportPlan.h` provides a pure destination plan and decoded-result
boundary for the existing Session file importer (claim #205). Planning records
project scope, stable track/scene IDs, the addressed cell identity, immutable
library content and prior media reference. It does no file I/O and touches no
engine/history. Decoding stays on the controller worker pool.

Completion resolves the stable destination and validates its current content
before retaining media or publishing anything live. It follows track/scene reorder
and ignores current selection; project replacement, removed targets or edits to
shared content invalidate the plan. Invalid decoded assets, frozen targets/linked
content, rack assignments and recording/count-in/busy states refuse. A pure
`apply` builds a candidate document; the controller retains only a validated asset,
installs that candidate and records one Import audio undo step. Other queued
launches and pending stops remain unchanged; affected requested links refresh.

The plan holds runtime immutable pointers and is not a persisted/JSON command.
No project format change.

## Session audio import command

`ImportClipAudio {prepared}` installs a decoded result through the boundary above.
Its argument is an immutable prepared plan and decoded clip, so `parse` refuses it:
decoded audio cannot be written as arguments. Preview and Execute never decode.
Callers decode first through the free functions in `CommandEngine.h`:

- `importAudioFile` replaces audio in a cell (the Session Import audio button).
- `importSampleToCell` only fills an empty cell (browser and Explorer drops), and
  refuses if something arrives there while decoding.
- `installDecodedAudio` installs a finished take or tempo render.

Preview is pure: it retains no audio and publishes nothing. Execute is one Import
audio undo step, follows the track and scene identities in the plan, and leaves the
selection alone. It refuses during recording or count-in, while busy, when the clip
changed during decoding, and before retaining audio over the 512 MiB storage limit.
A linked cell shares the new audio. In a Batch, later commands see earlier imports.

Sample imports placed on the Song timeline use `importSampleToSong` and are not this
command. Any later processed-audio entry point must reuse this validation model
rather than decode or call plugins from Preview.

## Send and return commands

Sends and returns are addressed by return slot, where 0 is send A. Slots never move,
so removing a return leaves the others in place. The JSON argument is `return`.

- `SetTrackSend {track, return, level}` takes a finite linear level from 0 to 1.
- `SetTrackSendMode {track, return, preFader}` switches a send between pre-fader and
  post-fader.
- `CreateReturn {}` takes the first free slot and its default name.
- `RenameReturn {return, name}` trims the name and refuses a blank one.
- `DeleteReturn {return}` also turns off every track's send to it, and drops its send
  automation, its FX and any sidechain keyed by its output.

`ReturnCommands.h` holds the pure return reducers, shared by Preview and the
controller. A reused slot gets a fresh track identity in Preview and live alike.
A send to an unused slot refuses. All five refuse while the project is busy. The
three return commands also refuse during recording or count-in; send levels and
modes stay adjustable, as the track fader does.

The Mixer send knobs and switches, Add return button and return menu use these
commands. One knob drag is one undo step. Before a removal the Mixer captures live
plugin state, and after any return command the host rebuilds the plugin racks.
A script running `DeleteReturn` directly drops the saved FX in the document, and has
no such host step until the device commands exist.

## Return strip and bus commands

Return strips and buses are addressed by slot, and slots never move. The JSON
arguments are `return` and `bus`.

- `SetReturnVolume {return, gain}` and `SetBusVolume {bus, gain}` take a finite linear
  gain from 0 to 2 (1 is unity), the range of a track fader.
- `SetReturnPan {return, pan}` and `SetBusPan {bus, pan}` take a finite number from -1
  (left) to 1 (right).
- `SetReturnMute {return, muted}`, `SetBusMute {bus, muted}` and
  `SetBusSolo {bus, soloed}` take a boolean.
- `CreateBus {}` takes the first free slot and the lowest free "Bus n" name.
- `RenameBus {bus, name}` trims the name and refuses a blank one.
- `DeleteBus {bus}` also sends its tracks to the master, and drops its FX and any
  sidechain keyed by its output. Other buses keep their slots.

`BusCommands.h` holds the pure bus reducers, shared by Preview and the controller. A
reused slot gets a fresh track identity in Preview and live alike. An edit to an unused
slot refuses, and all ten refuse while the project is busy.

Strip volume, pan, mute and solo stay adjustable during recording and count-in, as the
track fader does. The three bus structure commands refuse then, as the return ones do,
because they rebuild the engine routing and the plugin racks.

The Mixer return and bus strips, Add bus button and bus menu use these commands. One
drag is one undo step. A drag remembers the slot's occupant and the project, so a value
arriving after either changed is refused. Other strip edits, such as typed values, use a
timed key per control. Before a deletion the Mixer captures live plugin state, and after
any bus structure command the host rebuilds the plugin racks. A script running
`DeleteBus` directly drops the saved FX in the document, and has no such host step until
the device commands exist.

## Routing commands

- `SetTrackOutput {track, bus}` sends a track to a bus slot, or to the master with -1. A
  track's bus is also its group, so there is no separate membership command.
- `SetSidechain {stage, rack, effect, from, source}` chooses what keys an effect. `stage`
  is `track`, `bus`, `return` or `master`; `rack` is the track or slot (0 for the master);
  `effect` is the FX slot. `from` is `track` (before its FX), `post` (after its fader),
  `bus` or `return`; `source` is that track or slot, or -1 for no key.

`SidechainCommands.h` holds the pure reducer. A key must exist and be made before the
rack runs: a track's FX hears only other tracks before their FX, a bus's FX hears tracks,
a return's FX also hears buses, and the master hears everything. An empty FX slot and a
frozen track's rack refuse.

Rerouting is one atomic store, so `SetTrackOutput` stays live during recording and
count-in, as a fader does. `SetSidechain` refuses then, because the rack rebuild takes
the audio callback down. Both refuse while the project is busy.

The Mixer output menu and the Plugins sidechain menu use these commands. Before a key
changes, the host captures live plugin state, and afterwards it rebuilds the plugin racks.
Preview never touches a plugin, so it does not know whether an effect has a sidechain
input; one without an input stays unkeyed when the racks rebuild. A script running
`SetSidechain` directly changes the saved key, and nothing rebuilds the racks for it.

## Device commands

T2-03's **Add mastering chain** (Plugins page, Master FX) adds no command. `MasteringChain.h`
builds three `InsertDevice` commands for the master rack (Alien EQ, Alien Compressor, Alien
Limiter, each carrying its settings as saved state, appended after the effects already there)
and runs them as one batch named "Add mastering chain", so one Undo removes all three. It
refuses when fewer than three Master FX slots are free, during recording or count-in and while
the project is busy, before live plugin state is captured. MasteringChainTests.h covers it.

`InsertDevice {stage, rack, slot, description}`, `RemoveDevice {stage, rack, slot}`,
`MoveDevice {stage, rack, slot, to}` and `SetDeviceBypass {stage, rack, slot, bypassed}`
edit the devices in a track, bus, return or master rack through a pure reducer in
`DeviceCommands.h`. A slot of -1 is a track's instrument; other slots are FX slots. An
instrument replaces the one there and cannot move. `to` is the slot the effect ends up in.
A rack holds eight effects. Refusals cover a missing rack or device, a frozen track, a
description that is not a plugin, an instrument in an FX slot and the reverse. Recording,
count-in and a busy project refuse too, because the rack rebuild takes the audio callback
down; the older Plugins buttons did not refuse during recording.

`InsertDevice` carries the device and its identity, so Preview and execute agree and the
same device cannot go in twice. Parsing the script form gives it a new identity. Preview
never creates or calls a plugin, and checks only the saved description.

The Plugins page's Add, Bypass, Remove and Move buttons and the browser's double click run
these commands. `CommandEngine::executeWithPlugins` gives them and the sidechain menu one
host flow: refuse first, capture live plugin state only for an edit that changes something,
execute, then rebuild the racks. Undo rebuilds them through `onDocumentRestored`. `CommandEngine::batchWithPlugins` does the same for a batch
that mixes plugin edits with other families (T1-02): it predicts the whole batch, captures once, runs it as one Undo
step and rebuilds once, and a late refusal anywhere in it captures and rebuilds nothing; the mastering chain and FX rack
presets use it. Live
settings captured first form their own "Change plugins" step when they differ from the
saved ones, as they did before, so one Undo reverts the edit and leaves those settings. A
script running these commands directly has no capture or rebuild step. A lane automating a
removed plugin stays saved, as before, and comes back with Undo. Rack-channel instruments
and generic parameter or automation commands are not part of this family.

`LoadFactoryPreset {stage, rack, slot, preset}` loads a stock effect's or instrument's factory preset, named by its
stable id; slot -1 is a track's instrument. It prepares the new state from the device's saved state on an isolated copy
and refuses a plugin, an empty slot, a frozen track, recording, and an id the effect does not have (the message lists
the ids). It is on the Script Console's list: the console saves the live racks into the project before applying and
rebuilds them after. A preview can't see knobs that have moved since the state was saved, so a script that loads a
preset can be applied even when the preview would show no change. The person's own presets have no script form.

## Tempo and time signature commands

`SetTempo {bpm}` sets the project tempo, a whole number from 60 to 200. It refuses a value
outside that range rather than clamping it. On the Song, `SetTempoChange {tick, bpm}`,
`MoveTempoChange {tick, to}`, `RemoveTempoChange {tick}`, `ClearTempoChanges`,
`SetMeterChange {bar, numerator, denominator}`, `RemoveMeterChange {bar}` and
`ClearMeterChanges` edit the tempo and time signature changes. Bars count from 0. All eight
share a pure reducer in `TempoCommands.h`, with the same Undo labels the editors had.

Frozen audio was rendered at the old tempo, so an edit that changes the tempo unfreezes every
frozen track, in the same Undo step. The reducer does this, so Preview's document and its
description show it. A tempo edit is judged against the unfrozen song, which can be shorter,
so a change that would fall outside it is refused before anything thaws. A time signature
leaves frozen tracks frozen. An edit that changes nothing never unfreezes and preserves redo.

A busy project refuses all of them. Tempo changes refuse while recording, as their editors
did. The project tempo and time signatures stay editable while recording, as before, unless
the song has warped audio, which then refuses all eight from count-in until recording ends.

The transport's tempo control runs `SetTempo` through `setProjectTempo`. Wheel steps within a
moment form one Undo step. A drag is an audition: the engine follows it and warped audio is
gated, but the project does not change until the release, which is one `SetTempo`. So frozen
tracks now unfreeze at the release instead of on the first movement, and play back at the
dragged tempo until then. The Song ruler's tempo and time signature editors run these commands
too. `ProjectController::setBpm`, `commit` after it and `editTempoMap` remain for tests and
are not reached from the UI; removing them belongs with the obsolete route cleanup.

## Rack channel commands

`AddRackChannel {sound}`, `AddRackSynthChannel {preset}`, `RemoveRackChannel {channel}`,
`MoveRackChannel {channel, to}`, `DuplicateRackChannel {channel}`, `RenameRackChannel {channel, name}`,
`SetRackChannelVolume {channel, volume}`, `SetRackChannelPan {channel, pan}`,
`SetRackChannelMute {channel, muted}`, `SetRackChannelSolo {channel, soloed}`,
`SetRackChannelOutput {channel, output}` and `SetRackChannelChoke {channel, group}` share a pure
reducer in `RackChannelCommands.h`. An empty `sound` adds an empty sampler. Channels count from 0,
and an output of -1 is the master.

Refusals cover a missing channel, track, preset or built-in sound, values out of range, a blank
name, a full rack, and any edit that would leave a rack channel routed into a frozen track. An
edit that changes nothing preserves redo. A busy project refuses them. Recording does not, as
the Channel Rack allowed these edits before.

`DuplicateRackChannel` carries the copy's plugin identity, so Preview and execute agree. Parsing
the script form gives it a new one. The host rebuilds after the commit, only if which channel
holds which plugin has changed.

The Channel Rack's channel menu, add menu, mute and solo buttons, volume and pan knobs run these
commands, one per selected channel in one batch, with the same Undo labels. A knob gesture merges
under its key. A refusal now shows as a message, except during a knob gesture.

## Rack step, pattern and swing commands

`SetRackStep {pattern, channel, step, on}`, `SetRackStepValue {pattern, channel, step, field, value}`,
`FillRackSteps {pattern, channel, every}`, `RotateRackSteps {pattern, channel, distance}`,
`ReverseRackSteps {pattern, channel}`, `RepeatRackSteps {pattern, channel, period}`,
`ClearRackSteps {pattern, channel}`, `SetRackPatternLength {pattern, length}`, `SetRackRowLength {pattern, channel, length}` (a step row's own loop length; 0 follows the pattern), `SetRackRowRate {pattern, channel, rate}` (0 1x, 1 1/2x, 2 2x, 3 1/4x, 4 4x), `SetRackSwing {amount}`,
`CloneRackPattern {pattern}`, `ClearRackPattern {pattern}`, `RenameRackPattern {pattern, name}` and
`DeleteRackPattern {pattern}` share a pure reducer in `RackPatternCommands.h`. Each names its pattern, so
it does not depend on which one is shown. `field` is velocity, pan, pitch, probability, gate, nudge,
ratchet or condition (a trigger condition, an index into `rack::conditionNames`: 0 every pass, 1-9 the A:B
pairs 1:2 to 4:4, 10 the first pass only, 11 every pass but the first).

Refusals cover a missing pattern, channel or step, values out of range, a blank name, a full rack,
deleting the last pattern or one the Session or Song uses, a shortening that would cut a note, and any
edit while a rack channel feeds a frozen track (deleting a pattern excepted, as before). An edit that
changes nothing preserves redo, and that includes step edits on a channel that plays notes, so a mixed
selection still runs. A busy project refuses them. Recording does not, as the Channel Rack allowed these
edits before.

The step grid, the value graph, the channel menu's fill, rotate, reverse, repeat and clear items, the
length and swing controls and the pattern menu's clone, clear, rename and delete items run these commands
with the same Undo labels. A paint stroke, graph stroke or swing drag merges under its key. A refusal shows
in the hint line, except during a gesture.

## Rack sound and paste commands

`SetRackChannelSound {channel, sound}`, `SilenceRackChannel {channel}`, `SetRackChannelSynth {channel, preset}` and
`SetRackChannelPlugin {channel, description, name}` extend the rack channel reducer. `PasteRackSteps` extends the
pattern reducer and carries the copied steps as data, so like `ImportClipAudio` it has no script form.
`SetRackChannelPlugin` carries the new plugin's identity, so Preview and execute agree, and Preview never loads a
plugin. The host rebuilds after the commit. An empty `name` keeps the channel's name.

The channel menu's built-in sound, silence, synth preset, plugin and paste items run these commands, one per selected
channel in one batch, with the same Undo labels. A refusal shows as a message.

## Rack notes, groove and sample commands

`SetRackChannelNotes {pattern, channel, notes}` stores a channel's whole note sequence, and `ImportRackGroove
{groove, name}` adds a read MIDI file as a new selected pattern. Both extend the pattern reducer. `LoadRackSample
{channel, path, name, clip}` extends the channel reducer. All three carry their content as data, so none has a script
form.

The piano roll runs `SetRackChannelNotes` under one key per gesture, so a drag is one Undo step. Notes that match what
the channel already shows change nothing, so opening a step channel does not turn it into a note channel. When the
project refuses an edit, the status bar says why and the roll goes back to the stored notes when the gesture ends.

The pattern menu, browser drags and Explorer drops all import grooves through `ImportRackGroove`.

`command::loadRackSample` decodes the file off the message thread, then runs `LoadRackSample`. Preview and refusal do
not retain audio, and the audio is retained only for an accepted edit. Loading the file a channel already names makes
no Undo step, but the new decode replaces the old one.

No rack edit in product code calls `editRack` now.
`ProjectController::setRackChannelNotes`, `deleteRackPattern`, `setRackPlugin`, `setRackSynth` and `setRackBuiltin` stay for their tests until
the final route cleanup.

## Song marker and loop commands

`AddSongMarker {tick, name, colour}`, `MoveSongMarker {marker, tick}`, `RenameSongMarker {marker, name}`,
`ColourSongMarker {marker, colour}` and `RemoveSongMarker {marker}` edit the Song's markers, and `SetSongLoop
{start, end, enabled}` sets the loop range and switches it on or off in one step. They share a pure reducer in
`SongMarkerCommands.h`.

A marker is named by its id. Ids last while the project is open; a project gives its markers new ids when it opens.
`AddSongMarker` carries its new marker's id, so Preview and execute agree, and reading it from a script gives it a
fresh one. Names are trimmed and cut to 32 bytes; an empty name, a tick outside the song, a colour outside 0-7, a
missing marker and a 129th marker are refused. The loop must be inside the song and at least one step long; it is
refused, not clamped.

Markers never change playback. The loop does, so while warped audio records it is refused like a tempo edit. The
commit publishes the new loop to the engine.

The marker strip's add, rename, colour, delete and drag, the marker menu, the K and Delete keys, the loop strip's
drags and double-click, the Loop button and L / Shift+L run these commands with the same Undo labels ("Loop on" and
"Loop off" name the toggle). A refusal shows as a message. Sections and chords still set the loop through their own
edits.

## Song section and chord commands

`AddSongSection {start, end, name, colour}`, `EditSongSection {section, start, end, name, colour}`, `RemoveSongSection
{section}`, `AddSongChord {start, end, root, quality}`, `EditSongChord {chord, start, end, root, quality}` and
`RemoveSongChord {chord}` edit the Song's section and chord strips. They share the marker and loop reducer in
`SongMarkerCommands.h`. A section or chord is named by its id, like a marker, and an add carries its new id, so Preview and
execute agree; a script-read add gets a fresh one. A range runs from `start` to `end` in ticks (end exclusive). `root` is 0
(C) to 11 (B) and `quality` is a chord type from 0 to 28 (`ChordType`, `PianoRollChordStamp.h`). Both chord commands also
take, optionally, `inversion` (0-6), `voicing` (0 close, 1 open, 2 drop 2, 3 drop 3) and `bass` (0-11, a slash bass). An edit sets the whole section or chord, so an unchanged one
changes nothing and keeps Redo.

Refused: a range outside the song or shorter than one step, a range that overlaps another section (or chord), a section
with no name or a colour outside 0-7, a bad root or quality, an id that is not in the song (or, for an add, is already),
and a 65th section or 257th chord. Sections and chords do not change what plays, so they are not refused while recording.

The section and chord strips' Add, Edit (rename, recolour, resize, root and quality) and Delete menu items run these
commands with their old Undo names. Their Loop items run `SetSongLoop` named "Loop Song section" and "Loop Song chord".

`MoveSongSection {section, start}` (index 156, Undo name "Move section, clips and chords") moves a section so it
starts at `start`, together with every Song clip and chord that lies wholly inside it (MIDI, audio and rack patterns),
by the same number of ticks. Lanes, lengths, sources, groups and the space between the clips are kept. Tempo and time
signature changes, markers, automation, recorded takes and the loop stay where they are. It is an edit of the Song clip
reducer (`SongClipCommands.h`), so Preview and the live edit agree. An unchanged start changes nothing and keeps Redo.

Refused: a section that is not in the song, a destination outside the song or on another section, a clip or chord that
crosses either edge of the section, a clip inside it that is grouped with one outside it, a clip or chord outside the
section in the way where one of its clips or chords would land (the section's own clips and chords are not in the way,
so a short move may overlap where it was), a frozen track's clips, a busy project and recording. The Song section
menu's "Move section, clips and chords to playhead" runs it with the play position as it was when the menu opened.

`CopySongSection {section, start}` (index 169, Undo name "Copy section, clips and chords", T2-04) leaves the section
where it is and adds a new section with the same name and colour starting at `start`, holding a copy of every Song clip
and chord wholly inside the original, at the same distance. Copies keep their lanes, lengths, sources and groups (as
new groups of their own), and a copied placement or rack-pattern clip plays the same notes, as `CopySongClips` does.
Tempo and time signature changes, markers, automation, takes and the loop are not copied. It shares the move's
refusals, and also refuses a copy that would overlap the section it copies, a 65th section, or more chords than the
Song can hold. The section menu's "Copy section, clips and chords to playhead" runs it, enabled only where the copy
would clear the section.

`SwapSongSections {first, second}` (index 171, Undo name "Swap sections", T2-04) reorders the arrangement: with A the
earlier of the two sections and B the later, the stretch from A's start to B's end becomes B, then whatever lay between
them, then A. Each part's clips, chords and sections move with it, so the stretch keeps its length and nothing outside
it moves; the order the two are named in does not matter. Tempo and time signature changes, markers, automation, takes
and the loop stay where they are, as for a move. Refused: a section that is not in the song, the same section twice, a
clip or chord that crosses the edge of either section, a group that reaches outside the stretch or would be pulled
apart by it, a frozen track's clips, a busy project and recording. The section menu's "Swap with previous section" and
"Swap with next section" run it with the section's neighbour.

## Song length command

`SetSongLength {bars}` sets how many bars the song lasts. It shares the marker and loop reducer. A length outside 1 to
16384 bars, or shorter than the song's content (its clips, markers, sections, chords, tempo and time signature changes
and automation), is refused with the shortest length it could be. A shorter song pulls the loop in with it, and Undo
puts both back. With a frozen track the song also records the new length as the one its render was made for, as the
direct edit did. The length changes playback, so while warped audio records it is refused like the loop.

The Song toolbar's length control runs it with its old Undo name, "Change song length". Its buttons share one
coalescing key, so quick clicks are one Undo step. A typed length below the shortest makes the song as short as it can
be; asking for less when it already is says why not.

## Song clip commands

`MoveSongClips {clips, ticks, lanes}`, `TrimSongClipStart {clip, tick}`, `TrimSongClipEnd {clip, tick}`, `SlipSongClips
{clips, ticks}`, `DeleteSongClips {clips}`, `SetSongClipsMuted {clips, muted}`, `SetSongClipGain {clips, gain}`,
`SetSongClipFades {clips, fadeIn, fadeOut}`, `SetSongClipFadeIn {clip, ticks}`, `SetSongClipFadeOut {clip, ticks}`,
`SetSongClipFadeShape {clips, edge, curve}`, `RemoveSongClipFades {clips}`, `CrossfadeSongClips {left, right, ticks}`,
`GroupSongClips {clips}`, `UngroupSongClips {clips}`, `LoopSongClips {clips, looped}` and `ReverseSongClips {clips,
reversed}` edit the clips placed in the Song. They share a pure reducer in `SongClipCommands.h`, which runs the same
`Timeline` edit for Preview and execute.

`SplitSongClips {clips, tick}`, `DuplicateSongClips {clips}` and `CopySongClips {clips, ticks, lanes}` make clips: a
split cuts every listed clip that spans `tick`, a duplicate copies the clips to just after themselves, and a copy puts
them `ticks` later (earlier when negative) with rack patterns `lanes` lanes down. Copies get groups of their own. New
clips take the next Song ids. A command Preview draws Song ids from a local copy of the id stream (as it already did
for track and scene ids), and checks that only ask whether an edit would work hand theirs back, so execute makes the
same ids Preview showed.

A clip is named by its region id, which lasts while the project is open. In a script `clips` is a list of positive ids.
`GroupSongClips` carries its new group's id, so Preview and execute agree, and a script-read one gets a fresh one.
`edge` is `in`, `out` or `crossfade` and `curve` is 0 (linear) to 4 (S-curve).

Refused: an empty clip list, a clip that is not in the song, gain outside 0-64, a negative fade, an unknown fade shape, a
crossfade whose clips do not touch on one track, grouping fewer than two clips, a fade or audio edit on rack patterns only,
a split where no listed clip spans the tick, a copy that would start before the song,
an edit that would leave the Song invalid, and any clip on a frozen track. While warped audio records, an edit that would
change playback is refused like a tempo edit. A move or trim that clamps to where the clip already is changes nothing.

The Song view's clip drags (move, trim either edge, slip, fade handles), Delete and Cut, arrow-key nudges and lane moves,
Slip left/right, mute, group and ungroup, fades, fade shapes, crossfade, Remove fades, Normalize (one `SetSongClipGain` per clip,
as one step), source loop and reverse, Split, Duplicate and Ctrl-drag copies run these commands with their old Undo names.
Paste (which may bring back a cut placement clip) still edits the Song directly.

## Song warp marker commands

`SetSongClipWarp {clip, markers}`, `AddSongWarpMarker {clip, tick}`, `MoveSongWarpMarker {clip, marker, tick}` and
`RemoveSongWarpMarker {clip, marker}` edit an audio clip's warp markers. Each marker pins a source time in seconds to a
tick of the clip's content, counted like the clip's offset, so trims and splits keep it on the same audio. In a script
`markers` is a list of `{tick, seconds}` objects and `marker` is a marker's index, from 0.

`SetSongClipWarp` sets the whole list: an empty list turns warp off, and 2 to 256 markers that rise in both tick and
seconds turn it on. The first and last markers bound the warped audio. `AddSongWarpMarker` puts one between them at the
source time the clip plays there now, `MoveSongWarpMarker` moves an inner one between its neighbours and keeps its source
time, and `RemoveSongWarpMarker` removes an inner one. They share the Song clip reducer.

Refused: a clip that is not in the song, markers for a clip with no audio, a marker list out of order or of the wrong
size, adding, moving or removing on a clip without warp, a 257th marker, a marker that is not on the clip, moving or
removing the first or last marker, moving one past a neighbour, and a clip on a frozen track. They change playback, so
while warped audio records they are refused like the other clip edits. A warp change prepares the warped audio in the
background, as the direct edit did.

The Song view's audio clip menu (Enable warp, Add warp marker here, Remove warp marker, Detect transients as warp
markers and Disable warp) and the marker handle drag run these commands with their old Undo names: "Enable audio warp",
"Add warp marker", "Remove warp marker", "Detect warp transients", "Disable audio warp" and "Move warp marker". Enable
warp asks the controller for the two markers that fit the clip's source to it; transient detection finds the new
markers on a worker thread and runs `SetSongClipWarp` when it finishes.

## Automation lane commands

`SetAutomationRead {lane, enabled}`, `AddAutomationPoint {lane, tick, value, curve}`,
`MoveAutomationPoint {lane, from, tick, value, curve}` and `RemoveAutomationPoint {lane, tick}` edit the Song's
automation lanes. A lane is a track's volume, pan or send lane, named in a script by `track` and `parameter` (`volume`,
`pan`, `sendA` to `sendH`), or a plugin parameter's lane, named by the plugin's `instance` (a decimal string, as for rack
clips) and `parameterId`, or a rack macro's lane (RACK-01 part 2, format 41), named by `stage`, `rack` and `macro` as for
the rack macro commands. A point is named by its tick. A value is the parameter's own: linear gain 0 to 2 for volume,
-1 to 1 for pan, and 0 to 1 for a send, a plugin parameter or a macro. `curve` 0 is linear to the next point and 1 holds.

Adding a lane's first point makes the lane, and a point at a tick that already has one replaces it. A move takes the
point off its old tick and puts it at the new one, replacing a point already there. Removing a lane's last point leaves
the lane, empty. Read turns playback of a lane that exists on or off. They share a pure reducer in
`AutomationCommands.h`.

Refused: a track that does not exist, a send lane for a return that is not there, a plugin lane with no instance or
parameter id, a macro lane for a rack that does not exist or a macro outside 0 to 7, a lane named as both a macro's and
a plugin's, Read on a lane with no automation, a point outside the song, a value outside the parameter's range, a curve
other than 0 or 1, a move or removal of a point that is not there, a 4097th point on a lane, and a 1025th plugin or macro
lane.

A macro lane is saved with its rack's universal track identity, not the track's place, so it follows a track that moves;
a deleted track's lane is kept and moves nothing, and no other track takes it over. When the Song is published, each
macro lane is sent to the audio thread with the parameters its macro moves at that moment (a new mapping publishes the
Song again). Playing, the lane's value at the start of each block moves every mapped parameter across its target's
range, like a plugin lane and with no allocation; a parameter with a lane of its own as well follows the macro lane,
which is applied after. The macro's knob keeps its own value: the lane drives the parameters, not the knob.
Automation changes playback, so while warped audio records a change is refused like a loop change.

The Song view's automation editor runs them with its old Undo names: the Read button ("Toggle automation read"), a click
or drag ("Edit automation point": an add, or a move of the point under the mouse) and a right-click on a point ("Delete
automation point"). A drag shows a local preview and runs one command on release, so it is one Undo step.

## Placing clips in the Song

`PlaceSongClip {row, source, start, length}` puts a clip in the Song at tick `start`, over whatever it lands on (a clip
it covers is trimmed or removed, as a placement always has). `row` is a track and `source` one of its scenes, or `row`
is a rack lane row (from `timeline::rackRowBase`) and `source` a rack pattern. An empty Session cell can be placed. A
Session cell that holds a rack clip places that clip's rack pattern on the first rack lane, as the Session menu always
has. `length` may be left out (or 0): the clip's natural length, which is its loop for MIDI and rack patterns and its
running time at the song's tempo for audio, rounded up to a sixteenth. A placement past the end makes the song longer.
It is a Song clip edit, sharing `SongClipCommands.h`, so a Preview hands out the id the live edit gives the new clip
(`song_clip::placedClip` finds it).

Refused: a track, scene or rack pattern that is not there, a start outside the song, a length below 0 or above the
song's maximum, a clip that does not fit, and a clip on a frozen track. While warped audio records it is refused like
the other Song clip edits.

The Song view's double-click, drop and Place menu placements and the Session cell menu's "Place in Song" run it under their old
Undo names, "Place clip" and "Place pattern". `ProjectController::placeRegion` is the same reducer, for code that needs
no command.

## Pasting clips in the Song

`PasteSongClips {clips, at, lanes}` pastes copied Song clips at tick `at`, over whatever they land on, and moves the rack
patterns among them `lanes` lanes down (up when negative). `clips` is a `song_clip::Pasted`: the copied regions, with
rows and sources already resolved to this project's tracks, scenes and rack patterns and starts relative to the
earliest, and the notes and name of every placement clip they play, as they were when copied. A placement clip that
still holds what was copied is shared by the paste; one that was cut (and so dropped) or edited since comes back as a
clip of its own with the copied notes. That clip is added inside the paste, so one Undo takes away both the pasted
clips and the clip brought back for them; the old controller route added it outside the history. Copies of one cut
clip in a single paste share the one clip brought back. The pasted clips get new groups of their own.

The copied clips exist only as data, so like PasteRackSteps it has no script form: `parse` refuses it and `arguments`
writes only `at`, `lanes` and how many clips there are. It is a Song clip edit, sharing `SongClipCommands.h`.
`song_clip::pastedClips` names the clips a paste will paste, the same ids the live edit gives them. A clip the paste
lands in the middle of is cut in two, and its cut-off part has a new id too, so "every new id" is not the selection.

Refused: nothing to paste, an `at` outside the song, a placement clip that is neither in the project nor carried,
clips that do not fit (past the song's maximum length, or a rack pattern moved off the rack lanes) and a clip on a
frozen track. While warped audio records it is refused like the other Song clip edits.

The Song view's Ctrl+V and its Paste menu item run it under the old Undo name, "Paste", and select what was pasted.
Which tracks and scenes the clipboard means is still worked out by the view, by identity, before the command is made.

## Clip notes

`SetClipNotes {track, scene, notes}` sets the whole note sequence of a Session MIDI clip, and
`SetPlacementClipNotes {placement, notes}` that of a Song placement clip, named by its library clip id (every Song clip
playing it hears the new notes; the Session cell it came from keeps its own). They share `ClipNotesCommands.h`, so
Preview and execute agree. A cell's notes are its content, so cells linked to it hear them too, and a cell left with no
notes at the blank length is cleared, as the piano roll always has done. Notes already in the clip change nothing.
The live side queues an edited Session clip that is not playing to launch, so the edit is heard straight away.

The piano roll runs one per change, under a key for the gesture (`roll-notes-<n>`, counted up when the gesture ends),
so a gesture is one Undo step named "Edit notes"; multi-clip editing runs one SetClipNotes per clip in a single batch.
Finished Session MIDI takes also submit `SetClipNotes`, under "Record MIDI", after merging overdub or replacement
notes and releasing recording ownership. Empty takes restore playback without editing. If the command refuses,
the original notes resume and the recording outcome reports the reason; there is no direct history commit fallback.
Like SetRackChannelNotes neither has a script form: `arguments` writes the clip and the note count.

Refused: notes that are not valid, a cell that is not there, a cell playing a rack pattern (its notes are the
channel's), a clip on a frozen track, a placement clip no Song clip plays, and the cell a MIDI take is recording into.
A refused change is said, and the roll shows the clip's notes again when the gesture ends.
## Slicing a Channel Rack sample

`SliceRackChannel {channel, bounds}` adds a channel after `channel` for each slice between consecutive `bounds` (the
file's frames, ascending; 2 to 16 slices). Each plays that part of the file the channel plays, sharing its decoded
audio, with the channel's mix settings and no steps or notes; the channel stays. Slicing a slice stays inside its range.
Refused: a channel that does not play an audio file, too few or too many slices, edges that do not rise, no room in the
rack, and, against the loaded audio, a file that is not decoded here or slices past its end. The Channel Rack channel
menu's "Slice sample" runs it with equal slices, under the Undo name "Slice channel".

`SetRackChannelKeySlices {channel, bounds, firstKey}` keeps the slices on the channel instead: the slice between each
pair of `bounds` goes on its own key, the first on `firstKey` (60 is the key a plain step plays) and each next one a
key higher, each at its own pitch. Other keys are silent. Empty `bounds` plays the sample on every key again. Refused
as above, except that it needs no room in the rack, and when the keys would pass note 127. The channel menu's "Slices
on keys" runs it, under the Undo name "Slices on keys".

`LoadRackMultisample {channel, paths, name, clips}` puts 2 to 16 decoded files on one channel's keys, `clips[k]` being
the audio of `paths[k]` (T2-01, format 39). When every file's name says a note (C4 is note 60) each file plays at its own
pitch on that note, the keys between two notes split halfway and the outer files reaching to notes 0 and 127; otherwise
each file gets one key from C4 up, in natural name order. The lowest file becomes the channel's sample; the other zones
name their own files. It carries decoded audio, so it has no script form, and the batch counts every file against the
audio limit. Refused: a clip missing or not valid for any path, streamed audio, a path that is not a full one, too long
or given twice, fewer than 2 or more than 16 files, two files on one note, and a blank name. The channel menu's
"Sound > Multisample from files..." decodes the chosen files on a worker and runs it, under the Undo name
"Load multisample".

`SetRackChannelGranular {channel, on, position, grainMs, density, spray}` (index 173, Undo name "Change granular",
T2-01) sets a sample channel's granular playback: while a note is held, grains of `grainMs` (10 to 500) are read
`density` times a second (1 to 100) from around `position` (0 to 1 of the sample), each up to half of `spray` (0 to 1
of the sample) either side at random. Refused: a channel that is not there, a value out of range, and turning it on for
an instrument channel. Saved in format 42.

`SetRackChannelLayers {channel, members}` (index 174, Undo name "Change layer", T2-02) makes a Channel Rack channel a
layer: its steps, notes and previews play the channels on the `members` rows (up to eight) together instead of a sound
of its own. An empty list makes it an ordinary channel again. Members are kept by lane, so they follow moves. Refused: a
member that is not there, the channel itself, a member that is a layer, and a channel that is already in a layer.
Saved in format 43, as rows.

`SetRackChannelKeyZone {channel, zone, low, high, root}` gives key zone `zone` (from 0) of a channel with key zones
new lowest and highest keys and a new root, keeping its file or slice (T2-01 zone editor). Optional `start` and `end`
(given together, T2-01) set the source frames the zone plays, end exclusive, with `0` and `0` for the whole file; left
out, the zone keeps its frames. A negative frame or an end not after the start is refused. The document does not hold
the files' lengths, so the key zone editor refuses an end past its file before it sends the command. Zones stay in order, so the
zone's keys may not reach the zone below's highest key or the zone above's lowest. Refused: a channel without key zones,
a zone that does not exist, keys or a root outside notes 0 to 127, a low key above the high key, and an overlap, which
names the other zone and both key ranges. `RemoveRackChannelKeyZone {channel, zone}` takes a zone away; with none left
the channel plays its sample on every key. Refused for a channel without zones or a zone that does not exist. The
channel menu's "Edit key zones..." panel runs them, under the Undo names "Edit key zone" and "Remove key zone".

## Song take commands

`CompSongTake {take, start, end}` plays ticks `start` to `end` of a recorded take on its track, over what is there, as a
new Song clip with short edge fades; the take is kept. `ForgetSongTake {take}` removes a take from the take list; the
comp and the audio file stay. Both name the take by its id and share the Song clip reducer, so Preview and execute agree
on the comp's new clip id.

Refused: a take that is not in the song, a range that is empty or outside the take, a take whose audio is no longer in
the project, a reversed or looped take, and a take on a frozen track. The take list belongs to the recorder while it
records, so both wait for recording to stop.

The takes panel's Use whole take, Use loop range and Forget take buttons, the take lane comp drag and the take menu's
play, loop-range and forget items run these commands with their old Undo names ("Comp recording take" and "Forget
recording take"). A refusal is said in the Song view's message line or the panel's hint.

## Project setting commands

`SetLivePreset {preset}` chooses the factory synth sound played live and by the step synth (presets are numbered from
0); the Devices page's "Use preset" runs it, under the Undo name "Change live sound". `SetLaunchQuantization {steps}`
sets when queued Session clips and scenes launch: 4 for the next beat, 16 for the next bar; the Session header's
Beat/Bar box runs it, under "Change launch timing". Both refuse a value outside those, and the same value again is no
edit.

## 16-step sequencer commands

`SetStepOn {step, on}`, `SetStepPitch {step, pitch}` and `SetStepVelocity {step, velocity}` edit the project's
one-bar step loop for the live synth (Piano Roll > Steps > Step loop). `step` counts from 0 to 15, `pitch` is a MIDI note from 0 to 127 and `velocity` is
from 1 to 127; anything else is refused. The pads run `SetStepOn` under the Undo names "Turn on step" and "Turn off
step", and the selected step's Pitch and Velocity sliders run the other two: a drag is one Undo step, and rapid
keyboard, wheel or typed changes to one step merge.

## Track sound command

`SetTrackSound {track, preset, drumKit}` chooses a track's built-in sound: a factory synth preset (numbered from 0), or
the drum kit when `drumKit` is true, which leaves the preset as it is. The Mixer strip's instrument box runs it, under
the Undo name "Change track sound". A frozen track, a track that is not there and a preset outside the list are
refused.

## Song sample import command

`ImportSongAudio` places a decoded sample on the Song at a tick, under the Undo name "Import sample to Song". Its audio
goes into a Session cell of the track that holds no clip and that the Song does not use, in a new scene when the track
has none, and that cell is selected. The sample browser's "to Song" import and a sample dropped on the Song both decode
the file off the message thread and then run it; a drop also refuses a sample that would cover Song clips. It takes
decoded audio, so it has no script form. The same reducer (`SongAudioImport.h`) serves Preview and the controller.

## Track recording setup commands

`SetTrackArmed {track, armed}`, `SetTrackInput {track, input, stereo}` and `SetTrackMonitor {track, mode}` change a
track's recording setup. `input` is the first device input, counted from 0, and a stereo input also takes the next
one; `mode` is 0 (automatic: while armed), 1 (always) or 2 (off). The Song track header's arm button runs
`SetTrackArmed` under the Undo name "Arm" or "Disarm" with the track's name, and its recording menu runs the other two
under "Change track input" and "Change input monitoring". A frozen track, a track that is not there, an input past the
last one and an unknown mode are refused, and the header says why. The engine hears each change at once.

## New Song clip and unique placement commands

`NewSongClip {row, start}` puts a new, empty MIDI clip on a track's lane at a tick. It plays a Session cell of that
track that is empty and that the Song does not use (the selected scene first), in a new scene when the track has
none, and that cell is selected. A double-click on an empty lane runs it under the Undo name "New clip". A pattern
lane, a frozen track and a full Session are refused.

`MakeSongClipUnique {clip}` gives one Song clip its own copy of what it plays: a pattern placement gets a new rack
pattern, a MIDI placement gets a placement clip, and an audio placement gets a free cell of its track (in a new scene
when there is none). The Song clip menu's "Make this placement unique" runs it under "Make placement unique". A clip
that already plays content of its own, a frozen track, recording, and a full Channel Rack or Session are refused. Both
commands share their reducers (`SongPlacementEdit.h`) between Preview and the controller.

## Drum pad commands

A track's eight drum pads are edited by four commands, which share one reducer (`DrumPadEdit.h`) between Preview and
the controller. Pads are numbered 0 to 7. A slice is in frames of the pad's source file, end exclusive.

- `ClearDrumPad {track, pad}` empties a pad ("Clear drum pad").
- `SetDrumPadSlice {track, pad, start, end}` makes the pad play a range of its sample; `{0, 0}`, or the sample's whole
  length, is the whole sample ("Edit drum slice"; the Drums page names a return to the whole sample "Restore whole
  drum sample").
- `LoadDrumSample {track, pad, path, clip}` puts decoded audio on a pad and switches the track to its drum kit ("Load
  drum sample"). It takes decoded audio, so it has no script form.
- `SliceDrumPad {track, pad, bounds}` cuts the pad's sample at 3 to 9 ascending frame bounds and gives the 2 to 8
  slices to the pads from 0 on; the other pads are cleared ("Slice sample to pads"). The Drums page's "Slice sample to
  8 pads" and "Auto slice" both end here, with eight equal bounds and the detected attacks.

- `SliceClipToDrumPads {track, scene}` cuts a Session clip's audio into eight equal parts, one to each pad of its
  track ("Slice sample to 8 pads"). The kit is replaced and the clip is kept. The Session clip menu's "Slice audio to
  8 drum pads" runs it. A cell with no decoded audio, or fewer than eight frames, is refused.

A frozen track, an empty pad, a sample that plays from disk and bounds outside the sample are refused, and slicing is
refused during a take. The Drums page still decodes files and finds attacks off the message thread in
`ProjectController`; `command::routeDrumPadEdits` sends the edit each one ends in through the command engine.

## Project key and recording settings commands

`SetProjectScale {root, type}` defines the project's key: `root` is a pitch class (0 = C to 11 = B) and `type` is a
scale (0 major, 1 natural minor, 2 harmonic minor, 3 melodic minor, 4 Dorian, 5 Mixolydian, 6 major pentatonic,
7 minor pentatonic, 8 blues, 9 chromatic). The piano roll's project-scale menu runs it under the Undo name "Set
project key and scale". A value out of range, and a change during a take, are refused. It rewrites no notes.

`SetProjectTuning {name, cents}` (MIDI-09) sets the tuning the built-in synths play: `cents` lists the scale's
degrees above middle C (which keeps its standard pitch), rising, the last being the period; each key moves one degree.
An empty list is the standard 12-tone equal tuning (its name is dropped), and a tuning with no name is called
"Custom tuning". The top bar's recording options menu (Tuning) runs it under "Set tuning" for the built-in tunings and
Scala `.scl` files. More than 128 degrees, degrees that do not rise, a period past eight octaves, a name over 200
characters and a change during a take are refused. Channel Rack samples move by the tuning's interval from their root
key (so a sample's root key sounds as recorded); drum pads, audio clips and plugin instruments are not retuned.

`SetRecordSettings {metronome, metronomeVolume, countInBars, latencyOffsetMs, replace, audioLatencyOffsetMs, punch}`
replaces the recording options as a whole. The top bar's metronome button, the Transport menu's Metronome item and the
recording options menu run it under "Change recording settings"; changes made one after another share one Undo step.
A metronome volume outside 0 to 1, a count-in over 2 bars and a latency offset beyond 100 ms are refused.

## Master volume command

`SetMasterVolume {gain}` accepts a finite linear gain from 0 through 4 (1 is unity),
matching the existing master fader. Invalid values refuse before document or engine
writes; Preview touches only its document copy. Execute/Batch own one Undo/Redo
step, and unchanged values preserve redo. Master mixing remains available during
recording, like track mixing; busy projects refuse. No project format or DSP change.

The Mixer master fader, text entry, wheel and unity reset use this command.
Each drag receives a unique continuous history key, so a pause during a drag does
not split Undo. Non-drag edits use a timed master-volume key. Host notification is
refresh-only (`onMasterCommandExecuted`), replacing the legacy readback/commit.
A drag captures project scope and refuses every queued update after project
replacement until release; the next fresh gesture can edit the new project.
Refused changes refresh the visible fader from the engine. Metering and existing
master gain smoothing remain unchanged. Legacy engine readback for saving and
autosave remains, but the master UI no longer depends on it for history.

CommandEngineTests and SessionViewTests cover Preview/live values, bounds/nonfinite
arguments, strict parsing, atomic mixed-batch refusal, no-op/redo behavior, busy
refusal, real master-fader long/separate/no-op drags, timed edits and stale-project
gestures. ProjectControllerTests retains master gain persistence/render coverage.

## Rack macro commands

Every plugin rack (a track, bus, return or the master) has eight macros (RACK-01, format 40). A macro has a name (empty
shows "Macro N"), a value from 0 to 1, and up to 16 targets. Each target is a device in the same rack, named by its
identity, and one of its parameters, named by its persistent ID, with a range `from` to `to` inside the parameter's own
0 to 1 range; `from` above `to` runs it backwards. One parameter follows one macro at most.

- `SetRackMacro {stage, rack, macro, value}` moves the macro; the UI's drag is one Undo step ("Move macro").
- `RenameRackMacro {stage, rack, macro, name}` names it, trimmed; an empty name gives it its number again.
- `MapRackMacro {stage, rack, macro, instance, parameter, from, to}` adds the parameter, or changes its range when the
  macro already moves it. `instance` is the device identity as 16 hex digits in script form.
- `UnmapRackMacro {stage, rack, macro, instance, parameter}` lets it go.

Refused: a rack that does not exist, a macro outside 0 to 7, a value outside 0 to 1, a frozen track, a device not in the
rack, a parameter another macro moves, a target with no parameter ID or a range outside 0 to 1, a 17th target, a name
over 32 characters, and unmapping a parameter the macro does not move. Removing or replacing a device drops its targets
from every macro. The commands change only the document; the app then sets the mapped parameters of the loaded plugins
(`PluginHost::applyMacros`), and sets them again whenever the plugins are loaded from their saved state.

FX rack presets (`RackPreset.h`, T2-02) add no command. Loading one is a batch ("Load FX rack preset"): `RemoveDevice`
for each of the rack's effects, `UnmapRackMacro` for each macro target left on its instrument, `InsertDevice` for each
of the preset's effects, then `RenameRackMacro`, `MapRackMacro` and `SetRackMacro` for all eight macros, so Preview,
Undo and the refusals are those commands'.

## Application plugin preset commands

`SetPluginPreset` installs prepared VST3 state through a pure document reducer.
The preset browser captures project, rack-owner and plugin-instance identities;
track and FX moves are resolved by identity, while replacement/deletion, frozen
tracks, busy state and recording refuse the edit. Preview performs no plugin
calls. The prepared payload is not reconstructed from JSON. No format change.

The application captures the current sound with the callback detached, then
prepares the chosen program or `.vstpreset` on an isolated instance while live
playback can continue. A failed preparation clears its output, quarantines a
faulted trial instance and leaves the live instance/document/history unchanged.
Only successful preparation captures dirty plugin state into the existing
snapshot lifecycle, then installs the new state as `Load plugin preset` and
rebuilds the host. One Undo restores the captured previous sound; Redo uses
saved state and does not reopen the preset file. Plugin-owned editor controls
and save-time capture remain lifecycle actions.

CommandEngineTests covers pure Preview, exact state Undo/Redo, mixer batching,
no-op and redo preservation, stale/frozen/busy/count-in/invalid payload refusals,
owner/FX moves, replaced returns, instrument and master/bus/return targets and
dirty-state capture. PluginRuntimeTests covers program preparation and partial
program mutation failure. PluginEndToEndTests uses the real test VST3 for file
preparation, restored output, invalid files and isolated preparation crashes.
Physical Windows interaction, listening and commercial plugin compatibility
remain separate acceptance checks.

## Finished Song audio takes

`RecordAudioTakes` installs worker-decoded Song recordings through the Command Engine.
The prepared payload captures the project scope and track identities when recording
starts. Completion resolves those identities, refuses missing/frozen tracks and
invalid placements, and validates every take before retaining audio or editing.
Preview uses the same atomic document reducer as execution. Shared decoded audio
is counted once per payload. Scene creation retains the existing structural host
capture boundary. The project format is unchanged.

Multitrack recordings and loop passes commit under `Record take`, with one Undo/Redo
step. The recording adapter has no direct-commit fallback. An absent route refuses
capture before files are created; a refused completion reports the reason and keeps
its WAV files for recovery. Prepared audio cannot be reconstructed from JSON.

`CommandEngineTests` covers Preview/live agreement with mixer batching, shared audio
retention, Undo/Redo, atomic late/busy/count-in/invalid/stale-target refusals, track
identity resolution and loop-pass capacity. `SongRecordingTests` exercises the real
recording completion adapter, missing-route refusal and retained WAV recovery, in
addition to its existing multitrack, punch, latency and loop recording checks.
Physical Windows input devices and listening remain manual acceptance checks.

## Retired generic Channel Rack edit route

The public `ProjectController::editRack` callback/commit API and its private
plugin-instance repair helpers are removed. It had no production callers.
Rack, controller, view, media and capacity fixtures now submit the same named
commands as the application, using batches where an edit spans several fields.
The migrated tests retain grouped history, no-op/refusal behavior, playback and
immutable publication, independent pattern bindings and sample lifetime checks.

Offline file references are explicit test document snapshots, rather than user edits or a replacement generic mutation helper.
Busy and late-invalid rack batches are checked for unchanged content, redo,
dirty state, history/host notifications and no engine publication. No project
format, CMake or audio callback change. Generic `editTimeline` retirement and
cross-family host failure acceptance were completed separately (see below).

Timeline fixture migration is complete, and the generic `ProjectController::editTimeline` route is removed: no production or test code can replace the Song timeline outside a named command. The last fixtures now submit `PlaceSongClip` (with an explicit length for bar placements), `AddAutomationPoint` (track, send and plugin lanes), `AddSongChord`/`EditSongChord`, `AddSongSection`/`EditSongSection`, `SetMeterChange`, `AddSongMarker`, `SetSongLoop`, `SetSongClipsMuted` and `RecordAudioTakes` (recorded passes, with their audio in the row's first free cell as a real recording's is). Checks that only exercised the generic route's own validation of hand-built timelines (a region naming a missing clip, an unknown or discarded rack identity, a stale rack source cache) are retired with it; those timelines cannot be produced through a command, and document-level rack ownership checks remain. The frozen-cache check now asks `DeleteSongClips` to remove the frozen track's clips and confirms the refusal.
