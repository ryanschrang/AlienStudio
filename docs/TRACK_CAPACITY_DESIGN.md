# LIVE-04: track capacity without a practical limit

Owner decision (2026-12-30): "We should have the same capability regarding how many tracks, as
FL Studio or Ableton Live." FL Studio's mixer has 500 insert tracks (the figure this repository
uses); Ableton Live Standard and Suite do not limit audio or MIDI tracks. This note is the design
that audit item I requires before any limit is raised.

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
count. Ableton Live allows 12 returns and unlimited group tracks, so raising these two is
separate work; this change does not claim parity for them.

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
