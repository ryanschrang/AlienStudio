# Tier 1 code audit — 2026-11-28

## Decision

**Tier 1 is not yet complete in code.** The confirmed remaining work is in
T1-02's Command Engine boundaries, listed below. Listening, hardware and physical
display acceptance are separate; they are not the reason this code gate is open.
Do not unlock Tier 2 by relabelling these implementation gaps as manual testing.

This pass traced production mutation/history entry points, checked the command
catalog and matched the roadmap to existing source and automated suites. It is
not a claim that every supported device, plugin, project or UI journey was tested.
The audited catalog contains 167 commands; the detailed invocation counts and
remaining boundaries are in [T1_02_COMPLETION.md](T1_02_COMPLETION.md#code-audit-2026-11-28).

## Implementation evidence across Tier 1

“Present” means the scoped roadmap implementation and automated coverage exist;
it does not mean all listening or hardware acceptance has passed. No additional
implementation gap was established in those rows by this source audit.

| Workstream | Code / automated evidence | Result of this pass |
| --- | --- | --- |
| T1-01 tempo/meter | Timeline/clock/tempo reducers; TimelineTests and TempoCommandTests | Present; device/listening acceptance separate |
| T1-02 commands | CommandEngine, pure reducers, application command adapters; CommandEngineTests | **Open code items below**; many old “remaining feature” notes are stale |
| T1-03 shared clips | ClipLibrary, ProjectDocument, RackLibrary and immutable publications; ProjectControllerTests and RackIntegrationTests | Present; cross-view hands-on acceptance separate |
| T1-04 track capacity | SessionCapacity, prepared engine slots and bounded storage; TrackCapacityTests, MemoryPeakTests and 32/64 CI | Candidate implementation present. Supported-limit promotion and device performance qualification are separate decisions; do not silently change defaults |
| T1-05 routing graph | OutputRoutingView, TrackSidechainView and the mixer command paths; GroupBusTests, FlexibleReturnTests and SidechainTests | Outputs, exact sends and all implemented sidechain key stages present; stale first-slice roadmap notes are not new feature gaps |
| T1-06 Piano Roll | Editor, processing, clipboard, ghost/multi-clip adapters; dedicated PianoRoll suites and MidiClipImportTests | Present; note-expression corrections are included; physical interaction/listening separate |
| T1-07 recording | SongRecording and controller/writer lifecycle; SongRecordingTests and MidiRecordingTests | Recording implementation present; finished audio-take **command migration** remains under T1-02 |
| T1-08 audio editing/warp | Timeline edits and warp/render code; TimelineTests, TimelinePlaybackTests, SongWarpCommandTests and LongTempoWarpTests | Present; listening/quality acceptance separate |
| T1-09 plugins | Host, runtime, scan/fault containment, automation and export/freeze; PluginScanTests, PluginFaultTests and runtime/export suites | Reliability code present; application preset **Undo boundary** now uses prepared SetPluginPreset under T1-02; commercial-plugin qualification separate |
| T1-10 browsers | Sample/preset/plugin browsers, source detection and matched preview; SongFlowTests, SampleTempoDetectTests, SampleKeyDetectTests and plugin preset tests | Present; matched-preview listening and real-plugin compatibility separate |
| T1-11 workspace | DetachableView, WindowLayout and typing lifecycle; SongFlowTests and TypingPianoFocusTests | Present; physical multi-monitor/DPI acceptance separate |
| T1-12 hardware verification | Device timing/check tools and WINDOWS_AUDIO_CHECKLIST | Owner-run qualification track, not an additional unimplemented DAW feature |

## Ordered code closure queue

1. **Prepared finished-audio-take command.** `finishSongTake` still invokes
   `addRecordedTakes`, which retains audio, installs cells/loop passes and commits
   history itself. Add the named command with a shared Preview reducer and an
   explicit prepared result/retention boundary. Keep all-or-nothing refusal,
   original-file recovery, scene limits, track identities and one-step Undo/Redo.
2. **Undoable application-owned plugin preset selection — implemented in this branch.**
   `showPluginPresets` prepares program/file state on an isolated instance, then
   submits `SetPluginPreset` with project/owner/device identity and the captured
   current state. Failed preparation leaves the live sound and document intact;
   successful choices have one preset Undo/Redo step. Plugin-owned controls and
   save-time capture remain lifecycle operations. Native qualification is pending.
3. **Retire public generic edit fallbacks.** `editRack` and `editTimeline` have no
   production UI callers, but remain generic mutation/commit APIs used by tests;
   `setClipPattern` remains startup/fixture setup. Migrate valid edit fixtures to
   the existing named commands, keep invalid snapshot setup explicit, and remove
   the obsolete public routes without losing their regression coverage.
4. **Close cross-family runtime acceptance.** Verify dirty-state capture and an
   accepted device load failure alongside another family, with one-step Undo/Redo;
   late document refusal must preserve redo and precede capture/rebuild. Existing
   independent host/fault tests do not alone prove the combined transaction.

The catalog's generic examples are not a mandate to invent duplicate `SetParameter`
or `AutomateParameter` APIs: named lane edits and dedicated mixer parameter commands
already serve those operations. New Tier 2 operations should consume the existing
command contract as they are introduced.

## Concrete defect found and fixed during this audit

The legacy `editRack` API invoked its caller-owned mutation callback even while
the controller was busy. A new RackProjectTests regression failed before the fix
(1.42 seconds). It now refuses before that callback, preserving document, redo,
dirty state and history/host notifications. A relink fixture now asserts busy
refusal, then deliberately restores a replacement snapshot to retain stale-result
coverage. This fixes the interim defect; it does not substitute for retiring the API.

Exact build/test results and the current CI state belong in the feature PR.
Physical listening, commercial-plugin, interface and display results remain in
[WINDOWS_AUDIO_CHECKLIST.md](WINDOWS_AUDIO_CHECKLIST.md).
