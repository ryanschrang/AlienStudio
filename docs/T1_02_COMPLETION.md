# T1-02 completion audit

CMD-01 is **not complete**. The 2026-11-28 audited catalog exposes 167 commands (`command::detail::names`), including:
five structural track commands, four Session track mix commands, three Session
MIDI creation plus all-type duplication/independence, one Session clip delete
command (claim #186), two clipboard paste commands (claim #189),
one Session MoveClip command (claim #192),
five Session scene commands (claim #181), and CreateRackPattern/AssignRackClip
(claim #198), RemoveClipAudio (claim #203), SetMasterVolume (claim #208),
ImportClipAudio, five send and return commands (claim #223), and ten return strip
and bus commands (claim #226), SetTrackOutput and SetSidechain (claim #234), four device commands (claim #242), eight tempo and time signature commands (claim #250), twelve rack channel commands, thirteen rack step, pattern and swing commands, five rack sound and paste commands, three rack notes, groove and sample commands, six Song marker and loop commands, twenty Song clip edit commands, six Song section and chord commands, SetSongLength, CompSongTake and ForgetSongTake, four Song warp marker commands, four automation lane commands, PlaceSongClip, PasteSongClips, and SetClipNotes and SetPlacementClipNotes.

## Code audit, 2026-11-28

**Closed since this audit; see [TIER1_CODE_AUDIT.md](TIER1_CODE_AUDIT.md). The text below is the 2026-11-28 state.**
The current source has 171 named commands (including the later key-zone, section-copy and prepared preset additions). The older family table and implementation
sequence below are historical delivery notes, not a list of still-missing features.
Named automation lane/point edits, dedicated mixer parameter commands, rack instrument
commands, multisample loading and rack macro commands already exist.

The audit traced every `ProjectController.cpp` history commit and searched production
callers of the old generic edit routes. It found:

| Route | Production use / evidence | Code action |
| --- | --- | --- |
| `CommandEngine::batch` | Owns normal named edits and the prepared relink transaction | Retain; cross-family tests already cover atomic late refusal and Undo/Redo |
| `setPluginRacks` -> `commit("Change plugins")` | `MainComponent::snapshotPlugins` captures plugin-owned runtime changes for saving/history | Retain the capture lifecycle; do not confuse it with a command for an application-owned preset action |
| `addRecordedTakes` -> `commit` | `finishSongTake` installs finished audio takes directly, including loop passes; unlike finished MIDI takes, this has no named command/Preview adapter | **Done:** `RecordAudioTakes` is the prepared command; `addRecordedTakes` is removed |
| `editRack` -> `commit` | No production callers; 74 test call sites, including the new busy regression | Retire the public generic mutation/commit path after migrating fixtures to named commands; busy refusal fixed in this PR |
| `editTimeline` -> `commit` | No production callers; 56 test call sites | **Retired:** every fixture uses named commands, and the public generic timeline route is removed |
| `setClipPattern` | One production call initializes the startup baseline; 95 test call sites. Normal editor edits use `SetClipNotes` | **Retired:** every fixture writes notes through `SetClipNotes` (batched where a fixture filled many cells); the setter is replaced by `initializeStartupClip`, a startup-only baseline step that refuses a cell holding anything and records no history |
| `MainComponent::showPluginPresets` | Program/file selection calls `PluginHost::loadPreset`, then `runtimePluginEdited`; the source explicitly says it is not an Undo step | **Implementation gap:** route the application-owned preset action through an identity-safe undoable boundary; validate refusal before host effects and preserve plugin state on failure |

Counts describe this audited source tree and count invocation lines, not functions.
The helper declaration/definition and pure model reducers are excluded. A fixture-only
route is not evidence that the application UI bypasses commands, but its retirement
remains the explicit final route-cleanup work promised by this audit.

### Acceptance work tied to the remaining code

1. Finished audio takes: shared Preview/Execute planning, retained-audio budget,
   scene/clip capacity, recording target identities, linked/library content, loop-pass
   selection, one-step Undo/Redo, atomic refusal and kept-file reporting.
2. Application preset loading: source project/rack/instance identity, program and
   preset-file failure, captured state, one-step Undo/Redo and refusal before live work.
   Plugin-owned native editor controls remain runtime capture, not an invented script API.
3. Final route cleanup: use existing named commands in valid edit fixtures and retain
   no-op/redo, capacity, busy and frozen/recording safeguards. Named automation edits
   and dedicated mixer parameters must not be reimplemented as missing features.
4. Cross-family runtime acceptance: combine a device edit with a mixer or clip edit,
   cover a runtime load failure as status after an accepted document edit, and verify
   late document refusal does not capture/rebuild plugins or destroy redo. Existing
   standalone fault/host tests do not by themselves establish that transaction contract.
   **Delivered (code and tests):** `CommandEngine::batchWithPlugins` is the batch form of
   `executeWithPlugins`. The whole batch is predicted first; live plugin state is captured once,
   only for a batch that will be accepted and changes something, and the racks are rebuilt once,
   only after it did. The mastering chain and FX rack presets now use it instead of their own copies.
   `CrossFamilyPluginTests.h` (in CommandEngineTests) combines a device insert with track volume,
   output routing, a Session clip and a macro mapping in one Undo step; checks that a late refusal,
   and a device refused first, capture and rebuild nothing and keep the document, history, Redo and
   live routing; that a no-op batch touches no plugins; that busy and count-in refuse before
   capturing; and that a plugin load failure during the rebuild is status while the accepted edit
   stays and one Undo removes it. The load failure is the host's callback in the test, not a real
   VST3 failing; PluginRuntimeTests and the fault guard cover real host failures on their own.

The audit found a concrete interim safety defect: `editRack` invoked its callback and
could mutate/history-commit while the project was busy. The new `RackProjectTests`
regression failed before the guard (1.42 seconds). The guard now precedes the callback;
the regression checks document, redo, dirty state and history/host notifications, then
checks named-command recovery after busy clears. It does not remove the retirement item.

Listening, commercial-plugin, audio-interface and physical display checks are a
separate owner-run acceptance track. They do not block the code items above, and
passing this audit does not imply those checks ran. Tier 2 is not unlocked by merely
changing a roadmap status while these confirmed Tier 1 code paths remain.

## Historical family delivery notes

The existing roadmap examples are a target catalog, not proof that every
operation already has a command. Completion requires both a validated command
and adoption by the corresponding project-editing UI. Transport, selection,
audition, and saving a file are separate lifecycle actions, not snapshot edits.

| Family | Delivered | Required before current Tier 1 coverage is complete |
| --- | --- | --- |
| Command contract | Typed arguments, stable names, Execute, Preview, Batch, Undo/Redo, grouping, no-op/redo preservation | Cross-family acceptance with dirty plugin state, asynchronous work and runtime failure; document refusal must precede every live side effect |
| Track structure | Create/delete/move/rename/colour; Session track menus; SetTrackArmed/SetTrackInput/SetTrackMonitor with the Song track header's arm button and recording menu; UnfreezeTrack with the Song track menu's Unfreeze (the controller's direct `unfreezeTrack` is removed) | Audit other entry points for direct mutations and duplicate commits |
| Session scenes | Create/duplicate/move/rename/delete and Session add/menu/name UI | Native interaction/acceptance; live execution and Preview share scene_edit::apply (claim #475) |
| Session clips | Empty MIDI creation, all-type independent duplication (claim #196), MIDI make-independent; all-type Session cell delete/clear; PasteClip/PasteLinkedClip and all-type MakeClipUnique; identity-preserving MoveClip and destination menu; CreateRackPattern/AssignRackClip and existing UI adoption (claim #198); RemoveClipAudio and Remove audio button (claim #203); ImportClipAudio with the Import audio button, browser and Explorer drops on Session cells, finished takes and tempo renders (import plan/result boundary, claim #205); AddRackChannel, AddRackSynthChannel, RemoveRackChannel, MoveRackChannel, DuplicateRackChannel, RenameRackChannel and SetRackChannelVolume/Pan/Mute/Solo/Output/Choke with the Channel Rack menus, buttons and knobs; SetRackStep, SetRackStepValue, FillRackSteps, RotateRackSteps, ReverseRackSteps, RepeatRackSteps, ClearRackSteps, SetRackPatternLength, SetRackSwing, CloneRackPattern, ClearRackPattern, RenameRackPattern and DeleteRackPattern with the step grid, value graph, length and swing controls and menus; SetRackChannelSound, SilenceRackChannel, SetRackChannelSynth, SetRackChannelPlugin and PasteRackSteps with the channel menu | Native interaction/acceptance; the old rack controller methods go in the final route cleanup |
| Mixer parameters/routing | Session/Mixer track volume/pan/mute/solo; SetMasterVolume and master-fader gestures; SetTrackSend/SetTrackSendMode with the Mixer send knobs and switches; CreateReturn/RenameReturn/DeleteReturn with the Add return button and return menu (claim #223); SetReturnVolume/SetReturnPan/SetReturnMute and SetBusVolume/SetBusPan/SetBusMute/SetBusSolo with the Mixer strips; CreateBus/RenameBus/DeleteBus with the Add bus button and bus menu (claim #226); SetTrackOutput with the Mixer output menu (a track's bus is also its group) and SetSidechain with the Plugins sidechain menu (claim #234) | Audit other entry points for direct mutations; native acceptance |
| Devices | InsertDevice/RemoveDevice/MoveDevice/SetDeviceBypass with the Plugins Add, Remove, Move and Bypass buttons and a shared capture, execute and rebuild flow (claim #242) | Runtime load failure stays a status message, not a refusal; rack-channel instrument commands; native acceptance |
| Automation/parameters | Named automation lane/point edits, saved send/plugin lanes and playback; dedicated mixer parameter targets | Named lane/point edits are delivered. Remaining application-owned preset/state boundary and cross-family runtime acceptance are tracked in the current code audit above |
| Tempo/meter | SetTempo with the transport control (a drag is an audition until its release); SetTempoChange, MoveTempoChange, RemoveTempoChange and ClearTempoChanges, SetMeterChange, RemoveMeterChange and ClearMeterChanges with the Song ruler editors; the unfreeze is predicted by Preview and shares the Undo step (claim #250) | Native acceptance. The direct `setBpm`, `setTempoChange`, `moveTempoChange`, `removeTempoChange`, `clearTempoChanges` and `editTempoMap` controller routes are removed; tests use the commands |
| Song/MIDI/rack edits | AddSongMarker, MoveSongMarker, RenameSongMarker, ColourSongMarker, RemoveSongMarker and SetSongLoop with the Song marker strip, menus and keys, the loop strip, Loop button and L / Shift+L; MoveSongClips, TrimSongClipStart/End, SlipSongClips, DeleteSongClips, SetSongClipsMuted, SetSongClipGain, SetSongClipFades, SetSongClipFadeIn/Out, SetSongClipFadeShape, RemoveSongClipFades, CrossfadeSongClips, GroupSongClips, UngroupSongClips, LoopSongClips, ReverseSongClips, SplitSongClips, DuplicateSongClips and CopySongClips with the Song clip drags (move, copy, trim, slip, fade handles), Delete/Cut, nudge and lane keys, mute, group, fade, crossfade, normalize, loop-source, reverse, Split and Duplicate actions; AddSongSection, EditSongSection, RemoveSongSection, AddSongChord, EditSongChord and RemoveSongChord with the section and chord strip menus; SetSongLength with the Song length control; CompSongTake and ForgetSongTake with the takes panel, take lanes, comp drag and take menu; SetSongClipWarp, AddSongWarpMarker, MoveSongWarpMarker and RemoveSongWarpMarker with the audio clip warp menu, transient detection and the marker handle drag; SetAutomationRead, AddAutomationPoint, MoveAutomationPoint and RemoveAutomationPoint with the automation editor's Read button, point clicks and drags, and right-click delete; PlaceSongClip with the Song double-click and drop placements and the Session "Place in Song" menu item; NewSongClip with a double-click on an empty lane and MakeSongClipUnique with the Song clip menu's "Make this placement unique"; SetProjectScale with the piano roll's project-scale menu and SetRecordSettings with the top bar's metronome button, the Metronome menu item and the recording options; ClearDrumPad, SetDrumPadSlice, LoadDrumSample and SliceDrumPad with the Drums page's clear, slice range, load, "Slice sample to 8 pads" and Auto slice; SliceClipToDrumPads with the Session clip menu's "Slice audio to 8 drum pads"; PasteSongClips with Ctrl+V and the Song Paste menu item, bringing back a cut placement clip inside its own Undo step; SetClipNotes and SetPlacementClipNotes with the piano roll's note edits to Session MIDI clips (one or several at once) and Song placement clips, one Undo step per gesture | Native interaction/acceptance |

## Suggested implementation sequence

1. Finish remaining Session clip operations and their UI entry points.
2. Add mixer parameter and routing families using pure document reducers and
   validated, noncommitting controller adapters.
3. Add device/parameter/automation plans with explicit runtime failure behavior.
4. Add tempo/meter and remaining Song/MIDI/rack editor adapters.
5. Run cross-family Batch/Preview/Undo/Redo acceptance and remove obsolete direct
   edit/commit routes. Record native Windows acceptance separately from CI.

Each family is a reviewable increment on its own branch, with one active T1-02
claim/PR at a time under ROADMAP.md. Do not mark CMD-01 implemented when only a
command struct/parser exists or while its UI still bypasses the command layer.

`SetChord` and new arrangement-section features depend on T2-04 product/model
work. They are future command consumers, not authorization to build those
features inside a Tier 1 command migration. Existing Song marker/region edits
still belong in the current coverage audit.

## Cross-family transaction acceptance

`CommandEngineTests` covers a single transaction that creates a Session MIDI
clip, adds notes, routes the track to a newly created bus and places the clip
in Song. It checks Preview/Batch agreement, one-step Undo/Redo, and preservation
of document content, live track routing and redo history on a late refusal.

## Identity safety

Preview uses a scoped, local runtime-object identity stream and initializes its
result from a document copy. It does not consume process-global track/scene or
project-scope identities. Immediate execution predicts the same runtime IDs;
an intervening real edit requires a fresh Preview. Persistent clip and track
registries continue to allocate in the copied document. No project format changes.

## Scene acceptance evidence

CommandEngineTests covers sequential scene batches, Preview/live agreement,
runtime identity isolation, rack duplication, invalid-later-command refusal,
recording/count-in and busy guards, no-op/redo preservation, strict argument
roundtrips, frozen/last-scene protection and scene limits. SessionViewTests
drives menu actions, one-step Undo, refresh-only host notifications, stale menu
refusal and deferred rename identity. Exact build/test results belong in the PR.

## Session delete acceptance

`DeleteClip {track, scene}` removes one Session cell with shared pure document
validation and reduction. The Clear clip button executes it, then asks the host
to reload the editor without publishing a piano-roll edit or another commit.
MIDI/audio/rack assignments and explicitly allocated empty clips are supported;
an absent cell is a no-op that preserves redo. Linked cells and shared rack
patterns retain their content. Existing cell-based Song placements fall silent;
independent placement clips and rack-pattern placements retain their sources.
Frozen tracks, busy state and recording/count-in refuse before live edits.
CommandEngineTests and SessionViewTests cover the command and actual Clear button;
exact build/test results belong in the PR. Native listening remains separate.

## Prepared Session audio import boundary

The Session file importer now captures project scope, track/scene identity, cell
identity and immutable content/media before worker decoding. Completion resolves
that same destination after reorder and refuses changed content, deleted targets,
project replacement, frozen linked content, rack assignments, busy state and
recording/count-in before media retention, engine publication or history edits.
Selection changes do not redirect the result. The prepared reducer builds a pure
candidate for command Preview.

`ImportClipAudio` is the named command over that boundary. The Import audio button,
browser and Explorer drops on Session cells, finished takes and tempo renders all
run it, so each is one Import audio undo step with the same refusals. A drop only
fills an empty cell, including when something arrived there during decoding. Sample
imports placed on the Song timeline run their own command, `ImportSongAudio`, through
`command::importSampleToSong`.

## Direct route cleanup

Song placement independence now uses only `MakeSongClipUnique`; the obsolete
`makePlacementUnique` controller commit wrapper is removed. Controller, note-edit,
Song-paste and timeline fixtures use the same command as the Song menu.
CommandEngineTests covers MIDI/rack independence and a mixer edit in one batch:
pure Preview, original source preservation, Song/rack publication, one-step
Undo/Redo and no-op/late/busy/count-in refusal preserving ownership and redo
(claim #397). Other direct routes and native acceptance remain pending.

Session clipboard edits now use only `PasteClip`, `PasteLinkedClip` and
`MakeClipUnique`; the direct `pasteCell` and `makeCellUnique` commit wrappers
are removed. Clipboard capture stays a separate lifecycle action. Controller,
command and audio-lifetime fixtures use the named commands with their original
no-op expectations. CommandEngineTests covers paste/link/independence with a
mixer edit in one transaction: Preview agreement, addressed live publication,
clipboard preservation, one-step Undo/Redo and no-op/late/busy/count-in refusal
(claim #385). Other direct routes and native acceptance remain pending.

Rack Session-cell assignments now use only `AssignRackClip`. The obsolete
`assignRackClip` commit wrapper and unused `copyRackToCell` mutation route are
removed. Controller, rack-project, Session/Song and command fixtures use the same
named assignment command as the UI. CommandEngineTests covers shared assignments
and a mixer edit in one transaction: pure Preview, source preservation, live
publication, one-step Undo/Redo, no-op redo preservation and late/busy/count-in
refusal before launch-queue or mixer side effects (claim #381). Other direct
routes and native acceptance remain pending.

Project key/scale and recording options now use only `SetProjectScale` and
`SetRecordSettings`. Their direct controller commit wrappers are removed.
The shared command adapter for deferred scale requests checks the editor's
project scope before dispatch; the app and scale-following editor tests use it.
Recording fixtures use the command with the existing history grouping key.
CommandEngineTests covers key/options batch Preview, notifications, engine
settings, one-step Undo/Redo, no-op/late/busy/count-in refusal and stale scope.
Other direct routes and native acceptance remain pending.

Song creation and take comping now use only `NewSongClip` and `CompSongTake`.
The obsolete `placeNewClip` and `compRecordedTake` controller wrappers are removed.
Recording tests submit the commands; timeline tests read creation metadata from
the accepted command's document state, retaining scene allocation/capacity and
selection checks without a second mutation/history path. CommandEngineTests
covers comp/mixer Preview, original-take preservation, Song publication, one-step
Undo/Redo and late/busy refusal preserving redo. Native acceptance remains pending.

Song placement note edits now have only the `SetPlacementClipNotes` command
entry point. The obsolete `setPlacementPattern` controller mutation is removed;
controller and Song-paste tests submit the command without a paired manual
history commit. CommandEngineTests covers shared placements in a note/mixer
batch, pure Preview, Song snapshot publication, one-step Undo/Redo, and no-op,
late and busy refusal preserving redo. Other direct routes and native acceptance
remain pending.

Rack-channel piano-roll notes now have only the `SetRackChannelNotes` command
entry point. The obsolete `setRackChannelNotes` controller setter is removed;
controller, pattern-length guard, piano-roll gesture and screenshot fixtures
submit the same command as the UI. CommandEngineTests covers a shared Session/
Song rack source's length-plus-notes batch, dormant step preservation, engine
publication, one-step Undo/Redo, and no-op/late/busy refusal preserving redo.
Other direct controller routes and native acceptance remain pending.

Rack pattern deletion now has only the `DeleteRackPattern` command entry point.
The obsolete direct `deleteRackPattern` controller route is removed; controller,
Session stale-menu and Song source-protection tests submit the command too.
CommandEngineTests covers deletion of an unused preceding bank slot with a
surviving Song source, Preview/live agreement, engine snapshot publication,
one-step Undo/Redo, and late in-use/busy refusal preserving redo. Other direct
controller routes and native acceptance remain pending.

Rack sound changes now have only the named command entry points:
`SetRackChannelPlugin`, `SetRackChannelSynth` and `SetRackChannelSound`.
The obsolete direct controller setters `setRackPlugin`, `setRackSynth` and
`setRackBuiltin` are removed. The Channel Rack menu, project roundtrip and
instrument-host tests now use the same commands as the app. Runtime plugin
state capture remains a separate lifecycle operation, without its own Undo step.
CommandEngineTests covers a saved rack instrument's captured state across a
mixed rack-sound/mixer batch, one-step Undo/Redo, and late refusal without host
rebuild or redo loss. This completes this sound-route cleanup slice only;
the other controller routes and native acceptance remain pending.

The Session view no longer has an `onEdited` callback or a `needsCommit` path: every edit it
makes is a command with its own Undo step, so the host only refreshes. The app's handler, which
committed a second history entry under a label, was unreachable and is removed. The offline freeze
worker submits its prepared render through `FreezeTrack`. Preview and Execute share the same
document reducer and leave the original track intact if installation is refused. Freezing and
unfreezing each record one Undo step.

Song chord and section MIDI creation now
uses `PlaceHarmonicMidi` with captured source and destination identities, a shared
Preview reducer, and one Undo step per placement. The Plugins panel now submits prepared convolution responses through
`SetConvolutionResponse`. Preview checks the target without constructing a plugin, and
accepted custom WAV or built-in chamber changes each get one Undo step.

## Missing-audio relinking

Relink audio searches and decodes in the existing worker, then submits
`RelinkAudio` as a single Command Engine transaction. Preview and Execute plan
the same partial recovery using the captured project and Session cell identities.
Unmatched media keeps its saved reference. A shared decode counts against the
audio budget once, and recovered references commit together under Relink audio.
A Rack file rediscovered at its original path refreshes the runtime cache
without a separate Undo entry. The project format is unchanged.

## Finished Session MIDI takes

The recording completion adapter submits merged overdub or replacement notes through
`SetClipNotes` under the `Record MIDI` Undo label. The take releases its note ownership
before submission; the Command Engine owns validation, publication and history.
Empty takes still restore playback without editing. A missing command route refuses
capture, and a refused completion restores the original playback and reports why it
was not kept. There is no direct-commit fallback and no project format change.

`MidiRecordingTests` checks completed-take Preview/live agreement, one-step Undo/Redo,
no-op redo preservation, invalid-target refusal and failed replacement playback
restoration. Existing rendered-audio checks cover overdub, replacement, count-in,
monitoring and note termination. Physical MIDI and Windows listening remain separate.

Session audio removal now uses only `RemoveClipAudio`. The obsolete direct controller `removeAudio` route is removed, and controller/media and frozen-track fixtures submit the named command. CommandEngineTests covers shared audio removal with a mixer edit, Preview/live agreement, addressed publication, one-step Undo/Redo, no-op redo preservation, and late/busy/count-in refusal before live changes (claim #407). Other direct routes and native acceptance remain pending.

Session clip deletion now uses only `DeleteClip`. The obsolete `clearCell` controller route and paired manual history commits are removed; linked-content and audio-lifetime fixtures submit the command. CommandEngineTests covers all-type deletion plus a mixer edit, pure Preview, addressed publication, one-step Undo/Redo, no-op redo preservation and late/busy/count-in/recording refusal before live changes (claim #413). Other direct routes and native acceptance remain pending.

Drum-pad clearing now uses only `ClearDrumPad`. The Drums clear callback submits the command and reports refusal; the direct `clearDrum` wrapper and its busy/no-op fallback commits are removed. Controller slice/transient fixtures use the command too. Worker-busy clearing refuses without mutation; a deliberate replacement snapshot retains stale auto-slice result coverage. CommandEngineTests covers clear/mixer Preview, engine publication, one-step Undo/Redo, no-op redo preservation, late/busy refusal and existing count-in/recording compatibility (claim #426). Other drum asynchronous routes and native acceptance remain pending.

Prepared drum loads and slices now require the configured Command Engine route. `commitDrumPad` no longer directly applies or records history when routing is absent. Controller fixtures configure `routeDrumPadEdits`, so load, range, equal/transient slicing and Session-to-pad tests use the app transaction path. Missing-route clear/load coverage checks refusal without document, history, audio-budget or engine-kit changes (claim #437). Other controller cleanup and native acceptance remain pending.

Song placement now uses only `PlaceSongClip`; the obsolete `placeRegion` controller commit route is removed. Fixtures submit the command and read accepted placement IDs through a test-only metadata helper, retaining source ownership, freeze, timeline, clipboard and memory checks. Placement/mixer batch coverage checks pure Preview, Song snapshots, live mix, one-step Undo/Redo and late/busy refusal preserving redo (claim #448). Other controller cleanup and native acceptance remain pending.

Decoded Session audio installation now uses only `command::installDecodedAudio` / `ImportClipAudio`; the fixture-only controller `installAudio` commit wrapper is removed. All media, recording, timeline, Session, command and memory fixtures use the same adapter as finished takes and tempo renders. Import/mixer batch coverage checks pure Preview, accepted content/live pan, one-step Undo/Redo and late/busy refusal preserving retention and redo (claim #455). Other controller cleanup and native acceptance remain pending.


## Shared scene reduction (claim #475)

Create, duplicate, move, rename and delete scenes now use the same pure reducer
for Preview and live execution. The controller first validates a candidate in a
local identity scope, then captures host state and reduces from the refreshed
document. A multi-position move crosses the structural callback once, before any
renumbering; invalid and unchanged direct adapters do not capture plugins or stop
Session launches. Scene creation for finished Song takes uses this boundary too.
The duplicated insertion/copy/remapping implementation is removed.

CommandEngineTests covers long-move Preview/live agreement, source and selection
remapping, scene identity, queued-launch termination, one-step Undo/Redo, no-op
and invalid-path redo/launch preservation, and freshly captured plugin state.
Existing scene tests retain audio/rack copying, capacity, frozen sources and
recording guards. Exact build/test results belong in the PR. Physical Windows
interaction and listening remain pending; CMD-01 is not complete.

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

## Track structural reduction (claim #483)

Create/delete/move/rename/colour tracks now share a pure reducer between Preview
and execution. A multi-position move captures host state once and publishes one
complete reorder; timeline rows, Session cells, rack outputs, sidechain sources,
selection and track identity follow the same plan. Live drum routing follows the
whole move. Capacity/no-op/invalid validation precedes structural callbacks; a new
track reserves engine slots before plugin capture. The accepted reduction starts
from the captured document so fresh plugin state is retained.

CommandEngineTests adds long-move, live-route, captured-state, capacity and
refusal/redo acceptance alongside the existing scene reducer coverage in #475.
Code completion still requires auditing obsolete rack/controller routes and
cross-family runtime failures. Listening and hardware acceptance are a separate
owner-run track, not a prerequisite for the remaining code work.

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
