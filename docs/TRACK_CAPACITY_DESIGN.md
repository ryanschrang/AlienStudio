# LIVE-04: track capacity without a practical limit

Owner decision (2026-12-30): Alien Studio should offer as many tracks as leading professional
DAWs, which means 500 or more. This note is the design that audit item I requires before any limit is raised.

## Target

- At least 500 tracks, and a ceiling of at least 1,000 that nothing is preallocated for.
- A project pays memory and CPU for the tracks it has, not for the ceiling.
- Adding a track while audio runs does not stop the device, allocate on the audio thread or lock.
- Projects of 32 tracks or fewer open, save and sound as before.

## The approach: an index ceiling, state allocated per track in use

`maxSessionTracks` stops meaning "tracks the engine has ready" and becomes the largest track
index. Everything that belongs to one track is created on the control thread when a slot first
comes into use, published to the audio thread before the track count that covers it, and kept
until the engine is destroyed. `SlotStore` and `MailboxSlots` (T1-04 D3) already do this for note
mailboxes and schedulers; the rest follows the same rule.

Unbounded vectors were not chosen: growing a container the callback reads means detaching the
callback on every track added. The one fixed part left is a table of pointers per kind of state,
about 8 bytes a slot, so the ceiling can be far above what a project uses. Its final value is set
from the measured cost of an unused slot.

## What has to change

| Area | Today | Change |
| --- | --- | --- |
| Engine per-track state (controls, drum kits, audition queues, audio and tail players, crossfade tails, gates, automation flags, MIDI outputs) | `std::array<T, maxSessionTracks>` | Per-slot store, or a small struct per slot |
| Callback stack arrays (`blockSettings`, `peaks`, `trackDim`, `directOutputs`) | Sized by the limit, on the audio thread's stack | Inside the per-slot state |
| `PluginRuntime` (racks, buffers, MIDI, delays, keys, load meters) | Fixed arrays; MIDI reserves 64 KiB a slot; an alignment stage allocates a line for every compiled slot | Per-slot store; lines only for slots in use |
| Scene launch mask and instrument output routes | `std::uint64_t` of tracks | `std::bitset<maxSessionTracks>` |
| Plug-in slot addresses | Racks 0..limit, then master, returns, buses; `channelBase` 1000 and `padBase` 2000 | Move channel and pad addresses above the highest rack address, derived from the limit |
| Arrangement snapshot | `clips[maxSessionScenes][maxSessionTracks]` (48 MiB at 128 x 1,000, three times) | Sized to the project's tracks |
| Rack player launch slots and bus buffers | `maxSessionTracks + 1` blocks preallocated | Reserved with the slot |
| Stream voices | Four per compiled slot (pointers only until reserved) | Unchanged in kind |
| Drum panel and `MainComponent` copies | Arrays of the whole limit, rebuilt on refresh | Vectors sized to the track count |
| Session grid | A button per track per scene (64,000 at 500 x 128) | Components for the visible range only |
| Track headers and mixer strips | A component tree per track | Visible strips only |

Audio-thread loops already run over the slots in use (T1-04 C1); each loop over the whole limit
is changed to the slots in use.

## Returns, buses and the master

Unchanged: eight returns (A-H), eight group buses, one master. They are not part of the track
count. Raising these two is separate work.

## Project format compatibility

- Song rows are already independent of the limit (format 32).
- **Recording-input numbers are not.** `InternalInput.h` numbers the post-FX and bus taps from
  `maxSessionTracks`, and those numbers are saved. The numbering is frozen at the 32-track layout
  (pre-FX from 1, post-FX from 33, buses from 65), so saved projects keep their meaning. Tracks
  past 32 get numbers after the bus taps, two per track. No format bump.
- A project with more than 32 tracks is refused by earlier builds with their existing
  "this version supports up to N tracks" message; nothing is truncated.

## Delivery

1. Limit-independent numbering and masks: input taps, scene and aux bitsets, plug-in slot
   addresses. No change of behaviour at 32.
2. Per-slot allocation in the engine, plug-in runtime, rack player and snapshots. Still 32.
3. Session grid, track headers and mixer that create only what is visible.
4. Raise the limit, with memory and callback time measured at 32, 128 and 500 tracks, and CI
   profiles updated.

## What measurements will not show

Offline callback timing on one PC is not a promise for an audio device, a plug-in load or
another computer. 500 tracks of running plug-ins is bounded by the CPU, as in any DAW.

## Measured at the raised limit (2026-12-31)

The default build allows 512 tracks (`ALIEN_SESSION_TRACKS`, 16 to 1024). Release build on the
development PC, offline, no audio device and no plug-ins.

Engine heap (`operator new` only; `RackIntegrationTests --capacity-report` with
`ALIEN_CAPACITY_HEAP_ONLY=1`):

| Tracks in use | Engine heap |
| --- | --- |
| 4 | 44 MiB |
| 32 | 148 MiB |
| 128 | 505 MiB |
| 512 | 1,932 MiB |

That is about 3.7 MiB for each used track. The MIDI output queues are allocated only when MIDI
output is first switched on; allocating them with the engine cost a further 112 MiB per project.

Audio callback at 256 frames (share of the block's time, p95, unless a column says otherwise):

| Tracks | Transport, no clips | All tracks playing MIDI | Drums |
| --- | --- | --- | --- |
| 32 | 5.6 % | 23 % (p50) | 23 % (p50) |
| 128 | 29 % | 153 % | 100 % |
| 512 | 166 % | 1011 % | not measured |

No allocation happened in the callback. 512 is therefore how many tracks a project can hold, not
how many this PC can play: the engine runs on one core, and about 64 to 100 playing MIDI tracks
fit in a block. A project file is limited to 128 MiB, so a large project with every clip dense
cannot be saved.

## Where the callback time goes (2027-01-02, LIVE-04)

`RackStageReport` is `RackIntegrationTests` with timers compiled into `ToneEngine::renderBlock`
(`ALIEN_STAGE_TIMING`; nothing else is built with them). Release build on the development PC, 48 kHz,
offline, no device, no disk I/O, no third-party plug-ins. Mean microseconds per callback over 256
callbacks, median of three rounds. These are means, so they do not compare with the p95 figures above.

```
bash tools/agent_build.sh build RackStageReport
bash tools/agent_build.sh run build-rel/Release/RackStageReport.exe --capacity-report --stages
```

128 tracks, 256 frames (the block is 5,333 microseconds):

| Stage | MIDI, built-in synth | + stock EQ and compressor | + 8 buses, 4 returns, master FX | Transport, no clips |
| --- | --- | --- | --- | --- |
| Setup before the sample loop | 498 | 514 | 527 | 423 |
| Sample loop (sequencing, synths, clips) | 2,685 | 2,833 | 2,825 | 461 |
| Plug-in instruments and modulation | 1 | 1 | 1 | 1 |
| Pads and clip lanes | 107 | 115 | 109 | 85 |
| Track effects (`effectsAndAlign`) | 27 | 1,192 | 1,236 | 22 |
| Mixer (faders, pan, meters, sends) | 1,636 | 1,671 | 2,126 | 38 |
| Buses | 7 | 8 | 72 | 5 |
| Returns | 10 | 11 | 51 | 9 |
| Master | 17 | 18 | 31 | 12 |
| Total | 4,988 | 6,343 | 7,014 | 1,055 |
| Share of the block | 94 % | 119 % | 132 % | 20 % |

Other workloads at 128 tracks and 256 frames, as a total and share of the block: audio clips 3,129
(59 %), drum tracks 2,259 (42 %), MIDI into a plug-in instrument that does almost nothing 2,911 (55 %).
At 64 frames (1,333 microseconds) the same 128 tracks take 567 (43 %) with no clips and 1,616 (121 %)
with the built-in synth.

What the numbers show:

- The built-in synth is the largest single cost. It adds about 2,200 microseconds to the sample loop,
  17 per track per 256 frames, which is 0.33 % of one core per track.
- The mixer is the second: 26 to 33 % of the callback, serial and per sample. Neither phase 2 nor
  phase 3 as first written covers it.
- Stock effects are 18 to 19 % of the callback where every track has two.
- Buses, returns and master together are at most 154 microseconds (3 % of the block). Running them in
  parallel is not worth doing first.
- Setup costs about 3 microseconds per track on every callback, whatever the block size and whether
  or not anything plays. At 64 frames that is most of the 43 % an idle 128-track project uses.
- The host's own cost for a plug-in instrument is small (44 microseconds for 128 stand-ins).

Not measured: real third-party plug-ins, sidechains, warped clips, a live device.

### Recommendation

Track chains first (phase 2), for lower risk and for projects that use plug-ins, **not** because these
measurements show it pays more for built-in sounds. They show the opposite:

- With built-in sounds only, sharing the track effects between cores can save at most 19 % of the
  callback. The 128-track stock-effect case would still use 97 % of a block even if the effects were
  free. Only phase 3 reaches the sample loop.
- With third-party plug-ins, their own processing is in `PluginRuntime::instruments` and
  `effectsAndAlign`, which already work a block at a time per track. A track whose plug-ins use more
  than 0.33 % of one core costs more there than the built-in synth does, so phase 2 pays more.

Phase 2 also builds the worker threads, the sidechain and bus ordering and the one-core switch that
phase 3 needs. Phase 3 should then take the mixer's per-track work with it (producing each track's
faded audio as a block), leaving only the sums serial. If the projects that must play are mainly
built-in sounds, do phase 3 first instead.

### Same bits twice (phase 1)

`ReferenceProjectRegressionTests` now compares raw 32-bit float renders bit for bit: the three reference
projects (exported from two separately opened sessions and, where they have a Song, played on two fresh
engines), a project with inserts, a sidechain, a bus feeding a bus, a return and master effects, and the
39 stock effects that can export offline. The External Audio Effect is left out, because it needs
hardware and the export refuses it.

On 2027-01-02 every render was the same bits, within one run and between two runs of the Release test on
the development PC. Nothing was found that does not repeat. Plug-ins, live input and recording are not
covered.

To check an engine change, record before it and compare after it, with the same build configuration on
the same PC. Nothing recorded is stored in the repository.

```
bash tools/agent_build.sh run build-rel/Release/ReferenceProjectRegressionTests.exe --record <folder> examples
bash tools/agent_build.sh run build-rel/Release/ReferenceProjectRegressionTests.exe --compare <folder> examples
```
