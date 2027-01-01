# T1-04: universal tracks and capacity foundation

Status: design/baseline (A) and identity/document adapters (B, format 29)
implemented. Playback adapters (C) are implemented: C1 (the callback processes
only the track slots in use), C2 (Song rack lanes saved apart from track rows,
format 32) and C3 (a build-time capacity setting with a measured, CI-tested
32-track, 64-scene candidate profile). Resource budgets (D) are in progress:
D1 sizes the plugin alignment delay lines to the latency actually reported; D2 reserves stream
voices for the track slots a project uses and sample-preview audio when something is previewed;
D3 reserves each slot's note mailboxes and scheduler with it; D4 measures peak memory during
save, open, undo/redo and export; D5 frees the audio of a replaced project once the engine lets go of it; D6 frees old Song and Channel
Rack snapshots one audio block after the engine leaves them; D7 refuses an open or added track whose
engine slots cannot be prepared, with a reason, and changes nothing; D8 reserves the Channel Rack's
pending-hit queue for the rack channels a project has, instead of all 64; D9 keeps a block's Channel
Rack plugin notes from losing a note-off when there are more notes than the block's list holds; D10
tells the user, in the status bar and after an export or freeze, when Channel Rack hits were not played;
D11 bounds the MIDI a Song or Session track's instrument is given each block, counts what is dropped
and reports it the same way; D12 reports, by track, streamed audio that dropped out or could not be
read during playback; D13 reports plugin latency that put tracks out of step while playing.
D14 frees the Channel Rack samples, slice views and key maps a replaced project used.
D15 sizes each Channel Rack plugin instrument's delay line to the latency it must wait for.
D16 frees, during a session, Session and Song audio that no undo step or the clipboard can bring back.
Higher supported limits (E) are pending.
Baseline: main `1587c17`, project format 17. Workstream TRACK-01 / LIVE-04 from
[the roadmap in PR #100](https://github.com/ryanschrang/AlienStudio/pull/100).
Dependency: [T1-03 shared clip/pattern design, PR #102](https://github.com/ryanschrang/AlienStudio/pull/102).

## Outcome

A track has one identity across Create, Perform, Arrange and the mixer. MIDI,
audio and an instrument are capabilities of that track, not separate project
models with incompatible identifiers. A Channel Rack row becomes a view/binding
of a regular track, rather than a second kind of track with copied musical data.
Master and existing auxiliary returns use the same identity/lookup contract but
retain their role-specific behavior.

More tracks, scenes and notes become supported only after document storage,
playback resources and routing have explicit capacity budgets. Merely changing
`maxSessionTracks` and `maxSessionScenes` is not this feature's implementation.

## Existing boundaries to migrate

| Area | Baseline contract / constraint | Required treatment |
| --- | --- | --- |
| Session tracks | `SessionTrack` in [ProjectDocument.h](../src/ProjectDocument.h) combines name, mixer settings, instruments/FX, drum media and a process-local identity. | Retain behavior while introducing the persistent `TrackId` from the shared-model design. Do not persist a runtime array slot as identity. |
| Rack channels | `rack::Channel` / `ChannelInfo` in [RackModel.h](../src/RackModel.h) own sample/synth configuration, volume/pan, choke and an output index. | Map each channel to a regular track and preserve its source/device settings and separate processing stage. |
| Rack-to-Session routing | A channel can feed the master or a Session track; channel level/pan can precede that track's level/pan/FX. | Preserve both processing stages. Combining their faders or pan values is not generally equivalent. |
| Returns/master | Four return strips, sends and master processing exist. Plugin runtime slots derive master/return offsets from maximum Session track capacity. | Stable track IDs must remain distinct from compiled plugin slot indices, including when limits change. |
| Arrangement | Rows discriminate Session clips from rack-pattern lanes by index; source scene/pattern indices still participate in playback. | T1-03 supplies explicit source identities. View row order and track identity must become separate concepts. |
| Note playback | `ToneEngine` preallocates one `PianoRollMailbox`, `SessionClipMailbox` and `PianoRollScheduler` per configured Session track, not per active track. | Measure these costs; shared document notes have not removed scheduler/launch copies. |
| Audio processing | Delay lines, MIDI/audio buffers, voices, streamed readers and callback loops also scale with configured capacity. | Profile their allocations and CPU separately before selecting a larger supported profile. |

Session tracks already accept audio or MIDI clips. The migration must preserve
that existing flexibility, not introduce an audio-only versus MIDI-only type
split. Source/instrument choice is a device/binding property.

## Universal track contract

Use the typed, project-scoped `TrackId` and clip identities proposed by T1-03;
do not introduce a competing ID generator or a second registry in T1-04.

| Proposed responsibility | Stored in the project | Compiled for playback |
| --- | --- | --- |
| Identity/presentation | `TrackId`, name, colour, view membership/order and role | Resolved track/slot mapping, independent of view order |
| Role/capabilities | Regular, auxiliary return or master role; permitted launch/record/device operations | Validated capability flags; no dynamic role inference in the callback |
| Content bindings | Launch/placement references and lane-to-track bindings from T1-03 | Resolved clip/pattern revision and bounded playback instances |
| Devices | Existing sample/synth/drum/instrument and effect state; existing plugin instance IDs | Prepared processors/voices and preallocated working buffers |
| Mixer/input | Existing gain, pan, mute/solo, input/monitor/arm, sends and output bindings | Lock-free controls plus validated processing order |
| Freeze | Current cache reference, archived source placements and original devices | Existing frozen-cache playback/suspension behavior |

A regular track can carry notes, audio and an instrument chain. This does not
require a master/return to accept clip launches or recording: role restrictions
are explicit validation rules. Track identity is also independent of plugin
instance identity; automation targets must survive this migration unchanged.

View membership is saved metadata, not a clone: hiding a track from the Rack
view cannot delete it from Perform/Arrange or create another musical source.
Ordering a Rack row or mixer strip changes view order and resolved bindings,
not the track's `TrackId`. Existing launch quantization, per-occurrence note
ownership, input monitoring and explicit stop/panic behavior remain contracts.

### Preserve routing during legacy import

For every legacy rack channel, create a track/device stage holding its original
sample/synth selection, choke group, volume law, pan and mute/solo semantics.
Keep an output binding to its former Session target or the master. Existing
Session destinations remain separate stages, with their existing mixer/FX and
input controls. All four returns and master retain their prior behavior.

Do not normalize rack volume 0.8 to track gain 0.8 by copying the raw value:
the rack's 0.8 default represents unity. Do not reinterpret relative rack pitch
as absolute note pitch, move effects to another stage, double-apply automation,
or consolidate two stages without a tested, explicit user operation.

Track deletion/reorder must update references transactionally. Explicit legacy
track deletion retains the current channel-output fallback to master, and undo
restores the original binding. A malformed saved internal reference must be
rejected rather than bound to a different track that reused an index. General
new groups, arbitrary buses and sidechain graph editing remain T1-05 work; this
migration needs only a validated, behavior-preserving representation of the
existing routes and rejection of invalid/cyclic new bindings.

## Capacity audit: what this increment measures

Build `TrackCapacityReport` with `BUILD_TESTING=ON` (the existing development
configuration) and run it. [The source](../tools/TrackCapacityReport.cpp) uses
`sizeof` on actual compiled types; it never constructs an engine, opens a device
or allocates a proposed large project. Its Markdown output records ABI-dependent
sizes and labels every hypothetical row.

The report measures the three selected per-track note objects and the shallow
source-reference tables in three Song snapshots. The three note objects contain
fixed note/event storage; sharing Session document/snapshot pointers does not
remove them. Profiles beyond 16/32 retain the compiled 1,024-note limit and
current layout. They are cost projections, not supported configurations or
claims that the engine will play those projects.

The report is deliberately not an engine-memory estimator. It excludes dynamic
plugin state/processors, delay sample vectors, decoded media, streamed readers
and buffers, voice pools, document/history data, UI and allocator overhead.
`sizeof(ArrangementPlayback)` and rack object sizes are shallow and exclude
pointees. Reference-table estimates exclude snapshot headers and shared payloads.
Do not add these figures to overlapping measurements or treat them as RSS.

T1-03 E also records the fixed rack pools and real offline callback workloads in
[the shared playback baseline](SHARED_PLAYBACK_CAPACITY.md). Those measurements
cover current supported limits, not hypothetical larger profiles.

See [the recorded Windows baseline](TRACK_CAPACITY_BASELINE.md). Rebuild the tool
when data layouts or capacities change. A note-limit change needs a new build
and scheduler/event measurements; do not assume a track-only projection also
models more notes.

### Measurements still required before increasing limits

1. Record the current full engine's prepared/idle/playing memory, including
   heap-owned buffers and plugin delay allocations; capture peak allocation
   during load, undo/redo, source replacement, freeze, export and snapshot handoff.
2. Measure callback time on representative supported hardware with notes, audio,
   sends/returns and plugins, at several buffer sizes. Record the hardware,
   sample rate and load; compilation or the capacity report is not performance
   evidence. A single CPU percentage is not a general track-count guarantee.
3. Measure loaded versus active track costs and demonstrate no callback
   allocation/locking or final ownership destruction during resource handoff.
4. Define explicit bounded resources for voices, event schedules, stream readers,
   plugin MIDI/audio buffers and delay lines. Report an actionable refusal when
   resources cannot be prepared; never silently drop tracks, notes or audio.
5. Audit every capacity/index boundary: Session grid and scene launch/MIDI scene
   mapping, row classification, rack output types, plugin slot maps, stream
   voices/tails, sends, recording arming, project validation and export buses.

Keep the current supported 16 tracks / 32 scenes / 1,024 notes until those gates
and the shared-model migration pass. A 32/64 profile is a candidate to evaluate,
not an approved new limit. The 500-track report row is explicitly hypothetical;
it is not a promise of 500 active instruments or 500 mixer strips.

## Migration and delivery order

| Increment | Deliverable | Required gate |
| --- | --- | --- |
| A: design and baseline (this PR) | Universal-track contract, existing-route migration rules, compiled capacity diagnostic and recorded results | Source trace, diagnostic Debug/Release build/run, clear measured-versus-unmeasured boundaries |
| B: identity and document adapters | One track registry and persistent TrackIds shared with T1-03; existing Session/rack views adapted without a new engine capacity | Round-trip legacy media/devices/routes, uniqueness/reference validation, transactional failure, reorder/delete/undo; no parallel writable track ownership |
| C: routing/playback adapters | Compile existing track/device/output bindings to current bounded engine slots; retire obsolete model-specific identity paths | Sample-accurate live/export comparison, no stuck notes, route/solo/choke equivalence, sends, returns, latency, freeze, recording and callback safety |
| D: resource allocation and limit candidate | Prepare resources outside the callback; use measured budgets rather than multiplying every large fixed object by the document maximum | Memory/CPU results and safe capacity refusals; old snapshots/resources outlive readers; no device interruption during an unsupported partial transition |
| E: supported limit release | Raise one tested profile and update validation, UI, import/export and documentation together | Save/reopen/portable/undo, launch every supported scene, duplicate/reorder/delete boundary cases, audio/recording/export stress, Windows hardware evidence |

The project file version is chosen when persistent track references ship; this
increment does not reserve or bump it. Earlier readers must refuse a future
schema they cannot preserve. Legacy tracks, channels, returns and master obtain
IDs once; ordinary edits and undo retain them. A load failure leaves the open
document and source file intact. Freeze/take source archives and plugin
parameter targets are included in validation, not just audible clips.

Coordinate B/C with T1-03's library/clip binding adapters. Coordinate named edits
with T1-02 rather than writing a separate undo engine. Coordinate routing
extensions with T1-05. None of these coordination points authorizes increasing
limits before the measured resource gates are satisfied.

## Completion criteria

T1-04 remains partial until:

- a track has one stable identity across all views and the mixer, including
  legacy rack channel content, routing, audio/MIDI capabilities and devices;
- edits, copy/duplicate, deletion/reorder and undo have explicit tested identity
  semantics; save/reopen preserves IDs without confusing them with engine slots;
- stems, Song/Session/rack playback, recording, monitoring, sends/returns, freeze
  and plugin automation bindings preserve their behavior after migration;
- at least one larger documented profile passes the full correctness/resource
  tests and representative Windows device/performance checks; unsupported
  projects fail without truncation or data loss.

Relevant suites include ProjectControllerTests, SessionProjectTests,
RackModelTests, RackEngineTests, RackProjectTests, RackIntegrationTests,
SessionViewTests, TimelineViewTests, ToneEngineTests, TimelinePlaybackTests,
SongRecordingTests, MixerRoutingTests and DeterministicStreamedExportTests.
Future registry/adaptor behavior needs focused tests; this diagnostic alone is
not evidence that universal tracks or higher limits already work.

## Increment B: persistent identity and document adapters (format 29)

`TrackRegistry` is the one project-scoped authority for typed `TrackId`s.
It owns identities and bindings, not a second copy of names, controls, media or
devices. Existing Session tracks, rack channel device stages, master, active
returns and active group buses keep their current document data. Registry owner
adapters resolve those same objects from every view. Session runtime tokens and
rack lane IDs are adapter keys; they are never serialized as track identities.
The saved adapters use stage/slot pairs to bind each owner to its persistent ID.
A rack stage remains distinct from its Session output stage, preserving both
volume laws, pan, choke, instruments and processing order.

Reorder retains IDs; rack duplication gets a fresh ID; deletion retires it.
Undo restores the exact registry and routes. The issuance high-water mark survives
undo/redo so branching edits cannot reissue IDs. Removing and recreating a return
or bus in the same slot creates a new owner. Registry changes are message-thread
work; the callback continues to consume existing bounded slots.

Format 29 requires one nonzero, unique ID per existing owner, a strict hex
allocator watermark, and checked identity references for rack/Session outputs,
Song regions (including take/freeze archives), mixer automation and sidechain
keys. Unknown, duplicate, wrong-stage or mismatched references reject the load
before replacing the open document. Saved slot caches must agree with the
identity references. Plugin automation keeps its existing plugin-instance IDs.
Formats 1-28 obtain a registry on import and retain it on the next save. Earlier
readers refuse format 29. No track, scene, note or audio resource limit changes.

Session/rack deferred rename callbacks resolve the original identity after a
reorder and ignore a deleted owner. Song take-lane state and clipboard track
bindings use TrackIds. A separate unsaved document-scope fence prevents a
project-scoped ID from aliasing an owner after creating/opening another project.

This is the B adapter boundary, not the C playback migration: existing engine
slots and index-shaped document caches are still present and validated. C must
compile routing/playback from the shared identities and retire those caches with
live/export, freeze, recording and resource-safety evidence. No new capabilities
or higher limits are claimed here.

Validation is recorded in the implementation PR. Focused controller tests cover
identity persistence, legacy import, routing, reorder/duplicate/delete, undo/redo,
ID issuance after undo and malformed-file atomicity; rack UI tests cover deferred
rename across reorder, deletion and document replacement. Windows physical-device
listening, commercial plugins and multi-monitor/DPI checks remain separate.

## Increment C1: the callback processes only the track slots in use

No project format or limit change. The engine still prepares one bounded slot
per configured Session track at construction; slot `t` is the track at view
position `t`, and the controller still publishes `activeTracks` after every
structural edit (B). C1 changes what the callback does with that count:

- **Only slots in use are processed.** Each block reads `activeTracks` once.
  Per-track work in `ToneEngine` (launches and schedulers, synth/drum render,
  clips, rack buses, inputs, mixer, solo, sends, Song lanes, take capture) and in
  `PluginRuntime` (instruments, FX, sidechain keys, latency alignment) runs for
  those slots only. Rack routing uses the same per-block count, so a rack
  channel whose output names a slot out of use goes to the master, as before.
- **A slot leaving use** is processed one more block: its scheduler unloads its
  clip and ends every note, its streamed clip and crossfade tail stop, its synth
  and drum voices are cut, a plugin instrument gets all-notes-off and a playing
  rack occurrence is asked to stop at its next launch boundary (as deleting a
  track already did). Afterwards it is skipped, its sidechain keys are zeroed
  and its alignment delay lines *forget* their contents in constant time
  (samples written before the forget read as silence), so no callback zeroes a
  96,001-frame line.
- **A slot coming into use** starts from silence: its instrument gets
  all-notes-off and its meter restarts at zero. A launch published for a slot
  out of use waits in its mailbox and plays once a track uses the slot.
- **Bounds tied to 16 tracks are derived from the limit:** the synchronized
  scene-launch mask is 64-bit (`maxSessionTracks <= 64` is asserted), and stream
  voices are four per slot (`voiceCount = 4 * maxSessionTracks`, asserted in
  `ToneEngine`). On main the fixed 48 voices left Session tracks 9-16 without
  crossfade-tail voices (their binding index ran past the pool); at 16 tracks
  the pool is now 64 voices.

Nothing is allocated, freed, locked or logged on the audio thread for a slot
entering or leaving use.

Tests: TrackCapacityTests (new) runs the controller at the compiled limits (every
track launching the last scene, each strip audible, steady playback allocating
nothing, stop leaving every slot silent), a slot leaving use going silent from
its next block and bringing nothing back when reused, a launch waiting for its
slot, and device restarts (including one while the slot set shrinks) leaving no
note sounding. PluginRuntimeTests checks that a reused slot never plays audio
left in its alignment delay and still aligns new audio. RackIntegrationTests
`--capacity-report` prints the prepared engine heap (now counting over-aligned
allocations) and callback times with the number of tracks in use per row.

C1 does not change identity, persistence or limits. C2 (below) replaces the
`16 + lane` Song rack-lane rows with saved lane numbers; C3 measures and adopts a
larger profile.

## Increment C2: Song rack lanes saved apart from track rows (format 32)

Formats 8-31 saved a Song region on rack lane n as row `16 + n`, right after a fixed 16 track
rows. Raising the track limit would make those numbers collide with track rows. Format 32 saves
a track region's row as before and a rack-lane region as row `-1` plus a separate `"lane"` (0-3),
so a saved row never depends on the compiled track limit (`timeline::savedRow`, `savedLane`,
`rowFromSaved` in `Timeline.h`).

- Formats 8-31 still load: a saved row of 16-19 becomes lane 0-3.
- A format 32 row past the tracks without a lane, a lane out of range or not an integer, and a
  row other than -1 with a lane are all refused, and the loaded project is kept.
- Takes and frozen originals are saved by the same code, so they follow the same rule.
- Readers older than format 32 refuse format 32 projects, as for every format bump.

No track, scene or engine change. Tests: `SessionProjectTests` (`songRowFormatTests`), a
project at the track and scene limits round-trips byte for byte.

## Increment C3: a measured 32-track, 64-scene candidate profile

No project format change, and the supported limits stay 16 tracks and 32 scenes. C3 makes the
capacity a build setting, so that a larger profile can be compiled, tested and measured, and
records what that profile costs. Raising the supported limit is still D and E.

- **Build setting.** `ALIEN_SESSION_TRACKS` (16-64) and `ALIEN_SESSION_SCENES` (32-256) in
  CMake set `maxSessionTracks` and `maxSessionScenes` (`src/SessionCapacity.h`). The defaults
  are 16 and 32, and `isSupportedCapacityProfile` is true only for them. The bounds are asserted:
  scene launches wait on a 64-bit track mask, and formats 8-31 numbered rack lanes after 16 rows.
- **CI.** A `capacity-candidate` job builds the 32/64 profile in Release, runs every test and
  prints both capacity reports. It uploads nothing: that build is for evidence, not release.
- **Saved files do not depend on the profile.** Session cells are saved as nested lists, Song
  rack lanes as their own number (C2), returns and buses by their slot, and plugin automation by
  plugin instance ID, and macro automation by universal track identity. A 32/64 build reads and writes the same format 41
  as a 16/32 build.
- **Too many tracks or scenes is refused, not truncated.** A build that opens a project with more
  tracks or scenes than it was compiled for now says how many the project has and how many the
  build supports; the open project is kept (`SessionProjectTests`, `capacityRefusalTests`). A 16/32
  build therefore refuses a project saved with 17 or more tracks by a 32/64 build. Until E ships
  one supported profile, projects past 16/32 are not portable between builds.

### Boundary audit at 32/64

Every use of `maxSessionTracks` and `maxSessionScenes` in `src` was checked. Arrays sized by the
limit (engine slots, plugin racks, mailboxes, schedulers, stems, recording sinks, drum pads),
rack bus numbers, plugin rack indices (master, then returns, then buses, after the tracks), the
Song track and lane rows and the stream voice pool (four per slot) all follow the constant. The
Session grid and the Song view already scroll. Fixed bounds that do not follow it, by design:
`legacySavedRackRowBase` (16, for formats 8-31), the MIDI controller's scene buttons (scenes
1-4, `MidiControllerMappings::sceneCount`) and the 16 MIDI channels a plugin accepts.

The whole suite (78 tests) was run on the 32/64 build. Two failed, neither in the app:
`ProjectControllerTests` assumed 12 added tracks reach the limit (it now adds up to the compiled
limit), and `SessionViewTests` overflowed the 1 MiB default stack, because each test keeps an
engine, controller and view on the stack (MSVC `/analyze` C6262: `layoutChecks` uses 1.16 MB at
32/64). It now links with an 8 MiB stack, like ProjectControllerTests and TimelinePlaybackTests.
The same analysis found no `src` function in that translation unit above 66 KB of stack, and the
app creates `MainComponent` (and so its engine) on the heap.

### Measurements

Recorded 2026-11-17 on Intel Core Ultra 9 288V, 32 GB, Windows 11 x64, MSVC 14.51 (Visual
Studio 18 2026), Release, offline: no audio device, plugins or media, other desktop activity
uncontrolled. One run per profile; reproduce with the commands in
[SHARED_PLAYBACK_CAPACITY.md](SHARED_PLAYBACK_CAPACITY.md) on each build directory.

| Engine memory (RackIntegrationTests `--capacity-report`) | 16 / 32 | 32 / 64 |
| --- | ---: | ---: |
| `sizeof(ToneEngine)`, inline object | 100,008 B | 144,888 B |
| Engine heap after construction and `prepare(48 kHz)` | 89.3 MiB | 130.4 MiB |
| Selected note state (TrackCapacityReport) | 5.28 MiB | 10.56 MiB |
| Three Song source-reference tables | 36,864 B | 147,456 B |
| `ArrangementPlayback`, shallow | 12,616 B | 49,480 B |

Each extra track slot costs about 2.6 MiB of engine heap whether or not it is used. Most of it is
the two 96,001-frame stereo alignment delay lines per slot in `PluginRuntime` (about 0.73 MiB
each), then the note mailboxes and scheduler (0.33 MiB). The heap figure counts C++ `new` only;
it excludes plugins, media, snapshots, document/history, UI and allocator overhead.

| Callback, p95 / block budget (48 kHz) | Tracks in use | 64 frames | 256 frames | 1024 frames |
| --- | ---: | ---: | ---: | ---: |
| 16/32 build: transport, no clips | 16 | 6.6 % | 5.9 % | 5.7 % |
| 32/64 build: transport, no clips | 16 | 6.4 % | 5.7 % | 5.5 % |
| 32/64 build: transport, no clips | 32 | 18.9 % | 15.7 % | 15.8 % |
| 16/32 build: every Session track plays MIDI | 16 | 8.8 % | 12.8 % | 12.0 % |
| 32/64 build: every Session track plays MIDI | 32 | 28.7 % | 24.4 % | 23.3 % |
| 16/32 build: a rack occurrence on every track | 16 | 13.3 % | 12.1 % | 12.9 % |
| 32/64 build: a rack occurrence on every track | 32 | 32.7 % | 30.4 % | 29.5 % |

Every row produced finite, audible output with zero callback allocations. With 16 tracks in
use, the larger build costs about the same as the 16/32 build (C1: slots out of use are
skipped). With all 32 in use the p95 cost is 1.9 to 3.3 times the 16-track cost, more than
linear at 64 frames. One run per profile cannot say whether that is cache pressure or noise;
a repeated, controlled measurement is part of D. These are sparse offline workloads, not
physical-device latency or a supported-limit guarantee.

### What C3 does not do

- It does not raise the supported limit or change saved projects; release builds stay 16/32.
- Per-slot memory is still fixed by the compiled maximum. Before a profile above 16/32 is
  supported (D), the delay lines and note state need budgets that do not multiply by the
  maximum: for example, delay lines sized to the latency actually reported (done in D1), or
  prepared only for slots in use, outside the callback.
- Not measured: physical devices, plugins, media, dense note/ratchet loads, peak memory during
  load/undo/export, Debug timings, and a 64-track profile.

## Increment D1: alignment delay lines sized to reported latency

No project format change; the supported limits stay 16 tracks and 32 scenes.

C3 found that most of each track slot's 2.6 MiB was two 96,001-frame stereo delay lines in
`PluginRuntime`, which line every track up behind the slowest plugin chain. Every line held the
maximum delay, whether or not any plugin had latency. D1 sizes them to what the plugins report.

- **Four stages, sized apart.** The track lines (each track and `live`), the source lines that
  wait for the Channel Rack's plugin instruments, the bus stage (bus chains, sends, the direct
  mix) and the return stage (return chains, the dry mix). Each stage's lines are as long as the
  largest latency that stage must give, rounded up to 1,024 samples. A stage with no latent
  plugin holds one sample per line.
- **Allocated off the callback, adopted at the block start.** `reserveAlignment` (message
  thread) allocates a stage's new storage and publishes it through an atomic pointer; the
  callback takes it at its next `begin()` and hands the old storage back through a second one,
  which the message thread frees. No allocation, lock or free in the callback.
- **When it grows.** After each plugin slot is prepared (grow only), after a whole set of plugins
  is restored (fit exactly, so removing a latent plugin frees its memory) and on every plugin
  host poll (grow only, so a plugin whose latency wobbles does not reallocate).
- **A plugin that reports more latency while playing.** Until the next poll grows its stage, the
  callback delays by as much as the line holds and counts a shortfall block
  (`alignmentShortfalls`). The stage that grows starts empty, so it loses at most the audio it was
  delaying, at a moment the latency changed anyway; the other stages are untouched. An export
  that sees a shortfall fails with a message instead of writing tracks that are out of step.
- **Not changed.** The Channel Rack's per-instrument lines keep their full length while an
  instrument is loaded (they were already allocated only then). D15 sizes them too. `maxDelay` is still the most any
  chain can be compensated for.

`PluginRuntimeTests` covers it: an idle runtime reserves no alignment audio; a 4-sample plugin's
stage is one granule and the others stay empty; a plugin that jumps to 3,000 samples while
playing is clamped and counted once per block with no callback allocation; the host's poll grows
only the track stage, the next block adopts it without allocating, and an impulse on the other
track then comes out at exactly sample 3,000; polling never shrinks, a restore does.

### Measurements

2026-11-19, the same machine as C3, Release, 16/32, offline. Run back to back with the build of
main before this change, alternating, two runs each:

| `RackIntegrationTests --capacity-report` | Before | D1 |
| --- | ---: | ---: |
| Engine heap after construction and `prepare(48 kHz)` | 89.4 MiB | 45.4 MiB |
| p95 / budget, 16 tracks, transport, 64 frames | 8.1-9.3 % | 9.1-9.9 % |
| p95 / budget, 16 Session MIDI tracks, 64 frames | 17.3-18.8 % | 15.5-16.2 % |
| p95 / budget, 16 Session rack occurrences, 64 frames | 20.2-21.0 % | 19.9-20.1 % |

The callback cost is the same within run-to-run noise. Every run on this day was slower than the
2026-11-17 C3 run of the same code, so compare rows within one table only. 44 MiB is
the 60 track, source, bus and return lines at 0.73 MiB each; per extra track slot the fixed cost
falls from about 2.6 MiB to about 1.1 MiB. The 32/64 build was not re-measured. (D2 found that
"the rest" was mostly the four stream voices per slot, 0.75 MiB, and that 22 MiB of the remaining
heap was the sample preview, not a per-slot cost.)

Not done in D1: note state and mailboxes still scale with the compiled maximum, peak memory during
load/undo/export is not measured, and no latent third-party plugin was tested; the test plugin
reports a latency it is told to.

## Increment D2: stream voices and sample preview reserved as they are used

No project format change; the supported limits stay 16 tracks and 32 scenes.

After D1 the engine still requested 45.4 MiB at construction. Measuring it allocation by
allocation (C++ `new`, grouped by object) found two fixed costs that did not depend on the project:

- **Stream voices.** `DiskAudioStreamService` built all 64 voices (four per compiled track slot:
  two for a slot's clips, two for a crossfade's outgoing clip) in one block. Each voice is an
  8,192-frame ring of 24-byte frames, about 0.19 MiB, so 0.75 MiB per slot whether the slot was
  ever used.
- **Sample preview.** The browser's preview kept three slots of five seconds of stereo at
  192 kHz each: 22 MiB, allocated even if nothing was ever previewed.

What D2 changes:

- **A voice exists once a slot is used.** `DiskAudioStreamService::reserve(index)` (control
  thread) allocates one voice and publishes it through an atomic pointer; the worker skips voices
  not reserved. Voices are never freed while the service runs, so a pointer once handed out stays
  valid. `ToneEngine::setActiveTracks(n)` reserves the four voices of every slot below `n`, then
  publishes the track count; at its next block the callback binds those slots' players (pointer
  assignment only). `ProjectController` and the WAV export set the count this way, and so do the
  tests. A new engine reserves the default project's four tracks. Voices are kept when a project
  shrinks, so the cost is the most track slots the project has used.
- **A slot without voices** has no streamed clip to play: its player already refuses one cleanly
  (`queue` answers false). The voices of a slot are reserved before the track count that uses it is
  published, so this does not happen in the app.
- **Deterministic export.** `setDeterministic` now also applies to voices reserved afterwards, so a
  render whose project grows after it starts is still served on the rendering thread.
- **Preview audio grows on the GUI thread.** A preview slot's storage is resized in `request`,
  while the GUI owns the slot (state `writing`); the audio thread never reads a slot it has handed
  back as free. A slot keeps the length of the longest preview it has held, up to the same five
  seconds at 192 kHz. Nothing is reserved until the first preview.

Tests: `DiskAudioStreamTests` (no voice before `reserve`, reserving twice returns the same voice);
`DeterministicStreamedExportTests` (a new engine holds 16 voices; growing to seven tracks reserves
28 and shrinking keeps them; a streamed clip on track 7, whose voices were reserved after
construction, plays live within 3e-7 of its export, with no stream failure or underrun);
`ToneEngineTests` (an idle preview holds no audio; each preview reserves its own length in one
slot; only the slot that needs more grows; the grown slot plays its whole preview; the length
limit is unchanged; the existing allocation-free callback check still passes).

### Measurements

2026-11-20, same machine, Release, 16/32, offline (`RackIntegrationTests --capacity-report`):

| Engine heap (C++ `new`) | After D1 | D2 |
| --- | ---: | ---: |
| After construction and `prepare(48 kHz)` (four tracks reserved) | 45.4 MiB | 14.5 MiB |
| With every slot reserved (`setActiveTracks(16)`) | 45.4 MiB | 23.5 MiB |

The 9.0 MiB between the two D2 rows is the 48 voices of slots 5-16. Callback p95 on this run: 16
tracks transport 6.3 % at 64 frames, 16 Session MIDI tracks 8.3 % (64) and 9.0 % (256), 16 Session
rack occurrences 13.6 % (64), with zero callback allocations; this machine was faster today than
in the D1 run, so these are not a before/after comparison. JUCE `HeapBlock` storage (such as the
plugin MIDI buffers) is allocated with `malloc` and is not in these figures.

What still scales with the compiled maximum: the note mailboxes and schedulers (0.33 MiB per slot,
TrackCapacityReport), the per-slot mixer, synth and sampler objects, and the voices of slots a
project once used. Not measured: the 32/64 build, peak memory during load/undo/export, and a
physical device.

### Comparing both profiles after D2

The Windows CI capacity job runs the Release capacity reports for 16/32 and
32/64 on the same runner at the same commit. The 32/64 full test suite runs
first. The two reports record engine allocation and offline callback cost
using the existing workloads. Compare timing within a job and repeat locally
for release decisions. The hosted runner does not exercise physical audio hardware.

To reproduce locally, configure separate x64 build directories with
`ALIEN_SESSION_TRACKS` and `ALIEN_SESSION_SCENES` set to 16 and 32, then 32 and
64. Build the Release `TrackCapacityReport` and `RackIntegrationTests` targets
in both directories. Run `TrackCapacityReport.exe` and
`RackIntegrationTests.exe --capacity-report` for each profile on the same machine.

## Increment D3: note state reserved with the track slot

No project format change; the supported limits stay 16 tracks and 32 scenes.

After D2 every compiled slot still carried its note state from construction: the note mailbox
(three 1,024-note buffers, 96 KiB), the launch mailbox (96 KiB) and the note scheduler (146 KiB),
0.33 MiB per slot (TrackCapacityReport) whether a project used the slot or not.

What D3 changes:

- **Note state exists once a slot is used.** A `SlotStore` holds one object per slot behind an
  atomic pointer. `ToneEngine::setActiveTracks(n)` (control thread) reserves the note mailbox,
  launch mailbox and scheduler of every slot below `n` together with its stream voices, and only
  then publishes the count. Objects are never freed while the engine lives; a smaller project keeps
  them.
- **The callback reads only adopted slots.** At the start of a block it adopts the slots reserved
  since the last one (`boundSlots`), and the track count it processes is limited to those slots, so
  a count that arrives before its slots are adopted, or one stored without `setActiveTracks`, never
  reaches a missing object. Loops that used to stop every compiled slot's notes (device start/stop,
  transport stop, panic, a timeline seek) now cover the adopted slots; the others never played.
- **GUI publishes never meet a missing mailbox.** Indexing `pianoRollNotes` or `pianoRollLaunches`
  from the control thread creates that slot's mailbox if needed, so a clip published to a slot
  before the project grows waits there, as before, and plays once the slot is in use.

Tests: `ToneEngineTests` (a new engine holds note state for the default four tracks; a launch
published to slot 16 before it is reserved creates its mailbox only; a track count stored without
reserving processes nothing beyond the adopted slots; after growing, the waiting clip plays with no
callback allocation; shrinking ends its notes and keeps the state); `DeterministicStreamedExportTests`
(growing to seven tracks reserves seven slots' note state and shrinking keeps it).

The callback now starts with no slot in use. It used to start as if every compiled slot had been,
so its first block ended the notes of slots 5-16 although they had never played; with D3 that would
read note state that does not exist.

### Measurements

2026-11-21, same machine, Release, 16/32, offline (`RackIntegrationTests --capacity-report`):

| Engine heap (C++ `new`) | D2 | D3 |
| --- | ---: | ---: |
| After construction and `prepare(48 kHz)` (four tracks reserved) | 14.5 MiB | 10.5 MiB |
| With every slot reserved (`setActiveTracks(16)`) | 23.5 MiB | 23.5 MiB |

The 4.0 MiB saved is the note state of slots 5-16 (12 x 0.33 MiB). It is a saving for projects
with fewer tracks than the build allows; a project that uses every slot holds the same memory as
before. Callback p95 on this run: 16 tracks transport 7.6 % at 64 frames, 16 Session MIDI tracks
9.6 % (64 and 256), 16 Session rack occurrences 14.7 % (64), with zero callback allocations. This
is a different day from D2's run, so it is not a before/after comparison.

What still scales with the compiled maximum: the per-slot mixer, synth, sampler and send objects,
and the resources of slots a project once used. Not measured: the 32/64 build, peak memory during
load/undo/export, and a physical device.

## Increment D4: peak memory during save, open, undo/redo and export

No product change; this increment measures. The supported limits stay 16 tracks and 32 scenes.

Measurement gate 1 asks for peak allocation during load, undo/redo, freeze, export and snapshot
handoff, not only the steady engine. `MemoryPeakTests` replaces every C++ `operator new` and
`operator delete` (plain, array, aligned, nothrow) with versions that record each block's size,
so the live heap and its high-water mark are known on every thread, including the load and export
workers. It builds a full project at the compiled limits (every track, 32 scenes, 64 notes in every
MIDI cell, four ten-second stereo 48 kHz audio clips, an 8-bar Song with two clips per track, no
plugins). Then it saves it, makes 20 edits and undoes and redoes them, exports the Song the way
Export WAV does, and opens it into a new engine and over itself. After each open it runs a few
callbacks, as a device would, so the engine hands back what it replaced. `--report` prints the
table below; without it the checks run in CTest.

Checks:
- an export returns its render engine and project copy when it ends;
- opening the same project into a new engine twice holds the same memory;
- once settled, opening over an open project keeps nothing but the replaced decoded audio;
- closing everything returns the memory.

### Measurements

2026-11-21, Release, 16/32, D3 engine (`MemoryPeakTests --report`):

| Step | Live before (MiB) | Peak (MiB) | Peak above before (MiB) | Live after (MiB) |
| --- | ---: | ---: | ---: | ---: |
| Build the full project | 10.6 | 61.5 | 50.9 | 59.3 |
| Save | 59.3 | 67.2 | 7.8 | 59.4 |
| 20 edits, 20 undo, 20 redo | 59.4 | 64.9 | 5.5 | 62.3 |
| Export the 8-bar Song (its own render engine) | 62.3 | 85.9 | 23.6 | 62.3 |
| Open into a new engine and controller | 10.9 | 55.4 | 44.5 | 55.3 |
| Open over itself | 55.3 | 86.7 | 31.4 | 86.0 |
| Open over itself, fourth time | 131.3 | 162.7 | 31.4 | 146.0 |

What this shows:
- **Export roughly doubles a small engine's share for its duration:** a second engine (10.5 MiB)
  and a copy of the project, all returned when it ends.
- **An open costs about the project again at its peak,** because the loaded project is built
  beside the open one before it replaces it.
- **Opening over an open project grows memory every time.** `ProjectController` keeps every
  decoded clip it has loaded for as long as it lives (`retained`), because the engine may still
  point at one; the replaced audio, 14.6 MiB here, is never freed. The growth stops only when
  the 512 MiB `maxSessionAudioBytes` limit refuses the next open with "Close and restart Alien
  Studio to release audio from older sessions". The first two opens also keep about one replaced
  document each (about 16 MiB, mostly 32 KiB note patterns per cell), and then that stops growing.
  This is consistent with the engine's three-slot Song snapshot mailbox, whose old snapshots share
  the document's patterns; it was not traced further.

Not measured: freeze and stems (measured in D19), source replacement, plugins and their state, malloc-based storage
(JUCE `HeapBlock`), the 32/64 build, and anything but this one synthetic project. A next step for
D is to release retained audio of a replaced project once the engine no longer refers to it.

## Increment D5: the audio of a replaced project is freed

No project format change; the supported limits stay 16 tracks and 32 scenes.

D4 found that each open over an open project kept the audio it replaced for the controller's
lifetime. `ProjectController::retained` exists because the engine holds raw pointers into decoded
audio, so nothing it might still read may be freed; with no way to know when it had stopped, the
controller kept everything until `maxSessionAudioBytes` (512 MiB) refused the next open.

What D5 changes:

- **The engine answers a release request.** `ToneEngine::audioReleaseRequest` / `audioReleaseDone`
  are a pair of counters. The callback reads the request before it takes anything from its
  mailboxes, so the block that sees a new number has adopted everything the controller published
  before asking: the new Song snapshot, Session launches and drum pads. After the drum pads are
  brought up to date it stops and clears what could still point into old audio (clip players and
  crossfade tails, every adopted slot's timeline lane, drum voices, the rack player), refreshes
  every slot's drum pads, and stores the same number in `audioReleaseDone`. A playing Song picks
  its lanes up again from the new snapshot. Nothing is allocated or freed on the audio thread.
- **The controller sets replaced audio aside.** After an open (or File > New) has put the new
  project, its history and its published Song in place, every clip that only `retained` still owns
  is moved to a waiting list, and the controller asks the engine to let go. Nothing else can hand
  such a clip out again: not the document, history, the clipboard, the rack caches or a running
  job. A clip with any other owner stays retained, as before; a drum slice source goes with its
  views when they are its only other owners.
- **Freed on the message thread once answered.** `releaseReplacedAudio()` (called by the app's
  timer and at the next open) frees the waiting list once `audioReleaseDone` has reached the
  request, and takes its bytes off the 512 MiB budget. With no device running nothing is freed,
  as before. It also waits while warped audio is being prepared, because the old Song can still be
  the published one then.

Tests (`MemoryPeakTests`):
- with no callback since the open, the replaced audio waits;
- one callback answers the request;
- then the audio is freed (its last `weak_ptr` expires), including a clip that was playing;
- a clip on the clipboard is not freed and still pastes;
- File > New frees the replaced audio too;
- on the full project, once settled, an open over an open project keeps nothing, and the audio
  budget does not shrink.

### Measurements

2026-11-21, Release, 16/32 (`MemoryPeakTests --report`), same project as D4:

| Step | D4: live after (MiB) | D5: live after (MiB) |
| --- | ---: | ---: |
| Open over itself | 86.0 | 71.3 |
| Open over itself, fourth time | 146.0 | 87.2 |
| Growth per open once settled | 14.6 (until 512 MiB refuses) | 0.0 |

Live memory now settles about 32 MiB above a single open: two replaced documents' note patterns,
consistent with the engine's three-slot Song snapshot mailbox, which keeps older snapshots until it
overwrites them. That is bounded and was not traced further (D6 traced and fixed it).

Not done: audio replaced by edits inside one session (removing or replacing a clip's audio) is still
kept, since undo can bring it back; rack sample caches and disk-stream sources are still kept for the
controller's or engine's lifetime; plugins were not part of the test.

## Increment D6: old Song and Channel Rack snapshots freed once the engine leaves them

No project format change; the supported limits stay 16 tracks and 32 scenes.

D5 left live memory about 32 MiB above a single open after repeated opens. Tracing it: the Song
mailbox (`ArrangementMailbox`) is a three-slot buffer, and a slot is only reassigned when a later
publish needs it. After the audio thread moves to a new snapshot, the snapshot it left and the one
before stay in the other two slots until two more publishes overwrite them. Each Song snapshot
shares every Session cell's note pattern with the document it came from, so after an open the two
replaced documents' patterns stayed alive: 16 MiB each on the D4 project (512 cells of 32 KiB). At
32/64 the same project shape would hold four times that. The Channel Rack mailbox had the same
structure.

The old rule was also only safe by delay: the slot holding the snapshot the audio thread had just
left could be overwritten by the second publish after it, with nothing checking that the block that
left it had finished.

What D6 changes:

- **One mailbox for both.** `RetiringMailbox<T>` (new, `src/RetiringMailbox.h`) is the same triple
  buffer with an explicit release rule; `ArrangementMailbox` keeps its validation on top, and
  `rack::SnapshotMailbox` wraps it.
- **The audio thread stamps what it leaves.** Every `consume()` (once per block) counts a visit; when
  it moves to a newer snapshot it stamps the old slot with that visit, before the exchange that
  publishes the move. It does nothing else: no allocation, no free, no lock.
- **Producers release only finished snapshots.** A snapshot may be freed once the audio thread never
  read it, or has begun a later visit than the one that left it: one audio thread runs blocks in
  order, so that block is over. A publish that needs the slot of an unfinished one moves it to a
  waiting list instead of overwriting it. `collect()` frees what is finished; producers call it on
  every publish, and `ProjectController::releaseReplacedAudio()` (the app's timer) calls it for both
  mailboxes, so an idle project lets go too.
- **The current snapshot is never touched.** The audio thread holds `front`; producers touch only the
  back slot and the middle slot when it is not marked new, which only a producer can change.

Tests:
- `ArrangementTests`: a snapshot the reader has just left is kept, also through a `collect()` in the
  same block; after the reader's next block it is freed and nothing else is held; the current
  snapshot is never freed; publishes that reuse a just-left snapshot's slot keep it until the
  reader's next block; superseded snapshots that were never read are freed by the publishing thread.
- `RackModelTests`: left snapshots are freed after the reader's next block; the existing concurrent
  producer/consumer check (40,000 publishes against a reading thread, no torn or empty snapshot) runs
  against the new mailbox.
- `MemoryPeakTests`: every open over an open project, once settled, holds what a single open holds
  (within 1 MiB), not only from the fourth open on.

### Measurements

2026-11-21, Release, 16/32 (`MemoryPeakTests --report`), same project as D4 and D5:

| Step | D5: live after (MiB) | D6: live after (MiB) |
| --- | ---: | ---: |
| Open into a new engine and controller | 55.3 | 55.3 |
| Open over itself | 71.3 | 55.4 |
| Open over itself, fourth time | 87.2 | 55.4 |
| Most kept by one open over an open project, once settled | 16 (first two opens), then 0.0 | 0.1 |

Peaks are unchanged (an open still builds the loaded project beside the open one: 86.7 MiB at its
peak here). The other D4 rows (build, save, undo/redo, export) are within 0.1 MiB of D5.

Not done: the per-slot mixer, synth and sampler objects were measured for this increment and are
small (`SynthEngine` 4.4 KiB, `DrumSampler` 2.3 KiB, `TrackMixer` 20 bytes, `SessionAudioPlayer`
120 bytes per slot, plus what they allocate when prepared), so reserving them with the slot would
save little; they stay fixed. Audio replaced by edits inside one session, rack sample caches,
disk-stream sources, plugins and the 32/64 build are as after D5.

## Increment D7: a refusal when track slots cannot be prepared

No project format change; the supported limits stay 16 tracks and 32 scenes.

Measurement gate 4 asks for an actionable refusal when resources cannot be prepared, never a silent
drop. Since D2 and D3, a track slot's stream voices and note state are allocated when a project first
uses the slot, on the control thread. If memory ran out there, `setActiveTracks` threw after the
document had already changed: the open or added track was half applied, and the exception reached
whatever had called it.

What D7 changes:

- **The engine prepares, then says whether it could.** `ToneEngine::prepareTracks(n)` reserves the
  slots below `n` and answers false if an allocation fails, keeping what it made; a slot counts as
  prepared (`preparedTracks()`) only when all of it exists, so a later call carries on. Nothing is
  freed. `setActiveTracks` uses it and, if it fails, publishes only the slots that exist, so the
  callback never processes a missing one.
- **Prepared before anything is committed.** An open prepares the loaded project's track count right
  after its existing checks, before it stops playback or replaces the document; `addTrack` (and with
  it the Command Engine's CreateTrack) prepares one more slot before it adds the track. On failure the
  status bar says what failed and how many tracks could be prepared ("Open failed: not enough memory
  for 8 tracks"; "Close other programs or open a project with fewer tracks"), and the open project, its
  history and the engine are as they were. Undo and redo only return to track counts that were
  prepared before, and prepared slots are never freed, so they need no check.
- **Export.** The WAV export's render engine reports "Not enough memory to prepare N tracks for the
  export" instead of throwing.
- **An open no longer creates launch mailboxes for unused slots.** Stopping playback before an open
  published a stop to every compiled slot, which created a launch mailbox (96 KiB) for slots the
  project never used, undoing part of D3 on every open. Slots without a mailbox never played, so they
  are now skipped.

Tests (`MemoryPeakTests`, whose allocator can now fail every allocation of one chosen size, here a
slot's note mailbox):
- the engine refuses to grow from 4 to 8 slots, keeps 4 prepared and published, still runs a block,
  and grows once memory is available;
- an open of an 8-track project is refused with the reason in the status bar and leaves the open
  4-track project (same track identity) and the engine's track count unchanged; the same open then
  succeeds;
- adding a ninth track is refused with a reason and the project keeps 8; it then succeeds;
- after an open of a 4-track project, only 4 slots have launch mailboxes (checked to fail without the
  fix).

Not tested: the export refusal (its render engine prepares four slots when it is built, so this
failure injection stops it earlier, in construction); running out of memory anywhere other than a
track slot, such as decoding audio or building the loaded document, which the loader already reports
as a failed open; plugins.

## Increment D8: the Channel Rack's hit queue reserved per channel

No project format change; the supported limits stay 16 tracks and 32 scenes.

Measuring what a new engine (10.9 MiB) still held after D7: the
per-slot mixer, synth, sampler and send objects that D3 listed as "still scaling with the compiled
maximum" are small (about 7 KiB a slot). The largest single object was the Channel Rack player's
pending-hit queue, the nudged, ratcheted and between-step hits waiting for their sample: room for
every one of the 64 rack channels' worst case (1,032 hits each, 72 bytes a hit), 4.5 MiB in every
engine, including each export's render engine, whatever the project used. When it was full, a hit
was silently dropped.

What D8 changes:

- **The queue is reserved a channel at a time.** `RackPlayer` keeps it as one 72.6 KiB chunk per
  reserved channel. `reserveChannels(n)` (control thread) makes the chunks below `n` and then
  publishes the count; it keeps what it made if memory runs out and never frees a chunk while the
  player lives. The callback adopts newly reserved chunks at the start of a block, without
  allocating, and the heap now indexes across chunks (same ordering: earliest first, ties in the
  order they were queued). A player made without a count reserves all 64, as before.
- **Reserved before a snapshot is published.** The engine's rack mailbox reserves the snapshot's
  channels before publishing it, so every caller (the controller, export, tests) gets room first.
  A new engine reserves the default rack's four channels.
- **An open is refused** if its rack channels cannot be reserved, like D7's track slots: "Open
  failed: not enough memory for N Channel Rack channels", with how many could be prepared; nothing
  changes. **An export** reports it instead of rendering. A **rack edit** that adds a channel has
  already happened when the snapshot is published, so it is not undone; the status bar says
  hits on channels past the reserved ones may not play.
- **Dropped hits are counted.** A hit the queue has no room for increments `droppedHits()`
  (`ToneEngine::droppedRackHits()`) rather than vanishing. With the queue reserved for every
  channel the bound is the same as before, so this only happens after a failed reservation. The
  count is not shown in the UI yet.

Tests:
- `RackEngineTests`: two plugin channels with 700 notes each inside one step queue 1,400 hits at
  once, past one channel's room, and every note-on comes out on its exact sample in order (checked to
  fail with a broken heap); with one channel reserved, 1,032 play and the other 368 are counted; after
  reserving a second channel all 1,400 play; the full-rack ratchet stress test drops nothing.
- `MemoryPeakTests`: a new engine reserves the default four channels and holds under 8 MiB;
  publishing a 12-channel rack reserves 12 and the next callback allocates nothing; an open of a
  10-channel project whose queue cannot be reserved is refused with the reason and leaves the open
  project as it was, then succeeds; a rack edit whose channel cannot be reserved still happens, says
  so, and the next edit reserves what was missing.

### Measurements

2026-11-22, Release, 16/32, offline:

| Engine heap (C++ `new`) | D7 | D8 |
| --- | ---: | ---: |
| After construction and `prepare(48 kHz)` (four tracks, four rack channels) | 10.9 MiB | 6.2 MiB |
| With every track slot reserved (`setActiveTracks(16)`) | 23.5 MiB (D3) | 19.2 MiB |

`MemoryPeakTests --report`: live memory with one engine, controller and the full project 59.3 ->
55.1 MiB; the export's peak above its starting point 23.6 -> 19.3 MiB (its render engine is smaller
by the same amount); open and reopen peaks 86.8 -> 82.5 MiB, and reopening still keeps nothing. A
project with all 64 rack channels holds the same queue as before. Callback p95 stayed in the same
range as D3 (16 Session rack occurrences 13.3 % at 64 frames), with zero callback allocations.

Not tested: the export refusal message, a real low-memory condition, the running app, and the 32/64 build locally (CI builds
it). The dropped-hit count is not surfaced in the UI.

## Increment D9: no lost note-offs for the Channel Rack's plugin instruments

No project format change; the supported limits stay 16 tracks and 32 scenes.

Gate 4 asks that notes are never silently dropped. Looking for what was still dropped after D8: the
notes the rack player gives its plugin instruments each block went through two fixed lists, and
both cut off whatever came last when full, note-offs included:

- the rack player's list for the block (1,024 notes, every channel together), and
- each channel's MIDI for its instrument in `PluginRuntime::processRackChannel` (the first 512).

One step can hold far more than that: a piano-roll pattern has up to 1,024 notes, and once the 64 rack
voices are busy every new plugin note steals one, which costs a note-off as well as a note-on. A
dense step therefore cut off note-offs, and the instrument kept those notes held: a stuck note.

What D9 changes:

- **The rack player keeps room for every note-off it owes.** It counts the plugin voices playing.
  Each one still needs a note-off. A plugin hit is played only if the block's list keeps room for its
  note-on, its own note-off and every note-off already owed. Otherwise it is not played and changes
  nothing, not even a choke. It is counted in `droppedHits()` with the hits a full pending queue
  could not keep (D8). With 64 voices the list can always hold all of their note-offs and as many
  new notes (checked at compile time), so stopping or muting always fits.
- **A channel's instrument takes the whole list.** The per-channel cap is now the rack player's list
  size (a compile-time check ties the two together), and each channel's MIDI storage is sized for it,
  plus the 16-channel panic and the 256 live events: 11.5 KiB a channel, down from 16 KiB.

Tests:
- `RackEngineTests`: 1,000 plugin notes on one tick play 512 notes and count 488 they had no room
  for. Every note that starts ends. Stopping in the middle of that block ends every note that was
  playing.
- `RackPluginInstrumentTests`: the same step through the engine reaches a test instrument with every
  note-off. No pitch is left held, the 488 are counted in `droppedRackHits()`, and nothing
  allocates.
- Both tests fail if the player stops keeping room, and the engine test fails if the old 512-note
  channel cap comes back.

Not tested: real VST3 instruments, the running app, and the 32/64 build locally (CI builds it).
Hits left unplayed are still not shown in the UI. The Session tracks' plugin MIDI (64 KiB per track,
not cut off by count) was not part of this increment.

## Increment D10: unplayed Channel Rack hits are reported

No project format change; the supported limits stay 16 tracks and 32 scenes.

D8 and D9 count the Channel Rack hits the engine has no room for, but the count was only readable in
code, so to the user they were still silently dropped (gate 4). D10 shows them:

- **The status bar.** The app's timer calls `ProjectController::reportDroppedRackHits()`. When the
  engine's count has grown it says "N Channel Rack hits were not played", and the tooltip explains
  why and what to do. It reports only hits new since the last report, at most once a second, so a
  long run of them does not flood the status bar.
- **Export and freeze.** Each render has its own engine. If it could not play some hits, the export
  summary ends with "WARNING: N Channel Rack hits were not played; the file is missing them". A
  freeze's status says the frozen audio is missing them.

Tests: `RackPluginInstrumentTests` (the dense block from D9):
- nothing is reported before any hit is dropped;
- the block's 488 unplayed hits are reported once, with the reason, and not repeated;
- 488 more from playing the step again wait until a second has passed and are then reported alone.

Not tested: the status bar in the running app, and the export and freeze warnings (they run on a
worker and are not covered by an automated test). The export warning is not shown when plugins also
failed during the render; that message takes its place.

## Increment D11: track-instrument MIDI bounded, counted and reported

No project format change; the supported limits stay 16 tracks and 32 scenes.

D9 left the MIDI for Song and Session track instruments out of scope. Each track's MIDI storage is
64 KiB, reserved once. Notes were capped at 4,095 a block: past that a note was dropped, and the next
block told every instrument to end its notes, so a dropped note-off could not leave one held. But:

- the dropped notes were not counted, so the user heard notes cut off with no reason given;
- live controller and pitch-bend messages had no cap, so a flood of them could outgrow the storage
  and make the audio thread allocate.

What D11 changes:

- **One limit for every event a track instrument is given.** `PluginRuntime::trackEventsPerBlock`
  (4,096) now covers notes, controllers and pitch bend alike, through one check (`roomFor`).
  - An event past the limit is dropped and counted (`droppedTrackEvents()`, or
    `ToneEngine::droppedTrackMidi()`), and the next block ends every note, as before.
  - A compile-time check makes sure the limit, its panics and some silences fit in the storage,
    so a flood never reallocates.
- **Reported with the Channel Rack's drops (D10).**
  - `ProjectController::reportDroppedRackHits()` is now `reportDroppedNotes()`. It says "N MIDI events
    for track instruments were not sent, and their notes were stopped", with its own tooltip reason,
    beside or instead of the Channel Rack line, still at most once a second.
  - An export's summary and a freeze's status name both kinds.

Tests:
- `PluginRuntimeTests`:
  - a block keeps exactly 4,096 events for a track's instrument;
  - a note-off, a controller and a pitch bend past the limit are counted, not kept;
  - the note whose note-off was dropped ends the next block;
  - the following block has room again;
  - nothing allocates.
- `RackPluginInstrumentTests`: five events past the limit are reported with the track reason and
  without the Channel Rack's; both kinds read together in one line.

Not tested: a Song arrangement that actually reaches 4,096 notes in one block for one track (it needs
stacked regions), the status bar in the running app, and the export and freeze warnings. The limit
is per track and per block, so it is reached only by very dense stacked material or a flood of live
MIDI.

## Increment D12: streamed audio that drops out or cannot be read is reported

No project format change; the supported limits stay 16 tracks and 32 scenes.

Long audio clips stream from disk. When a stream was not buffered in time, the player output silence
and counted an underrun for each silent sample. When a stream could not be read, the clip stopped and
a flag was set, but the next clip cleared it. Only export checked either one: it refuses a render that
hit one. During live playback, Session or Song, the user heard a gap or a missing clip with no reason
given (gate 4).

What D12 changes:

- **Failures are counted.** `SessionAudioPlayer::failureCount()` counts streams that could not be
  read, whether at launch or while playing. Queueing the next clip does not reset it. A stream that
  fails while playing now counts once as a failure; before, every silent sample after it counted as an
  underrun. `ToneEngine::sessionStreamFailures(track)` sums a track's player and crossfade-tail player.
  The audio thread only adds to an atomic.
- **Reported by track.** `ProjectController::reportStreamProblems()`, called by the app's timer, says
  "Streamed audio dropped out on track 1: the disk could not keep up" and/or "Streamed audio on
  track 3 could not be read, so it stopped". Each comes with its own tooltip (disk too slow; file
  moved, deleted or disconnected, and Search for missing audio). It lists only what is new since the
  last report, at most once a second. The timer shows D10/D11's dropped-note message first, then this
  one on a later tick, so neither hides the other.

Tests:
- `StreamedSessionPlaybackTests`:
  - a failed launch is one failure, not an underrun, and the count survives the next queue;
  - a stream that fails while playing is one failure, and its silence is not an underrun;
  - a stream whose disk stalls underruns without failing.
- `RackPluginInstrumentTests`: a real engine plays a Song with a stalled stream on track 1 and an
  unreadable one on track 3.
  - The engine counts the underruns and the single failure on the right tracks.
  - The status bar names both tracks with both reasons; more of the same waits a second, then only
    what is new is reported.

Not covered:
- a Song region whose stream arrives late and starts part-way in. That is by design, keeps time, and
  is not reported; reporting it would be noisy, since playing from the middle of a region always waits
  briefly.
- the running app and a real slow disk.

## Increment D13: plugin latency that puts tracks out of step is reported

No project format change; the supported limits stay 16 tracks and 32 scenes.

D1 lines every chain up behind the slowest one, with delay lines sized to the latency the plugins
report, up to `PluginRuntime::maxDelay` (96,000 samples). A plugin set whose latency is already past
that is refused when it loads. Two cases while playing were silent:

- **A plugin's latency grows.** Until the host's next poll grows the delay lines, the tracks are out
  of step and the callback counts a shortfall block (D1). Only an export looked at that count.
- **A chain's latency grows past 96,000 samples.** Each chain's latency is clamped to the limit, so
  the others wait 96,000 samples and that chain plays late by the rest. Nothing was counted at all.

What D13 changes:

- `PluginRuntime::reportedLatency(rack)` gives a chain's latency (a track, the master, a bus, a
  return, or a Channel Rack instrument) before the clamp. Bypassed, failed and frozen plugins add
  none, as for alignment.
- `PluginHost::latencyProblems()`, called by `poll()` on the app's timer when `onLatencyProblem` is
  set:
  - says once when new shortfall blocks were counted: "A plugin's latency grew while playing, so the
    tracks were out of step for a moment until they were lined up again";
  - names each chain past the limit once: "The plugins on track 2 report 120,000 samples of latency,
    more than the 96,000 that can be lined up, so track 2 plays 24,000 samples late. Bypass or remove
    a high-latency plugin there." It is named again only after it has come back within the limit.
- The app shows these in the status bar as warnings, not plugin failures: the plugins keep running.
- An export collects the same report after its render and adds a chain past the limit to its summary
  as a warning. (A shortfall during an export already fails it, as in D1.)

Nothing changes on the audio thread.

Tests (`PluginRuntimeTests`):
- a shortfall while playing is reported once, and a poll with nothing new reports nothing;
- a track whose two plugins report 60,000 samples each is named with its latency and how late it plays;
  the in-limit track and Channel Rack instrument are not;
- polling again does not repeat it; a Channel Rack instrument that then reports 100,000 samples is
  named on its own;
- bypassing one plugin brings the track back within the limit; past it again, it is named again;
  a frozen track is not named;
- without the callback, `poll()` leaves the report for an export to collect.

Mutation checks: with the "named once" guard removed, or the shortfall report disabled, the test fails.

Not covered: the status bar in the running app, the export summary and a real latent third-party
plugin (the test plugin reports the latency it is told to). Freezing a track does not collect the
report (D18 adds that).

## Increment D14: a replaced project's Channel Rack samples are freed

No project format change; the supported limits stay 16 tracks and 32 scenes.

D5 frees the audio of a project that an open or File > New replaces, once the engine has let go of
it. It left out the Channel Rack's caches, which were kept for the controller's lifetime:

- `rackAudio`, the decoded rack sample files by path;
- `rackSliceViews` and `retainedSliceViews`, the views sliced channels play;
- `rackKeyMaps`, the key maps channels with key zones play.

So each project opened with different rack samples left the last one's decoded audio in memory and
counted against the 512 MiB audio budget, until an open was refused. Reopening the same project freed
the whole file, but a sliced or key-zoned sample stayed, held by its old views and key map.

What D14 changes:

- **`forgetUnusedRackAudio()`.** After an open or File > New has published the new project and reset
  its history, the caches keep only what its channels use. A cache entry made from a file that is
  no longer the current decode goes too. Everything it lets go of is handed to the D5 release
  rather than freed on the spot, because the engine may still hold raw pointers to it.
- **The D5 release follows chains.** A clip is set aside when every reference to it comes from:
  - `retained`;
  - what the caches let go of;
  - another clip being set aside: a slice view's source, or a key map's zones.

  So a key map, its slice views and the file under them go together. Before, only a slice view's
  direct source was followed. Anything something else still owns, such as a copied cell, stays.

Nothing changes on the audio thread; freeing still waits for the engine's answer, as in D5.

Tests (`MemoryPeakTests`):
- A project whose 10-second rack sample is sliced into channels and put on key zones is reopened over
  itself three times. The audio budget counts the sample once, and live memory stays within 1 MiB.
- Opening a different project with a 1-second sample:
  - before a callback, the old sample waits;
  - after it, the budget counts only the new sample;
  - live memory falls by about the old sample's size;
  - the new sample stays loaded.
- File > New returns the budget to empty.

Mutation checks: the test fails when an open doesn't clear the caches, and when it clears them but
keeps the old slice views.

Not covered: the running app, and rack samples loaded or relinked inside one session and then
replaced by an edit. Undo can bring those back, so they stay until the next open, as Session audio
does in D5.

## Increment D15: Channel Rack instrument delay lines sized to latency

No project format change; the supported limits stay 16 tracks and 32 scenes.

Each Channel Rack plugin instrument waits for the slowest one, so all of them come out together. D1
left these per-instrument lines at full length: every loaded instrument held 96,001 stereo samples
(0.73 MiB), whatever latency it reported. That is up to 47 MiB with 64 instruments.

What D15 changes (`PluginRuntime`):

- **Sized like D1's stages.** Each loaded instrument's line is as long as the slowest rack
  instrument's latency, rounded up to whole 1,024-sample granules. With no latent instrument it holds
  one sample. A channel that never had an instrument holds no line.
- **Allocated off the callback.** `reserveAlignment` allocates a channel's storage and publishes it;
  the callback takes it at its next `begin()` and hands back the old one. That's the same handoff as
  D1, with no allocation, lock or free in the callback. It grows when an instrument is prepared and
  on the host's poll, and fits exactly on a restore, which frees the line of a channel whose
  instrument went.
- **New and empty for each instrument.** Preparing an instrument on a channel always publishes a new
  line, so nothing the previous instrument left in it plays.
- **Shortfalls.** A line too short for the delay asked of it (a latency that grew since the last
  poll) goes through the same `align()` as the other stages. The source stage is sized from the same
  latency and taken up in the same block, so it is short in exactly those blocks and already counts
  them in `alignmentShortfalls()`: an export still fails, as before.

`alignmentBytes()` includes these lines; `channelAlignmentCapacity(c)` reports one.

Tests (`PluginRuntimeTests`):
- two rack instruments without latency hold one-sample lines: under 4 KiB, where it was 1.5 MiB;
- the latency grows to 3,000 samples while playing:
  - the too-short line is counted once per block, with no callback allocation;
  - the poll grows both loaded lines to 3,072 and the empty channel gets none;
  - the next block takes them up without allocating;
  - a note on the faster instrument then comes out exactly 3,000 samples late;
- a newly loaded instrument's line plays nothing the old one left in it;
- a restore shrinks the lines back, including the line of a channel whose instrument was removed.

Mutation checks: the test fails when a new instrument keeps the old line, and when the lines are
full length again. Counting the channel line itself changes no count the test can see, as the
source stage counts the same blocks.

Not covered: the running app, a real latent third-party instrument, and an engine-wide heap figure
with rack instruments loaded (the capacity report loads none).

## Increment D16: audio no edit can bring back is freed during a session

No project format change; the supported limits stay 16 tracks and 32 scenes.

D5 frees audio only when an open or File > New replaces the project. Within a session, every clip
the controller had loaded stayed in `retained` and counted against the 512 MiB audio budget for as
long as the project was open, even once nothing could hand it out again. For example:

- an imported clip whose import was undone and whose redo step was then replaced by another edit;
- a deleted clip whose last undo step fell off the 200-step history;
- a freeze render after Unfreeze, once no undo step holds the frozen state;
- a recording take that was undone and recorded over;
- a Channel Rack sample's previous decode, after the file it names was decoded again in place (no
  undo step).

A long session could reach the budget and be refused more audio, though the project used far less.

What D16 changes:

- **`ProjectController::releaseUnreachableAudio()`**, called by the app's timer. At most once a
  second, and only while the transport is stopped and nothing is loading, recording or warping, it
  runs D5/D14's `setAsideRetainedAudio()` on its own. A clip is set aside when nothing but
  `retained` reaches it:
  - not the document;
  - not an undo or redo step;
  - not the clipboard or the Channel Rack caches;
  - not a Song snapshot or a running job.
- **A lighter engine release.** D5's release stops everything, so the callback answers it right
  after an open. That would cut off a performance if it ran after an ordinary edit. D16 adds
  `editedAudioRequest`/`editedAudioDone`:
  - The callback answers only in a block where the transport is stopped. While playing, the request
    waits.
  - It stops what could still point into audio: clip players and crossfade tails (already silent
    once stopped), Song lanes, drum-pad voices and Channel Rack sample voices.
  - It leaves synth notes played live alone.
  - The timer call after the answer frees the clips and gives their bytes back to the budget.

Nothing on the audio thread allocates, locks or frees. The callback only stops voices and stores a
number, as in D5.

Tests (`MemoryPeakTests`, a 2-second stereo clip at 48 kHz):
- audio in the document, or reachable by undo or redo, is not set aside;
- after an undone import's redo step is replaced, the clip is set aside:
  - not while playing;
  - not freed until the engine answers;
  - the engine doesn't answer while playing;
  - once a stopped callback answers, it is freed, live heap falls by its size and the budget is
    back where it started;
- a clip on the clipboard stays and still pastes;
- a deleted clip stays while its undo step exists, and is freed after 201 more edits push it off
  the history;
- a rack sample in use stays; once it is decoded again in place, the old decode is freed and the
  new one is what the channel plays.

Mutation checks: the test fails when the callback answers while playing, when no sweep runs, and
when clips are freed without waiting for the engine's answer. Stopping the Channel Rack player in
the lighter release isn't checked by a test, since nothing rings in it.

Not covered:
- **Freeze renders and recording takes** use the same `retained` list and the same sweep, but
  aren't exercised by this test.
- **A Channel Rack channel given a different file** keeps the old file's decode as before (D14).
  The cache is keyed by path, and undo can bring the old file back. (D17 frees it once no undo step
  can.)
- **The running app.** Freeing happens on the app's timer while stopped. A drum pad still ringing at
  that moment, or a Channel Rack sample auditioned from the keyboard, is cut off.

## Increment D17: a Channel Rack file switched away from is freed

No project format change; the supported limits stay 16 tracks and 32 scenes.

After D16, a Channel Rack channel given a different file (Load sample, a drop, a relink to another
file) still kept the old file's decode in `rackAudio` until the next open or File > New (D14). The
cache is keyed by path, and an undo can name the old path again, so it could not simply be dropped.
In a long session, each file auditioned on a channel stayed decoded and counted against the 512 MiB
audio budget.

What D17 changes:

- **`DocumentHistory::forEachDocument()`** visits every state an undo or redo can return to.
- **The D16 sweep forgets rack files no state names.** Before `setAsideRetainedAudio()`, the
  stopped-transport sweep collects the file of every channel in every history state and calls D14's
  `forgetUnusedRackAudio()` with that set, on top of the open document's files. A file no state
  names leaves the cache, with the slice views and key maps made from it, and D14's chain rule sets
  them aside together.
- Freeing still waits for D16's engine answer, which only comes in a stopped block.

An undo can therefore never land on a channel whose file has been forgotten: while any state names
the file it stays decoded, so the channel is never shown as offline because of the sweep.

Nothing changes on the audio thread.

Tests (`MemoryPeakTests`, after the D16 checks, a 1-second rack sample replaced by a 2-second one on
the same channel):
- both files are counted while the switch can be undone, and a sweep frees neither;
- undo plays the first file again (not offline), and a sweep then keeps it; redo plays the second;
- after 201 more edits push the switch off the history, a sweep frees the first file's bytes:
  - live memory falls by about its size;
  - the budget gets them back;
  - the channel still plays the second file, and the clipboard clip stays;
- a second sweep frees nothing more.

Not covered:
- the running app;
- a sliced or key-zoned channel switched to another file (the views and maps go by D14's rule,
  which `rackCacheTests` covers for an open, not for this sweep).

## Increment D18: a freeze collects its render's plugin report

No project format change; the supported limits stay 16 tracks and 32 scenes.

A freeze renders the track offline with its own engine and plugin host, then installs the result.
Unlike an export, it never asked that host what happened during the render:

- **A plugin that failed while rendering** was switched off (its fault contained, as always), so
  the frozen audio was missing its sound. The freeze still replaced the live track, said "Track
  frozen" and gave no sign of it.
- **A chain past the latency limit** (D13) plays late in the frozen audio too, with no warning.

What D18 changes:

- **`PluginHost::renderReport()`** collects, once the render has finished, the failures `poll()`
  reports and the D13 latency report. It leaves the host's own callbacks in place and doesn't call
  them; each failure and each chain past the limit is reported once, as by `poll()`.
- **`PluginHost::freezeOutcome(report, droppedNotes)`** decides what the freeze does:
  - a plugin failed: the freeze stops, the rendered file is deleted, the track is left as it was,
    and the status bar says "Freeze stopped: a plugin failed while the track was rendering ...
    Original track unchanged." with the plugin's report;
  - otherwise the track freezes, and the status bar adds a warning for notes the render had no
    room for (D10, D11, as before) and for a chain past the latency limit, on one line.
- The app's freeze job uses both on the message thread, before running the `FreezeTrack` command.

Nothing changes on the audio thread.

Tests:
- `PluginFaultTests`:
  - a healthy render reports nothing and freezes with no warning, or with the dropped-note warning;
  - a plugin that crashes during the render is named with its slot, and the freeze stops with
    "Original track unchanged";
  - the host's own problem callback stays set and is not called;
  - a second report doesn't repeat the failure.
- `PluginRuntimeTests`: a host whose chains are past the latency limit gives a render report that
  names track 2 and the Channel Rack instrument. The freeze installs with the warning on one line,
  the host's latency callback is untouched, and the next report doesn't repeat it.

Not covered: the running app's freeze job itself (it calls these two functions) and a real
third-party plugin failing during a freeze.

## Increment D19: peak memory during stem export and freeze

No project format change; the supported limits stay 16 tracks and 32 scenes.

Gate 1 asks for peak allocation during freeze and export. D4 measured a plain Song export, but
stem export and freeze were listed as not measured. `MemoryPeakTests` now measures both on the
same full project, the way the app runs them:

- **Stem export:** a copy of the project and Song, and a render engine of its own, with a file
  for every track and bus.
- **Freeze:** the same, rendering track 0 alone. Then decoding the render
  (`importSessionAudioClip`) and installing it with the `FreezeTrack` command.

2026-11-24, Release, 16/32 (`MemoryPeakTests --report`), same project as D4:

| Step | Live before (MiB) | Peak (MiB) | Peak above before (MiB) | Live after (MiB) |
| --- | ---: | ---: | ---: | ---: |
| Export the 8-bar Song (render engine of its own) | 58.0 | 77.3 | 19.3 | 58.0 |
| Export stems of the 8-bar Song (a file per track and bus) | 58.0 | 95.7 | 37.7 | 58.0 |
| Freeze one track: render it alone | 58.1 | 95.8 | 37.6 | 58.1 |
| Freeze one track: decode the render and install it | 58.1 | 64.5 | 6.4 | 64.2 |

New checks:
- a stem export writes a file for every track and returns its render engine and copies;
- a freeze render returns its render engine and copies;
- once installed, a freeze keeps only its frozen audio: 16 s of stereo float, 6.1 MiB, plus its
  undo step.

What this shows:
- **A freeze render costs as much as 16 stems** (37.6 vs 37.7 MiB above the open project), about
  18 MiB more than a plain export, though only one track plays. Both turn on the render's stem
  capture. `StemCapture::prepare()` sizes each of its 25 delay lines (16 tracks, the Channel
  Rack's direct bus and 8 group buses) to the full 96,000-sample maximum, about 0.73 MiB each:
  25 × 0.73 ≈ 18.3 MiB, needed even when no plugin reports any latency. Sizing them to the latency
  the render actually has, as D1 and D15 did for the live engine, is a next step.
- **Decoding and installing the freeze costs little more than the frozen audio itself** (6.4 MiB
  at the peak, 6.1 MiB kept).

**A freeze with nowhere to put its audio is refused before it renders.** Measuring the freeze found
that, on a track whose every cell holds a clip in a Session at its scene limit, `freezeRefusal()`
said yes. The app rendered the whole track and only then failed at install with "The Session has
reached its scene limit." Now:
- `freeze_edit::freeCell()` finds the cell that takes the frozen audio (the same search `install()`
  used);
- `freezeRefusal()` refuses when there is no such cell and no room for another scene: "The Session
  is at its scene limit and this track has no empty cell for the frozen audio. Clear an unused cell
  on this track or delete a scene, then freeze."

The test checks the refusal on the full project, deletes the last scene, and checks that the
freeze then goes ahead.

Mutation check: with the new refusal disabled, the test fails.

Nothing changes on the audio thread.

Not measured: plugins in the render, the 32/64 build, and malloc-based storage, as in D4. Not
covered: the refusal in the running app.

## Increment D20: stem and freeze capture delay lines sized to latency

No project format change; the supported limits stay 16 tracks and 32 scenes.

A stem export or a freeze renders on its own engine with a `StemCapture`, which keeps each track,
the rack's direct bus and each group bus in its own buffer. Tracks wait for the bus and return
stages they skip, and group buses wait for the returns, so every file lines up. D19 measured that
these 25 lines were always full length: 96,001 stereo samples each, 18.3 MiB per render, even when
no plugin has any latency. That made a one-track freeze peak as high as a full stem export.

What D20 changes (`StemCapture`, `ToneEngine::prepare`, `exportArrangementWav`):

- **Sized to this render.** `prepare(plugins)` runs after the plugins are prepared. It sizes the
  dry lines to the bus plus return latency and the group-bus lines to the return latency, rounded up
  to D1's 1,024-sample granules. A render with no latent bus or return plugin holds 200 bytes of
  capture delay audio. The lines are still allocated before the render, never on the callback.
- **Shortfalls fail the render.** A line asked for more delay than it holds (a plugin whose latency
  grew after the capture was prepared) delays as much as it can and counts a shortfall. The export
  or freeze then stops without publishing, with the same message as D1's alignment stages.

Tests (`FlexibleReturnTests`):
- a 3-sample latent return lines its stems up as before, with each capture line one granule long;
- a capture with no latency holds under 1 KiB of delay audio (was 18.3 MiB);
- a capture prepared for less latency than the return reports counts a shortfall.

Not covered: the running app; a real latent third-party plugin; a peak-memory figure for a freeze
after this change (D19's measurement is in its own pull request); and the export-level refusal,
since no test plugin changes its latency in the middle of a render.

## Increment D21: unchanged plugin states shared across undo steps

No project format change; the supported limits stay 16 tracks and 32 scenes.

Gate 1 left plugins and their state unmeasured. The document keeps each mixer plugin's saved state
(track, master, bus and return racks) as base64 text, and `DocumentHistory` keeps up to 200 full
copies of the document. A `juce::String` copy shares its text, so those copies would cost almost
nothing, except that `PluginHost::capture` always stored a freshly encoded string. Every time the
plugin states were copied into the document (before a structural edit, on save and on autosave once
something changed), every plugin got a new buffer, including the ones that had not changed. Each new
undo step then held its own copy of every plugin's state. With ten plugins of 1 MiB state each, that
is about 13 MiB per step, and the 200-step history could hold gigabytes.

What D21 changes (`PluginHost::capture`): a state that encodes to the text the document already
holds keeps that string, so the document, its undo steps and the autosave copy share one buffer. A
state that changed still gets a new one, which undo needs. Channel Rack plugin instruments already
kept an unchanged state (`rack::Project::setPluginState`).

Tests (`PluginFaultTests`):
- one effect with a 1 MiB state and one with a 64 KiB state, snapshotted 200 times and kept like
  history steps, with the smaller one changing every 50 snapshots;
- the 1 MiB state is one shared buffer across all 200 snapshots, and the changing one has one per
  change (four);
- the snapshots hold 1.7 MiB of plugin state. Before the fix they held 283 MiB.

Mutation check: with the fresh string always stored again, both sharing checks fail and the
snapshots hold 283 MiB.

Not covered: the running app; real third-party plugins (a plugin that writes a different state each
time it is asked, for example one that includes a timestamp, is still copied every time); and the
encoding work itself, which still runs for every plugin on each snapshot.

## Increment D22: callback cost of loaded tracks, sends, audio clips and plugins

No project format change and no engine change; the supported limits stay 16 tracks and 32 scenes.

Measurement gate 2 asks for callback time with notes, audio, sends/returns and plugins at several
buffer sizes, and gate 3 for loaded versus active track costs. The capacity report
(`RackIntegrationTests --capacity-report`, also run by the Windows CI capacity job for 16/32 and
32/64) only timed transport, Session MIDI and rack workloads. D22 adds four rows at 64, 256 and
1,024 frames:

- **1 Session MIDI track playing** among all tracks in use: loaded versus playing.
- **16 Session MIDI tracks, sends to 4 returns**: each playing track sends 0.5 to returns A to D.
- **16 Session audio clips**: one shared, decoded 8 s mono clip launched on every track (no
  streaming, so no disk reads).
- **16 Session MIDI tracks, stock EQ + compressor**: both stock effects on every playing track's
  FX rack, prepared before timing.

The 32/64 build adds the playing, audio and plugin rows for every track. Each row now also checks
that every launched Session clip is still playing at the end and that no plugin failed, so a row
measures what it names. As before, a row fails if its callbacks allocate or produce non-finite
output; timing has no pass threshold.

### Measurements

2026-11-25, Intel Core Ultra 9 288V (8 logical processors, 32 GB), Windows 11, Release, 16/32,
offline (no device), one run. p50 microseconds per callback, with the p95 share of the block's
time budget in brackets:

| Workload, 16 tracks in use | 64 frames | 256 frames | 1,024 frames |
| --- | ---: | ---: | ---: |
| Transport only, 1 track in use | 16.0 (1.3 %) | 58.8 (1.4 %) | 230 (1.4 %) |
| Transport only, nothing playing | 85.3 (7.7 %) | 335 (8.7 %) | 1,352 (7.5 %) |
| 1 Session MIDI track playing | 88.8 (8.3 %) | 339 (8.1 %) | 1,399 (7.9 %) |
| 16 Session MIDI tracks | 125 (13.7 %) | 475 (12.8 %) | 1,802 (10.8 %) |
| 16 Session MIDI tracks, sends to 4 returns | 121 (12.9 %) | 461 (10.9 %) | 1,918 (11.5 %) |
| 16 Session audio clips | 89.6 (11.2 %) | 357 (9.0 %) | 1,401 (7.7 %) |
| 16 Session MIDI tracks, stock EQ + compressor | 142 (13.4 %) | 561 (12.9 %) | 2,323 (14.1 %) |

Every row made zero callback allocations.

What this shows:

- **A loaded track that plays nothing costs more than making it play.** Going from 1 to 16 tracks
  in use with nothing playing adds about 4.6 us per 64-frame block per track. Making all 16 play a
  three-note chord then adds only about 2.5 us per track. So the cost of a larger track limit is
  mostly the per-track work done for silent tracks (their mixer strips, synth and sampler passes),
  not the notes. Skipping that work for silent tracks is the obvious next step for D.
- **Sends cost nothing measurable here.** The four default returns already run with nothing
  routed to them; sending to them stays within run-to-run noise.
- **In-memory audio clips are cheap.** Sixteen playing clips cost about the same as sixteen silent
  tracks.
- **Two stock effects per track add 13 % at 64 frames and 29 % at 1,024 frames** over the same MIDI
  load.

Not covered: a physical audio device, buffer sizes chosen by a driver, third-party plugins,
streamed (disk) audio, more than one run, and the 32/64 build on this machine (the CI job runs it).
A single CPU percentage is still not a track-count guarantee (gate 2).

## Increment D23: less callback work for silent tracks

No project format change; the supported limits stay 16 tracks and 32 scenes. The rendered audio is
unchanged (shown below).

D22 measured that a loaded track playing nothing cost more per block than making it play. To find
where, each piece of per-track callback work was switched off in turn in a temporary build (not
committed) and the 16-track idle row timed. Most of it was one loop:

- **`DrumSampler::nextSample`** asked all 16 of its voices' players for a sample, every sample, on
  every track, even when no drum was playing. An idle player returns silence at once, so the cost
  was the calls themselves: about half of a silent track's time. Idle voices are now skipped.
- **The Session/Song audio lane** worked out its clip's fade and crossfade gains every sample even
  when the track had no clip or crossfade tail playing. Such a track now just writes silence.
- **The mix loop** read all 26 of each track's atomic controls again for every sample, and looked
  through every automation lane for every track. It now uses the copy the block already reads once
  (the same values the fader and sends were set from), and only tracks that have an enabled
  automation lane look through the lanes. This made no measurable difference on its own.

### Same audio

The capacity report now prints each row's output energy (the sum of squared output samples over the
measured blocks) exactly, and has a new row with 16 Session drum tracks (four pads a beat apart,
hits a quarter second long, so voices overlap). The report was run with the engine and drum sampler
from before and after this change and the same report code: all 33 rows render the same energy to
every printed digit. The full test suite, which includes exact live-versus-export comparisons,
passes unchanged.

### Measurements

Same machine as D22 (Intel Core Ultra 9 288V), Release, 16/32, offline, one run each. p50
microseconds per callback, D22 then D23:

| Workload, 16 tracks in use | 64 frames | 256 frames | 1,024 frames |
| --- | ---: | ---: | ---: |
| Nothing playing | 85.3 → 51.3 | 335 → 191 | 1,352 → 763 |
| 1 Session MIDI track playing | 88.8 → 53.4 | 339 → 198 | 1,399 → 814 |
| 16 Session MIDI tracks | 125 → 78.1 | 475 → 296 | 1,802 → 1,214 |
| 16 Session MIDI tracks, sends to 4 returns | 121 → 88.3 | 461 → 348 | 1,918 → 1,443 |
| 16 Session audio clips | 89.6 → 56.0 | 357 → 229 | 1,401 → 867 |
| 16 Session MIDI tracks, stock EQ + compressor | 142 → 108 | 561 → 411 | 2,323 → 1,667 |
| 16 Session rack occurrences | 169 → 126 | 706 → 501 | 2,650 → 2,210 |

A silent loaded track now costs about 2.3 us per 64-frame block (was 4.6 us); 16 silent tracks
use 4.6 % of the 64-frame budget at p95 (was 7.7 %). Every row still makes zero callback
allocations. Timings on this laptop vary by 10 to 30 % between runs; the idle rows were steady
across the three runs made for this change.

What a silent track still costs: its synth's voice check, the rack and instrument passes, its
mixer strip, sends, peak meter and alignment delay. No single one stood out in the switch-off runs.

Not covered: a physical device, the 32/64 build on this machine, and more than single runs.

## Increment D24: repeated measurement of 16 versus 32 tracks in use

No project format change; the supported limits stay 16 tracks and 32 scenes. Test and
measurement only: nothing in the app changes.

C3 measured the 32/64 build once and found that with all 32 tracks in use the callback cost 1.9
to 3.3 times the 16-track cost, more than linear. It left "a repeated, controlled measurement" to
D. This increment makes that measurement.

**The capacity report can now repeat itself.** `RackIntegrationTests --capacity-report --repeat N`
(N from 1 to 50) measures every row N times and adds two tables:
- the median over rounds of each round's p50 and p95, with their range;
- in a build above 16 tracks, each workload at 16 tracks and at all of them, side by side, with
  the ratio and the cost of each added track.

The rounds are interleaved across rows, forward on even rounds and backward on odd ones, so
drift during a run falls on every row alike. Every round of a row must render exactly the same
output energy (the engine is deterministic), as well as make no callback allocations. Without
`--repeat` the report prints what it did before. RackIntegrationTests checks the median, the
round order and the argument parsing. Mutation check: with every round run forward, the test
fails.

### Measurements

2026-11-25, Intel Core Ultra 9 288V, 32 GB, Windows 11 x64, Release, offline, five rounds each,
built on D23. Median p50 microseconds per callback, 32/64 build:

| Workload | Block frames | 16 tracks in use | 32 tracks in use | Ratio | us per added track |
| --- | ---: | ---: | ---: | ---: | ---: |
| Transport, no clips | 64 | 70.0 | 128.9 | 1.84 | 3.7 |
| Transport, no clips | 1,024 | 1,048 | 1,908 | 1.82 | 53.8 |
| One MIDI track playing | 64 | 75.6 | 134.3 | 1.78 | 3.7 |
| Every track plays MIDI | 64 | 122.5 | 232.6 | 1.90 | 6.9 |
| Every track plays MIDI | 1,024 | 1,865 | 3,578 | 1.92 | 107.0 |
| Every track plays an audio clip | 64 | 78.6 | 142.5 | 1.81 | 4.0 |
| A rack occurrence on every track | 64 | 198.2 | 299.3 | 1.51 | 6.3 |
| Every track plays MIDI through a stock EQ and compressor | 64 | 173.3 | 338.1 | 1.95 | 10.3 |
| Every track plays MIDI through a stock EQ and compressor | 1,024 | 2,616 | 5,074 | 1.94 | 153.6 |

- **The cost grows linearly, not faster.** Doubling the tracks in use multiplies the cost by 1.5
  to 1.95, never by more than 2, at every block size and workload. A silent track added beyond
  16 costs 3.7 us per 64-frame block; from 1 to 16 tracks the same build costs 3.4 us per track.
  C3's "more than linear" came from single runs before D1 to D23.
- **Rack occurrences scale best** (1.5), because the tracks share one rack's work.
- **The busiest 32-track row**, every track playing MIDI through two stock effects, uses 30 % of
  the 64-frame budget and 32 % of the 1,024-frame budget at p95. Every row made zero callback
  allocations and rendered identical audio in every round.
- **The 16-track rows cost about the same in both builds** (p50 within 3 %, 7 % for the idle
  64-frame row), as C1 intended.
- **Single runs on this laptop are not reliable.** In the 32/64 run, the rows measured first had
  one round 25 to 30 % faster than their other four, which looks like the processor's short boost
  running out; the 16/32 run, started straight after a build, had no such round. So a single run
  partly measures how warm the machine was. D23's 51 us for 16 idle tracks at 64 frames was likely
  such a run; here the median is 70 to 75 us, with D23's change in both builds.
- **At 1,024 frames, rows where every track plays MIDI have a p95 33 to 50 % above their p50**, in
  every round (16 tracks: 1,865 against 2,692 us), in both builds, with sends and with effects.
  Other rows and block sizes do not show it. It is repeatable, not noise; the cause is not
  explained yet.
- Engine heap with every slot reserved: 19.2 MiB for 16 tracks (16/32 build), 36.9 MiB for 32
  (32/64 build).

What this does not show: a physical device, dense note loads, plugins other than the stock EQ and
compressor, and the 64-track profile. It is not a supported-limit guarantee; raising the limit
is E.

Reproduce, on each build directory:

```powershell
cmake -S . -B build-32x64 -A x64 -DALIEN_SESSION_TRACKS=32 -DALIEN_SESSION_SCENES=64
cmake --build build-32x64 --config Release --target RackIntegrationTests --parallel 2
build-32x64/Release/RackIntegrationTests.exe --capacity-report --repeat 5
```

## Increment D25: synth voices skip pitch maths when nothing bends them

No project format change; the supported limits stay 16 tracks and 32 scenes. The rendered audio is
unchanged.

D24 found that, at 1,024 frames, rows where every track plays MIDI had a p95 33 to 50 % above their
p50, and left it unexplained. Timing every block of the 16-track MIDI row showed where: the slow
blocks come in bursts of five or six right after the test chord's loop restarts (every two seconds),
where the old chord's voices are still releasing as the new ones start. The 64- and 256-frame rows
never reach a restart in their measured blocks, which is why only 1,024 frames showed it.

While reading the voice loop for that, a cost every playing voice pays turned up:

- **`SynthEngine::nextSample`** worked out each voice's pitch-bend and vibrato factor with a
  `std::sin` and a `std::exp2` for every sample, even with the pitch wheel centred and no
  modulation, when the factor is exactly 1. It now skips both in that case and uses the voice's
  own increment, which is the same number. The Session track synth and the Channel Rack's synth
  channels both use it.

### Same audio

The capacity report run with the old and new synth renders the same output energy on all 33 rows,
to every printed digit. `SynthEngineTests` adds checks that a wheel set to centre with zero
modulation sounds exactly like controls never touched, that modulation alone still moves the
pitch, and that a wheel bent and returned to centre plays in tune. Mutation check: with the
shortcut ignoring modulation, the test fails.

### Measurements

Same machine as D24, Release, 16/32, offline. The old and new builds were run alternately, three
times each, three rounds per run (`--repeat 3`), so the machine's warmth fell on both alike; the
table gives the median of the three runs. Rows the change cannot affect (transport only, audio
clips, drums) moved by 2 % or less at p50 apart from two small ones (1 track idle +7 %, drums at 64
frames +5 %).

| Workload, 16 tracks | Block frames | p50 us, before | p50 us, D25 | p95 us, before | p95 us, D25 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Every track plays MIDI | 64 | 115.8 | 89.4 (-23 %) | 125.7 | 98.0 (-22 %) |
| Every track plays MIDI | 1,024 | 1,756 | 1,339 (-24 %) | 2,608 | 1,808 (-31 %) |
| Sends to 4 returns | 1,024 | 2,094 | 1,690 (-19 %) | 2,968 | 2,142 (-28 %) |
| Stock EQ + compressor | 1,024 | 2,578 | 2,171 (-16 %) | 3,446 | 2,615 (-24 %) |
| A rack occurrence on every track | 64 | 189.4 | 153.0 (-19 %) | 199.3 | 163.9 (-18 %) |
| One MIDI track playing | 64 | 71.6 | 70.1 (-2 %) | 74.1 | 71.8 (-3 %) |

At 1,024 frames the 16-track MIDI row's p95 is now 35 % above its p50 (was 49 %): the bursts at
each loop restart remain, smaller, because every voice in them costs less. They are the workload's
shape (two chords sounding at once for a moment), not a fault.

Not covered: a physical device, a voice with the wheel or modulation in use (which takes the old
path unchanged), and the 32/64 build.

## Increment D26: the synth visits only the voices a note can be sounding in

No project format change; the supported limits stay 16 tracks and 32 scenes. The rendered audio is
unchanged.

After D25, a rack occurrence was still the most expensive thing a track could hold (16 of them:
153 us per 64-frame block), and D23 had left "its synth's voice check" on the list of what a silent
track still costs. Both come from the same loop:

- **`SynthEngine`** has 16 voices and, for every sample, walked all 16 to render the sounding ones.
  The Channel Rack gives each of its notes a synth of its own, which only ever holds that one note,
  and then asked the synth, again for every sample, how many voices were sounding (another walk of
  all 16) to know when the note had ended. Every Session track's synth did the first walk too, even
  with nothing playing.
- The synth now keeps `span`: every voice from that index on is idle. A note-on raises it to just
  past the voice it takes, a full reset clears it, and each sample shrinks it past voices that have
  finished. Rendering, the sounding count and the note check stop at `span`, so a rack note visits
  one voice instead of 16, twice, and an idle track's synth visits none. Voices are still summed in
  the same order, so the output is the same to the last bit.

### Same audio

The capacity report run with the old and new synth renders the same output energy on all 33 rows,
to every printed digit, with zero callback allocations. `SynthEngineTests` adds checks that a note
held above notes that have finished is still sounding and counted, that a new note reuses a freed
slot below it, that a reset starts from nothing and that a per-channel reset silences its voices.
Mutation check: with the span shrunk by looking at the first voice instead of the last, the test
fails.

### Measurements

Same machine as D24, Release, 16/32, offline. The old and new builds were run alternately, three
times each, three rounds per run (`--repeat 3`); the table gives the median of the three runs. One
more pair run in the opposite order (new first) showed the same changes, within a few percent.

| Workload, 16 tracks | Block frames | p50 us, before | p50 us, D26 | p95 us, before | p95 us, D26 |
| --- | ---: | ---: | ---: | ---: | ---: |
| A rack occurrence on every track | 64 | 169.4 | 124.5 (-27 %) | 194.2 | 140.9 (-27 %) |
| A rack occurrence on every track | 1,024 | 2,599 | 1,856 (-29 %) | 2,929 | 2,220 (-24 %) |
| 4 Song rack occurrences | 64 | 95.8 | 76.8 (-20 %) | 110.7 | 86.9 (-21 %) |
| Transport, no clips | 64 | 75.7 | 63.0 (-17 %) | 87.0 | 70.0 (-20 %) |
| Every track plays an audio clip | 64 | 86.1 | 70.1 (-19 %) | 104.8 | 83.7 (-20 %) |
| Every track plays drums | 64 | 80.0 | 64.1 (-20 %) | 92.4 | 72.3 (-22 %) |
| Every track plays MIDI | 64 | 103.5 | 93.0 (-10 %) | 122.6 | 109.5 (-11 %) |
| Every track plays MIDI through a stock EQ and compressor | 64 | 153.7 | 155.7 (+1 %) | 187.1 | 180.4 (-4 %) |

- **Every row that holds a track's synth without many notes in it gets cheaper**, idle ones
  included: a silent loaded track now costs about 3.0 us per 64-frame block in these runs (was 3.7; the 1 and 16 idle-track rows, divided by 15).
- **The rows that play a chord on every track gain least** (-10 %, and about nothing with two stock
  effects), because those synths already had three of their voices sounding and the effects
  dominate.
- Two p95 figures went up in one run (1 rack occurrence at 256 and 1,024 frames, +5 and +7 %; EQ
  and compressor at 256 frames, +36 %) with their p50 down; the opposite-order pair did not repeat
  them, so they read as single slow rounds, not a cost.

Not covered: a physical device, the 32/64 build, and plugin instruments in the rack (which never
used the built-in synth).

## Increment D27: alignment lines with nothing to delay, and empty group buses

No project format change; the supported limits stay 16 tracks and 32 scenes. The rendered audio is
unchanged.

D23 found no single cost that stood out for a silent track. This time the callback was timed phase
by phase, with temporary timers that are not part of the change. With one silent track the stages
after the tracks (group buses, returns, master) took about 125 ns per sample, about as long as all
the rest together, and the Channel Rack pass about 40 ns with nothing playing in it. Both came
mostly from the plugin alignment delay lines (D1):

- **`PluginRuntime::Delay::process`** delayed every line, every sample, with two integer divisions
  to wrap its ring, even when the delay asked for was 0 (no latent plugin anywhere, the usual case),
  where it gives back exactly what it was given. That runs for each track and `live` (17 lines), for
  the Channel Rack's channels, the 8 group buses, the sends and the direct mix (13 lines) and the
  returns (5 lines). A zero delay now leaves the block as it is and only copies the newest samples
  into the ring, which leaves the ring exactly as the loop would, so a delay asked for later still
  reads the right past. A real delay wraps the ring with a compare instead of the divisions; the
  positions read and written are the same.
- **`ToneEngine::mixBuses`** ran each of the 8 group buses' strips, sidechain keys, meters and
  master sums sample by sample, even for buses nothing is routed to. A bus whose block is all zeros
  after its FX and alignment, and whose fader has finished gliding, is now skipped: its sidechain
  key is filled with silence and its meter reads 0, as the loop would have left them. A bus whose
  fader is still gliding, or a stem export or freeze, takes the full path.

### Same audio

The capacity report run with the old and new code renders the same output energy on all 33 rows, to
every printed digit, with zero callback allocations. `PluginRuntimeTests` adds a track that waits
for a latent plugin, then has nothing to wait for, then waits again: every output sample is checked,
and the first delayed samples after the zero-delay blocks must be the ones played just before.
`GroupBusTests` adds an emptied bus that meters silence, a bus fader moved while the bus is silent
that has finished gliding when the bus is heard again, and a fader moved while it plays that still
glides. Mutation checks: with a zero delay not keeping its newest samples, or with a bus skipped
while its fader is gliding, the tests fail.

### Measurements

Same machine as D24, Release, 16/32, offline. The old and new builds were run alternately, three
times each, three rounds per run (`--repeat 3`); the table gives the median of the three runs. One
more pair run in the opposite order (new first) agreed within a few percent on every row except the
drum rows at 256 and 1,024 frames (-54 % one way, -31 % the other), so only the 64-frame drum
figure is given.

| Workload, 16 tracks unless stated | Block frames | p50 us, before | p50 us, D27 | p95 us, before | p95 us, D27 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Transport, no clips, 1 track | 64 | 17.3 | 9.0 (-48 %) | 18.4 | 9.5 (-48 %) |
| Transport, no clips | 64 | 59.0 | 40.8 (-31 %) | 66.5 | 45.1 (-32 %) |
| Transport, no clips | 1,024 | 863 | 581 (-33 %) | 915 | 620 (-32 %) |
| Every track plays MIDI | 64 | 85.0 | 71.0 (-16 %) | 101.7 | 81.3 (-20 %) |
| Every track plays an audio clip | 64 | 63.9 | 47.9 (-25 %) | 67.2 | 52.8 (-21 %) |
| Every track plays drums | 64 | 64.6 | 45.1 (-30 %) | 70.4 | 49.8 (-29 %) |
| A rack occurrence on every track | 64 | 113.0 | 98.9 (-12 %) | 127.8 | 109.8 (-14 %) |
| Every track plays MIDI through a stock EQ and compressor | 64 | 144.0 | 114.8 (-20 %) | 163.9 | 126.4 (-23 %) |

- **The fixed cost of a block about halves**: one silent track now costs 9.0 us per 64-frame block
  instead of 17.3, and the busiest 16-track row 114.8 us (9 % of the 64-frame budget at p95).
- **A silent loaded track costs about 2.1 us per 64-frame block** (was 2.8; the 1 and 16 idle-track
  rows, divided by 15). What is left is mostly the per-sample loop over the tracks (instrument,
  drum sampler and clip lanes, about 16 ns per track and sample) and the mixer strip loop.
- The stock EQ and compressor row gained 20 % in one order and 13 % in the other.

Not covered: a physical device, the 32/64 build, latent third-party plugins (a real delay takes the
compare-instead-of-divide path, covered by the existing delay tests but not timed), and a project
that routes tracks to group buses (the skip only applies to empty buses).

## Increment D28: the drum sampler visits only voices that can be playing

No project format change; the supported limits stay 16 tracks and 32 scenes. The rendered audio is
unchanged.

D27 left the per-sample loop over the tracks as most of what a silent track costs. Most of that
loop was each track's drum sampler, whatever the track's instrument:

- **`DrumSampler::nextSample`** checked all 16 of its voices every sample to find the playing ones.
  Each voice holds a whole audio player, so 16 tracks touched about 40 KB of voice state per sample
  even with no drum playing anywhere. The sampler now keeps `span`, as the synth does since D26:
  every voice from that index on is idle. A hit raises it to just past the voice it takes, and each
  sample shrinks it past voices that have finished or were stopped (a stop, a choke, a pad's sample
  replaced or removed, a device restart). A track that plays no drums visits no voice. Playing
  voices are summed in the same order as before.
- **A track's clip lane** was written with zeros, sample by sample, while no clip or crossfade tail
  played on it. The lane is cleared at the start of each block, so it is now left as it is; a lane
  nothing was written to is also skipped when it is added to its track.

### Same audio

The capacity report run with the old and new code renders the same output energy on all 33 rows,
with zero callback allocations. `DrumSamplerTests` adds a long hit held above a short one that has
finished (it still sounds and is still visited), a new hit that reuses the freed slot below, and
checks that no voice is visited once every hit has finished, after a stop, or after its pad's
sample is removed. Mutation check: shrinking the span by testing the first voice instead of the
last makes the test fail ("a hit held above a finished one sounds").

### Measurements

Same machine and method as D27 (old and new builds alternated, three runs each, `--repeat 3`;
median of the three runs). The machine ran faster than during D27, so the "before" figures here are
lower than D27's "after" ones; compare the columns of this table only. One more pair run in the
opposite order (new first) gave the same direction on every 64-frame row, with larger gains on some
(for example 16 MIDI tracks -23 %, 4 Song rack occurrences -28 %).

| Workload, 16 tracks unless stated | Block frames | p50 us, before | p50 us, D28 | p95 us, before | p95 us, D28 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Transport, no clips, 1 track | 64 | 9.5 | 8.4 (-12 %) | 9.9 | 8.8 (-11 %) |
| Transport, no clips | 64 | 48.8 | 30.3 (-38 %) | 51.3 | 32.5 (-37 %) |
| Transport, no clips | 1,024 | 670 | 395 (-41 %) | 797 | 417 (-48 %) |
| One rack occurrence | 64 | 52.8 | 33.8 (-36 %) | 61.3 | 35.5 (-42 %) |
| A rack occurrence on every track | 64 | 99.2 | 78.5 (-21 %) | 107.8 | 86.5 (-20 %) |
| One track plays MIDI | 64 | 39.7 | 30.7 (-23 %) | 45.3 | 32.1 (-29 %) |
| Every track plays MIDI | 64 | 58.2 | 52.2 (-10 %) | 78.1 | 63.2 (-19 %) |
| Every track plays an audio clip | 64 | 47.2 | 38.5 (-18 %) | 51.8 | 43.8 (-15 %) |
| Every track plays drums | 64 | 40.8 | 36.2 (-11 %) | 46.0 | 39.5 (-14 %) |
| Every track plays MIDI through a stock EQ and compressor | 64 | 105.0 | 95.9 (-9 %) | 128.6 | 109.2 (-15 %) |

- **A silent loaded track now costs about 1.5 us per 64-frame block** (was 2.6 in this run; the 1
  and 16 idle-track rows, divided by 15).
- The sends-to-4-returns row's p95 at 64 frames rose 2 % in one order while its p50 fell 6 %; the
  reverse pair showed it 17 % faster.

Not covered: a physical device, the 32/64 build, and drum kits with more than a few voices sounding
at once (the span then covers up to all 16 voices, as before).

## Increment D29: silent tracks are left out of the mixer's sample loop

No project format change; the supported limits stay 16 tracks and 32 scenes. The rendered audio is
unchanged.

After D28 most of what a silent track still cost was its mixer strip: every sample, each track's
fader and pan, post-fader sidechain key, meter, bus or master sum and send check ran even when the
track's block was all zeros. Before that loop, each track is now checked once per block. A track is
left out of it when all of these hold:

- its block is all zeros after its instrument, FX and alignment, input monitoring and clip lane;
- its fader has finished gliding (`TrackMixer::settled`, D27), so leaving it out does not hold a
  glide back;
- no mixer automation lane is enabled on it;
- no send is open or still gliding to 0;
- no stem export or freeze is running.

Such a track would only have added zeros and metered 0. Its post-fader sidechain key is filled with
silence (`PluginRuntime::silentPostFaderKey`), as the loop would have left it. The other tracks are
mixed in the same order as before.

### Same audio

The capacity report run with the old and new code renders the same output energy on all 33 rows,
with zero callback allocations. `GroupBusTests` adds a track that falls silent while another plays
(it meters 0 and the other is still heard), a fader moved while the track is silent that has
finished gliding when it plays again, a fader moved while it plays that still glides, and a silent
track routed to a bus that adds nothing to it and is heard through it again once it plays.
Mutation check: skipping a track whose fader is still gliding makes the test fail ("a fader moved
while the track was silent has finished gliding").

### Measurements

Same machine and method as D28 (old and new builds alternated, three runs each, `--repeat 3`; median
of the three runs, plus one pair in the opposite order). Rows where every track plays have no
silent track to leave out and stayed within noise. Two of them moved a lot between run orders
(stock EQ and compressor +2 % one way, -34 % the other; drums -30 % and -1 %), so they are not
quoted.

| Workload, 16 tracks unless stated | Block frames | p50 us, before | p50 us, D29 | Opposite order |
| --- | ---: | ---: | ---: | ---: |
| Transport, no clips, 1 track | 64 | 8.5 | 8.3 (-2 %) | -1 % |
| Transport, no clips | 64 | 31.1 | 24.8 (-20 %) | -21 % |
| One rack occurrence | 64 | 34.4 | 30.0 (-13 %) | -14 % |
| Four Song rack occurrences | 64 | 41.4 | 36.1 (-13 %) | -18 % |
| One track plays MIDI | 64 | 33.5 | 28.1 (-16 %) | -10 % |
| Every track plays MIDI | 64 | 64.7 | 64.2 (-1 %) | +1 % |
| Every track plays an audio clip | 64 | 41.0 | 41.1 (+0 %) | +1 % |

- **A silent loaded track now costs about 1.1 us per 64-frame block** (was 1.5; the 1 and 16
  idle-track rows, divided by 15).
- Checking each track's block for silence is one pass over 2 x 64 samples; on rows where every
  track plays it did not show above noise.

Not covered: a physical device, the 32/64 build, and projects with mixer automation lanes or open
sends on silent tracks (those tracks take the full path, as before).

## Increment D30: silent tracks skip their per-sample render

No project format change; the supported limits stay 16 tracks and 32 scenes. The rendered audio is
unchanged.

After D29 the callback was timed phase by phase again (temporary timers, not part of the change).
With 16 silent tracks the per-sample track loop took about 8 us of a 64-frame block, against 0.8 us
with one track; every stage after it now takes about 1 us or less. In that loop each track asked its
synth and drum sampler for a sample and wrote the result into its lane, even with nothing sounding.

`PluginRuntime::begin` already clears every track's lane at the start of the block. A frozen track,
or one whose synth has no voice that can be sounding (`SynthEngine::silent`, from the D26 span) and
whose drum sampler has none either (D28), now leaves its zeros as they are. Its synth's vibrato
clock still moves on (`SynthEngine::skipSilentSample`, the same step `nextSample` takes), so a
note played later hears the same vibrato as if every silent sample had been rendered. A track
starts rendering again on the sample a note reaches it.

### Same audio

The capacity report run with the old and new code renders the same output energy on all 33 rows,
with zero callback allocations. `SynthEngineTests` adds a synth that skips 3,001 silent samples
next to one that renders them, both with full modulation: the next note must come out sample for
sample the same. Mutation check: with `skipSilentSample` not moving the vibrato clock, the test
fails ("a note after skipped silent samples hears the same vibrato as after rendered ones").

### Measurements

Same machine and method as D29 (old and new builds alternated, three runs each, `--repeat 3`; median
of the three runs, plus one pair in the opposite order). **The gain is small and only clear for idle
tracks.**

| Workload, 16 tracks unless stated | Block frames | p50 us, before | p50 us, D30 | Opposite order |
| --- | ---: | ---: | ---: | ---: |
| Transport, no clips, 1 track | 64 | 8.1 | 8.5 (+5 %) | -1 % |
| Transport, no clips | 64 | 24.0 | 22.2 (-8 %) | -15 % |
| One track plays MIDI | 64 | 26.7 | 24.6 (-8 %) | -11 % |
| One rack occurrence | 64 | 29.2 | 28.4 (-3 %) | -12 % |
| Every track plays MIDI | 64 | 63.7 | 61.9 (-3 %) | -4 % |

- **A silent loaded track now costs about 0.9 us per 64-frame block** (was 1.1).
- Rows where every track plays stayed within about 5 % either way, and changed sign between run
  orders; they are not quoted as a change. Two rows moved far more in one order than the other
  (audio clips -3 % and -37 %, stock EQ and compressor +3 % and -4 % at very different absolute
  levels), which reads as machine noise.
- What a silent track costs is now small next to the fixed cost of a block, so further gains for
  idle tracks will be small too.

Not covered: a physical device, the 32/64 build. During this run `SongFlowTests` failed its
window-layout check ("unmaximizing returns to the recovered normal bounds"), three times in a row;
it opens and maximizes a real window on the desktop, and this change touches no UI code, but the
old build was not run against it to confirm.

## Increment D32: audio streamed from disk timed on a device

Measurement gate 2 asks for callback time "with notes, audio, sends/returns and plugins" on real
hardware. The device tool (D31, [DEVICE_TIMING.md](DEVICE_TIMING.md)) played only clips held in
memory, so a project's longest clips, the ones streamed from disk, were never timed.

- **A streamed workload.** `src/CapacityWorkloads.h` gains kind 9, "16 Session audio clips, streamed
  from disk": the engine's stream service retains the source, as the controller does, and every
  track launches a Session clip that streams from it through its own voice.
- **It runs on a device only** (`Case::deviceOnly`). The offline capacity report plays blocks back to
  back, far faster than real time, which no disk stream keeps up with, so it leaves the row out;
  every other row is unchanged.
- **The row fails if any stream ran dry or could not be read**, using the per-track counts D12
  added. Those are checked before the clips are, so a failed read is named as the cause.
- **Recording starts once the row is playing** (`capacity::started`): a streamed clip starts once
  its first audio has been read.
- **The tool writes the file it plays**: a quiet stereo tone, 16-bit, 48 kHz, in the temporary
  folder, long enough for the run, and removed at the end.

Checks (`RackIntegrationTests`, with streams served on the calling thread as a render does, so the
result does not depend on scheduling):
- the streamed row is the only device-only row, and refuses to run without a streamed clip;
- 16 streamed clips start, are heard, and finish the row with no underrun or failure;
- a stream that cannot be read plays silence and fails the row as a read failure (the engine
  still launches the clip and counts the failure, as D12 reports it).

First device results are in [DEVICE_TIMING.md](DEVICE_TIMING.md#audio-streamed-from-disk-t1-04-d32):
on the development laptop, 16 streams cost the callback about 7-13 % more than the same clips in
memory (p95 2.8 % of a 480-frame buffer at 48 kHz, 2.7 % of 256 frames at 44.1 kHz in exclusive
mode), with no underrun and no callback allocation. One file on one drive; not representative
hardware.

## Increment D33: input monitoring timed

Gate 2 also lists recording and monitoring among the work to time, and neither the capacity report nor
the device tool played any input: the report passed the callback no inputs, and the tool opened the
device without any.

- **An input-monitoring workload.** `src/CapacityWorkloads.h` gains kind 10, "16 tracks monitoring a
  stereo input": every track monitors inputs 1 and 2 with the monitor mode "always", unarmed, so the
  input plays through each track's strip. The row fails if a track metered no input.
- **The offline report times it** with a 330 Hz test signal on two inputs (only this row is given
  inputs), so it is deterministic and in every capacity report from now on.
- **The device tool opens an input only with `--inputs`** (the first two channels of the type's default
  input device), and skips the row otherwise.

Checks (`RackIntegrationTests`): every track is set to monitor inputs 1-2 without being armed; with the
test signal all 16 strips meter input and the output is heard; with no input the row is silent and
fails as "capacity input reaches every monitoring track".

Offline, two report runs on the development laptop (Release, 48 kHz), p50 in us:

| 16 tracks | 64 frames | 256 frames | 1,024 frames |
| --- | ---: | ---: | ---: |
| Idle (transport, no clips), second run | 13.7 | 48.8 | 176.1 |
| Monitoring a stereo input, both runs | 20.3, 25.2 | 68.8, 72.6 | 268.9, 297.6 |
| In-memory audio clips, second run | 30.0 | 102.7 | 411.6 |

Both runs rendered identical output energy for the monitoring row. Monitoring 16 inputs costs less
than playing 16 in-memory clips and about half again as much as 16 idle tracks; p95 varied by up to
1.7x between the runs, so only p50 is quoted.

On a device (the development laptop, Windows Audio, 48 kHz, 480 frames, its built-in microphone array
as the input, [DEVICE_TIMING.md](DEVICE_TIMING.md#input-monitoring-t1-04-d33)): p50 193 us and p95
259 us (2.6 % of the buffer period) against 115 and 164 us for 16 idle tracks, with no late or
over-budget callback, no xrun and no callback allocation; every track metered input. Not covered: an
audio interface, recording a take, the 32/64 build.

## Increment D34: recording a take timed

D33 timed monitoring; gate 2 names recording as well, and nothing timed a take being captured.

- **A recording workload.** `src/CapacityWorkloads.h` gains kind 11, "16 tracks recording a stereo input
  to a Song take": an empty 512-bar song (17 min at 120 BPM) in the Song view, every track armed on
  inputs 1-2 with monitor "automatic", a `RecordingQueue` per track as its take sink, and a take started
  with no count-in, as the Record button does with the song playing.
- **The rig owns the queues** (`Rig::takes`, declared before the engine so they outlive it) and empties
  them with `Rig::drainTakes()`, the queues' only consumer, as the app's recording thread is. The report
  calls it between callbacks, outside the timing; the device tool every 10 ms while the device plays.
  Nothing is written to disk: the disk side is the recording thread's work, not the callback's.
- **The row fails** if a queue overran, a track recorded nothing, or the take stopped.
- **The take is asked for when the row starts** (`capacity::begin`), after the engine is attached to what
  plays it. Attaching it to a device prepares it again, and preparing refuses a take that was asked for
  but had not begun, as a device change does in the app; the first device run asked during setup, so
  every queue stayed empty and the row failed as "capacity takes record every armed track".

Checks (`RackIntegrationTests`): every track is armed on inputs 1-2 and records into its own queue; the
take starts in the first callback, also when the engine is prepared again between setup and start (as a
device start does); with the queues emptied, all 16 tracks record the same frames, all
of 1,200 blocks (6.4 s, more than a queue holds) less at most part of the first; with nobody emptying
them the queues fill at their 262,144 frames and the row fails as an overrun.

Offline, two report runs on the development laptop (Release, 48 kHz), p50 in us:

| 16 tracks | 64 frames | 256 frames | 1,024 frames |
| --- | ---: | ---: | ---: |
| Idle (transport, no clips) | 15.4, 15.4 | 44.2, 49.4 | 176.7, 181.9 |
| Monitoring a stereo input (D33) | 25.2, 23.4 | 79.4, 85.6 | 324.7, 325.9 |
| Recording a stereo input to a Song take | 24.3, 26.4 | 83.4, 85.5 | 326.0, 348.9 |

Recording renders exactly the output of monitoring (identical output energy: an armed track with
"automatic" monitoring plays the same input) and costs about the same: within the spread between runs,
so putting 16 stereo inputs into their queues adds little to the callback. Monitoring ran slower in
these runs than in D33's (269-298 us at 1,024 frames), on the same laptop; the runs vary that much.
On a device (the development laptop, Windows Audio, 48 kHz, 480 frames, its built-in microphone array,
[DEVICE_TIMING.md](DEVICE_TIMING.md#recording-a-take-t1-04-d34)), after the `begin()` fix: p50 198 us and
p95 233 us (2.3 % of the period) against 190 and 227 us monitoring and 111 and 147 us idle, with every
track recording, no overrun, no late or over-budget callback, no xrun and no callback allocation. Not
covered: an audio interface, writing the take to disk, punch-in/out and loop passes, the 32/64 build.

## Increment D35: recording a take to disk timed

D34 timed a take going into its queues and dropped the audio, so the callback was never timed while
the app's recording writer was saving files, which is how a take is recorded.

- **A disk-recording workload.** `src/CapacityWorkloads.h` gains kind 12, "16 tracks recording a
  stereo input to disk": the D34 take, with each track's sink the app's `DiskRecording` (one writer
  thread per take, a recovery journal, a WAV file) instead of a bare queue. `Media::recordingFolder`
  says where the takes go, with their journals in a "Recovery" folder inside it, not the app's own.
- **Device only**, like the streamed row: a writer cannot keep up offline.
- **The row fails** if a writer fell behind (a full queue ends that take), a track recorded or wrote
  nothing, or the take stopped; and `Rig::finishDiskTakes()`, called once no callback can run, fails it
  if a take does not finish with every recorded frame written.
- **`AlienDeviceTiming`** creates the folder in the temporary folder when the row is chosen, finishes
  the takes after detaching the engine, and removes the folder at exit.

Checks (`RackIntegrationTests`, offline, 200 blocks so no writer can fall behind): the row is
device-only and refuses to run without a folder; every track records to its own file; once the writers
are writing, the row passes; the take holds the blocks it was given; every take finishes with all it
recorded written; 16 WAV files are left and nothing partial; no recovery journal is left; the folder
is removed. D32's check now allows exactly the streamed and disk-recording rows to be device-only.

On a device (the development laptop, Windows Audio, 48 kHz, 480 frames, its built-in microphone array,
system drive, [DEVICE_TIMING.md](DEVICE_TIMING.md#recording-a-take-to-disk-t1-04-d35)): p50 190 us and p95
224 us (2.2 % of the period), against 200 and 241 us recording into queues alone in the same run, so
writing 16 files cost the callback nothing measurable; no writer fell behind, every take finished
complete, no late or over-budget callback, no xrun, no callback allocation. Not covered: a slow or
nearly full drive, an audio interface, the 32/64 build.

## Increment D36: a VST3 effect timed on a device

Gate 2 names plugins, and every plugin the timing tools ran was a stock effect compiled into the app.

- **A VST3 workload.** `src/CapacityWorkloads.h` gains kind 13, "16 Session MIDI tracks through a VST3
  effect": one instance of an outside plugin in each playing track's first FX slot, made by
  `Media::makeEffect` and prepared like any slot. Device only: the offline report's build hosts no VST3.
- **`AlienDeviceTiming --plugin FILE.vst3`** loads the plugin's first type with JUCE's VST3 format and
  makes one instance a track; the tool is now built with `JUCE_PLUGINHOST_VST3`. Without the option the
  row is skipped. The plugin runs in the tool's process, without the app's crash containment.

Checks (`RackIntegrationTests`, with the stock EQ standing in for the plugin): the row is device-only
and refuses to run without a plugin; one instance is made for each playing track and prepared in its
first slot; 16 tracks play through it with no fault; a plugin that cannot be made refuses the row. On a
device, a missing `--plugin` file is refused before any row runs.

On the development laptop (Windows Audio, 48 kHz, 480 frames, muted), with the repository's test
plugin (a simple gain/tone/mix effect): p50 402 us and p95 577 us (5.8 % of the period), against 309 and 503 us for the same
16 MIDI tracks without it and 545 and 746 us with the stock EQ and compressor; no fault, no late or
over-budget callback, no callback allocation by the engine (the plugin's own DLL is not counted, D37)
([DEVICE_TIMING.md](DEVICE_TIMING.md#a-vst3-effect-on-every-track-t1-04-d36)). That is the cost of
hosting 16 VST3 instances, not of a real effect. Not covered: real third-party plugins, instruments,
latency, the 32/64 build.

## Increment D37: a VST3 instrument timed on a device

D36 timed an outside effect; gate 2's plugins also include instruments, which do most of a track's work
when one is loaded, and nothing had timed one.

- **A VST3 instrument workload.** `src/CapacityWorkloads.h` gains kind 14, "16 Session MIDI tracks
  playing a VST3 instrument": each playing track's instrument slot holds its own instance of an outside
  instrument, made by `Media::makeInstrument`, prepared like any slot and assigned as a project's plugin
  instrument is. The track's Session clip then plays the plugin (on MIDI channel 2, as clips do) in
  place of the built-in synth. Device only, as for the effect.
- **`AlienDeviceTiming --instrument FILE.vst3`** loads the first type in the file that says it is an
  instrument, with the loader `--plugin` uses. Without the option the row is skipped; a missing file, or
  one with no instrument in it, is refused before any row runs.

Checks (`RackIntegrationTests`, with a stand-in instrument that sounds while it holds a note): the row
is device-only and refuses to run without an instrument; one instance is made for each playing track
and prepared in its instrument slot, with no effect; 16 tracks play through it with no fault, each
instance given the clip's chord and holding it; stopping the transport leaves no instance holding a
note, and they fall silent; an instrument that cannot be made refuses the row.

On the development laptop (Windows Audio, 48 kHz, 480 frames, muted, 4 s per row), 16 instances of
each instrument with its default patch, playing a held three-note chord: Surge XT p50 1,278 us and p95
1,586 us (15.9 % of the period); Vital p50 2,982 us and p95 3,609 us (36.1 %); the built-in synth on the
same tracks p50 290 us and p95 431 us. No fault, no late or over-budget callback
([DEVICE_TIMING.md](DEVICE_TIMING.md#a-vst3-instrument-on-every-track-t1-04-d37)). The callback
allocation count covers the engine's own allocations only: a plugin's DLL allocates through its own
runtime, which the count does not see. Not covered: other patches and denser notes, instruments
reporting latency, an audio interface, the 32/64 build, and whether each instance sounded (the output
was muted and not checked per track).

## Increment D38: the 32/64 candidate timed on a device

Gate 2 asks for hardware timing before a limit is raised, and the only larger profile is the 32-track,
64-scene candidate (C3). Its device rows at 32 tracks covered only idle tracks, rack occurrences, MIDI,
audio clips and the stock EQ and compressor: sends, drums, streaming, inputs, recording and both VST3
rows existed at 16 tracks only.

- **Every per-track row has a full-size twin.** In a build with more than 16 tracks,
  `alien::capacity::cases()` adds sends to the four returns, drum tracks, streamed clips, input
  monitoring, recording to a Song take, recording to disk, the VST3 effect and the VST3 instrument at
  the build's track count, device-only exactly when the 16-track row is. The 16-track rows keep their
  numbers, so `--workloads` lists stay valid. The offline report and the pairing table (16 tracks, then
  all) pick the new rows up by kind.

Checks (`RackIntegrationTests`): every 16-track row that gives each track the same work has a 32-track
twin with the same device-only setting, and the 16-track rows keep their order. In a larger build (CI's
32/64 build), the VST3 effect and instrument rows run with stand-ins at the full track count: one
prepared instance per track, no fault, every instrument holding the chord, none holding a note after
the transport stops. Both profiles pass locally.

On the development laptop, 32/64 build (Windows Audio, 48 kHz, 480 frames, muted, 4 s per row), every
row without inputs passed with no fault and no late callback; 32 tracks cost 1.7 to 2.0 times what 16
cost in the same build, as D24 found offline. One callback with 32 Surge XT instances took 10.45 ms,
over the 10 ms period: at this buffer size the laptop cannot be relied on for 32 instances of a heavy
synth. 32 Vital instances: p95 6.6 ms (66 %), none over budget
([DEVICE_TIMING.md](DEVICE_TIMING.md#the-3264-candidate-on-a-device-t1-04-d38)). The user's run of the
input rows (`--inputs`, the laptop's microphone): 32 tracks monitoring p95 424 us, recording to a Song
take 425 us, recording to 32 files on disk 493 us (4.2-4.9 % of the period), with no fault, no late or
over-budget callback, and every disk take writing every frame it recorded. Not covered: other buffer
sizes, an audio interface. The supported limits stay 16 tracks / 32 scenes.

## Increment E1: acceptance at the compiled limits, and what E still needs

E releases one larger profile. Its gate: save/reopen/portable/undo, launch every supported scene,
duplicate/reorder/delete boundary cases, audio/recording/export stress, Windows hardware evidence. E1
raises nothing; it adds the boundary tests that were missing and maps the gate to the evidence, so the
release itself is a decision on known facts. Every test named here runs at the compiled maximum, so CI's
32/64 build (the `capacity` label) runs it at 32 tracks and 64 scenes.

New tests:

- **`TrackCapacityTests` `structureEditsAtTheLimits`**, through `CommandEngine` as the UI edits:
  - a full grid refuses CreateTrack, CreateScene and DuplicateScene (of the first and of the last scene)
    with a reason, and changes nothing: not the document, the undo label or the engine's tracks in use;
  - a clip moves out of the last cell and back with undo and redo;
  - the last track and the last scene move to the front with their clips, and back with undo;
  - deleting the last track takes its slot out of use; undo brings the track and its clip back, the slot
    returns to use and the track plays the last scene's clip; redo deletes it again;
  - the full grid saves and reopens unchanged.
- **A fix the reorder test found: undo kept the selected position, not the selected track.** Undoing a
  track or scene move put the tracks back but left the selection at the index the moved track had
  reached, so a different track was selected (at any size, not only at the limit). `ProjectController::
  restore` now keeps the selected track and scene by their IDs when the step names no clip; one the
  restored project does not have keeps its position, as before. Checked in `ProjectControllerTests`
  (undo and redo of a move keep "Kick" selected) and in the limit test.
- **`MidiRecordingTests` `recordingAtTheLimitsTests`**: with every track and scene in use, a take on the
  last track's clip in the last scene records the played note there and nowhere else, is one undo step,
  and plays back from that cell.

| E requirement | Evidence at the compiled limits | Open |
| --- | --- | --- |
| Save/reopen | `SessionProjectTests` `songRowFormatTests` (last track, last scene, rack lanes; byte-identical resave); E1 full grid | - |
| Portable | `SessionProjectTests` `capacityRefusalTests`: a project past the build's limits is refused with both counts, the open project kept | Projects past 16/32 open only in a build that large: shipping one supported profile ends that |
| Undo | E1 (delete, move, reorder, recording); `ProjectControllerTests` structure undo | - |
| Launch every supported scene | `TrackCapacityTests` `everyTrackAndSceneLaunches` (the last scene on every track, the whole synchronized-launch mask) | MIDI controllers map scene buttons 1-4 only (`MidiControllerMappings::sceneCount`, by design) |
| Duplicate/reorder/delete | E1; E3 (copy, linked copy, make unique and duplicate into and out of the last cell; a Song placement made unique at the full grid); `ProjectControllerTests` add/delete/move to the limit | - |
| Audio stress | `TrackCapacityTests` (no allocation with every track playing, slots leaving use, device restart); `RackIntegrationTests --capacity-report` | - |
| Recording | E1 (MIDI in the last cell); E2 (an audio take on the last track of a full project, and one with nowhere to go refused); D34/D35 Song takes on every track | - |
| Export | `MemoryPeakTests` (stems of every track at the limit, freeze at the scene limit refused before rendering) | - |
| Windows hardware evidence | D31-D39 on the development laptop (see [DEVICE_TIMING.md](DEVICE_TIMING.md)): 256, 480 and 512 frames, a real effect on 32 tracks | An audio interface (ASIO support was added later and is not measured), buffers under 256 frames, more than one machine. The 32 Surge XT overrun (D38, #460) is a one-off event inside Surge XT about 4 s after playback starts (D39), not a steady cost |
| UI | `SessionViewTests`, `TimelineViewTests` pass at 32/64 (C3: the grid and the Song view scroll) | Hands-on use of a 32-track grid and mixer on a Windows display |

What E1 does not decide: which profile to release, and whether the laptop evidence is enough. A
release changes the constants in `SessionCapacity.h`, the CMake default, the docs that state 16 / 32,
and project portability (a released 32-track project will not open in an older 16-track build).

## Increment E2: audio takes in a full project

E1's audit left one recording case open: an audio take on the last track of a full project through the
controller. Writing that test found a real gap. A take goes in a Session cell of its track that is empty
and named by no region or take; when the track has none, a scene is added. With every scene in use, the
take was recorded to the end and only then failed to place ("no free scene"), its files kept but nothing
on the song. `ProjectController::startSongTake` now refuses before anything starts when an armed track
has no free cell and the project cannot add a scene, naming the track and the scene limit. Another armed
track with room does not let the take through, so no take is ever half-placed. The cell search is one
helper (`freeTakeScene`) shared by the refusal and by `addRecordedTakes`, so they cannot disagree.

`SongRecordingTests` `fullProjectTests`, at the compiled maximum (32 tracks / 64 scenes in CI's 32/64
build):

- every track and scene in use: a take on the last track goes in its first free cell beside the clip
  already there, adds no scene, and is one undo step;
- the last track's every cell in use with no scene left: refused with the reason, nothing starts, no
  file is written and the undo history is unchanged; with track 0 armed as well it is still refused, and
  once the full track is disarmed track 0 records and is placed;
- every track in use with room for a scene: a full track's take adds a scene, and undo removes both.

Still open from E1's audit: ASIO and other buffer sizes (`AlienDeviceTiming --buffers` already times
several), a second machine, the 32 Surge XT overrun, and hands-on use of a 32-track grid.

## Increment E3: the clipboard at the compiled limits

E1's audit left copy and paste across the last cell covered only by the ordinary clipboard tests, which run
in the first few cells. `TrackCapacityTests` `clipboardAtTheLimits` runs them at the full grid, through
`CommandEngine` as the UI does (32 tracks / 64 scenes in CI's 32/64 build):

- a copy pastes into the last cell independent of its source, and undo empties it again;
- a linked copy pastes into the last cell, an edit of the source reaches it, and Make unique detaches it;
  each step undoes on its own, back to the project before the paste;
- a clip duplicates into the last cell and out of it, and undo removes both;
- a Song audio placement whose track has every cell in use, in a project with no scene left, is refused
  its own copy ("The Session has no room for another scene.") and nothing changes, not even the undo
  history; once one cell of the track is freed, Make unique uses that cell and adds no scene, and undo
  gives the placement back its shared cell.

No code changed: the existing refusals and cell searches held at the limit. What is left of E needs
hardware or a decision: ASIO and other buffer sizes, a second machine, the 32 Surge XT overrun, hands-on
use of a 32-track grid, and the release itself.
