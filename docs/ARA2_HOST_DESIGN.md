# ARA2 host design (PARITY-38 part 3)

ARA (Audio Random Access) lets a plug-in such as Melodyne read a clip's audio directly and exchange tempo, key and
note content with the host, instead of seeing only real-time buffers. This is the plan for hosting ARA2 plug-ins in
Alien Studio, and what the first slice (`src/AraDocumentModel.h`) already does.

## 1. Facts checked (2026-12-20)

* **Licence.** The ARA SDK (`Celemony/ARA_SDK`, API + Library + Examples) is Apache-2.0; current release 2.3
  (Nov 2025). Compatible with this project's dependencies. It is fetched, never copied into the tree.
* **Companion APIs.** ARA 2.3 extends VST3, CLAP, Audio Units and AAX. We host VST3 and CLAP (PARITY-38 #956), so
  those two matter; AU on macOS later. AAX is not hosted.
* **JUCE 8.0.10 already has the host side**: `juce::ARAHostDocumentController` and `ARAFactoryWrapper`, built when
  `JUCE_PLUGINHOST_ARA=1` and the SDK path is set (`JUCE_ARA_SDK_PATH` / `juce_set_ara_sdk_path`). The host supplies
  `ARA::Host::AudioAccessControllerInterface` and `ArchivingControllerInterface` (required) and optionally content
  access, model update and playback controllers. So we do not write the C API calls ourselves for VST3.
* **CLAP has no JUCE ARA path.** Our own `alien::clap` host would need the SDK's CLAP companion header
  (`ARAVST3.h` is the VST3 one). CLAP ARA is therefore a later part.
* **Threads.** The document controller is called from one thread (the message thread). `readAudioSamples` is called
  from the plug-in's own non-real-time threads and may block. Playback-region rendering happens in the plug-in's
  normal `process` call.

## 2. Mapping the Song to ARA objects

| ARA object | Alien Studio | Persistent id |
|---|---|---|
| Audio source | one decoded audio file | the source key (stable across saves) |
| Audio modification | the edits of one source; clips that share a source share them | the source key (one per source for now) |
| Region sequence | a Session track row | the row |
| Playback region | an unwarped audio region on that row | the timeline Region id |
| Musical context | the tempo map and the meter map | one per project |

A region ARA cannot describe stays an ordinary Alien Studio region and the plug-in is not told about it. Excluded
for now, each with a reason in `Document::excluded`: MIDI and rack-pattern regions, parked track versions, warped
regions, reversed regions, transposed regions, looped regions, regions with no audio, and regions whose offset is
past the end of the source. A region that runs past the end of its source is cut to what exists. Muted regions stay,
flagged.

Unwarped audio plays in real time, so the span read from the source equals the span played on the timeline; the
mapping from ticks to seconds goes through the song's tempo map, so a tempo change moves region lengths in seconds.

## 3. Document updates

The host edits the document inside one `beginEditing`/`endEditing`. `ara::diff(before, after)` gives the steps:
destroy leaf-first (regions, modifications, sources, sequences), create root-first (sources, modifications,
sequences, regions), then region updates. A region moved to another track or source is destroyed and created again
(ARA cannot re-parent it); a move or resize on the same track is one update. A change of tempo or meter sets
`musicalContextChanged`, which the controller answers through its content reader rather than model calls.

## 4. Where it runs

ADR-style decision: the document controller and every instance bound to it must live in **one process**. The
sandbox worker (`AlienPluginWorker`) is one process per plug-in **slot**, so each ARA insert has its own document
holding one track's regions (decided in part 5). Tracks therefore share no document and no analysis. The plug-in's
ARA archive is kept inside that slot's saved plug-in state (an "ARA1" container), so the project format is unchanged.
An insert is an ARA plug-in in a Session track's first effect slot; it is sandboxed whatever the sandbox option says.
Audio access then crosses the process boundary: the worker reads sample data through a shared-memory view of the
decoded source (the sandbox already has a shared-memory transport) rather than a call back to the host per read.
An ARA plug-in is therefore only offered through the sandbox once part 5 below exists; the in-process path is not
used for ARA, so a crashing Melodyne cannot take the project down.

## 5. Parts

1. **Document model** (this PR): `AraDocumentModel.h`, with tests. No SDK.
2. **SDK in the build**: fetch ARA SDK 2.3, `JUCE_PLUGINHOST_ARA=1`, scan `ARA Main Factory Class` and mark ARA-capable
   plug-ins in the scan result and plug-in list. Done: `ALIEN_PLUGINHOST_ARA` in CMake; `AraHostTests` builds the SDK's
   VST3 test plug-in (with Steinberg's VST3 SDK, fetched for that build only) and scans it.
3. **Host controller**: implement audio access (read from the decoded source, silence out of range) and archiving
   (project save/load of the plug-in's document state, kept in the project file); drive a controller from `diff`. Done: `src/AraHost.h`
   (`ara::Session`), tested against the SDK test plug-in in `AraHostTests`. Keeping the archive in the project file moves to part 4,
   where a track first has ARA data to keep.
4. **Bind instances**: one instance per track whose regions the plug-in edits, bound with all roles; the track's
   insert point is the plug-in; its playback regions replace the track's own playback for those regions.
5. **Sandbox**: document and source audio over the worker transport; restore after a worker restart. Done:
   `AraWire.h`, `AraSharedAudio.h`, `AraCoordinator.h`; playback, export and freeze use it (`SandboxAraTests`).
6. **Editor view**: the plug-in's editor (Melodyne window) opens from the clip; selection exchange. Done: the worker
   opens the window (every sandboxed plug-in gets its own editor this way, and audio has its own thread there);
   "Edit in ARA plug-in" on a clip tells the editor which region is selected. The plug-in's selection is not read back.
7. **Content exchange**: tempo, key and note content, so a Melodyne note edit can feed PARITY-39 (note-level editor).
   Done: tempo and bars go to the plug-in; its notes are read back per region (`Session::notes`,
   `SandboxedPlugin::araNotes`). No key is given (the Song has none), and nothing in the app uses the notes yet.
8. **Undo**: map the host's undo history to `didDeactivateAudioModificationForUndoHistory`. Done: a file that leaves
   the song keeps its source and modification deactivated for the life of the session, so undoing the delete returns the
   plug-in's edits. This does not survive a save and reload, or a worker restart before the next state snapshot.

Not planned: AAX, ARA1-only plug-ins (the SDK normalises them but we only test ARA2), stem-per-region rendering.

## 6. Verification plan

Part 1 is exercised by `AraDocumentModelTests` (no JUCE). Parts 2 onward need a real ARA plug-in. The SDK ships a
test plug-in (`ARA_Examples/TestPlugIn`), which is the CI target; Melodyne itself is a listening and licence check
for the user.
