# P0 implementation spec - professional adoption gaps

Status: **all five workstreams are done** (checked 2026-12-20). Proposed 2026-12-06. Parent:
[COMPETITIVE_AUDIT.md](COMPETITIVE_AUDIT.md). The design text below is the original proposal and was not rewritten;
the table and the list after it say where the shipped code differs.

| Workstream | State | Where it lives | Tests |
| --- | --- | --- | --- |
| WS-1 MIDI output and external instruments | Done | `MidiOutputTarget.h`, `MidiOutputEngine.h` (pipe), `MidiOutputDeviceManager.h`, `MidiOutputPanel.h`; `SetTrackMidiOutput`, `SetTrackMidiOutputOptions` | `MidiOutputTests`, `ExternalDeviceTests`, `MidiOutputPanelTests`, `CommandEngineTests` |
| WS-2 Synchronisation | Done | `ExternalSyncEngine.h`, `MidiClockSync.h` (in and out), `MtcSync.h`, `OscRemote.h`, `OscControl.h`, Ableton Link in `MainComponent.h`; `SyncSettings.h` and `SetSyncSource` (format 132) save the source | `ExternalSyncTests`, `MidiClockSyncTests`, `OscControlTests`, `SessionProjectTests`, `CommandEngineTests` |
| WS-3 Control surfaces | Done | `ControllerMapping.h`, `ControllerDispatcher.h`, `MackieHui.h`, `ControlSurfacePanel.h`; `MapController`, `ClearControllerMapping` | `ControlSurfaceTests`, `MidiControllerMappingsTests`, `CommandEngineTests` |
| WS-4 Export options | Done | `ExportSettings.h`, `WavExport.h`; `SetExportSettings` | `ExportFormatTests`, `DeterministicStreamedExportTests` |
| WS-5 Automation write, latch and touch | Done | `Automation.h` (curves, `WriteMode`), `AutomationWriter.h`; `SetAutomationMode`, `WriteAutomationLane` | `AutomationWriterTests`, `AutomationCommandTests`, `AutomationTests` |

Differences from this spec:

- **Format numbers.** The workstreams landed in other orders under other numbers (export settings 61, normalize 64,
  controller mappings 67, the sync source 132), not 61 to 65.
- **Sync settings.** The project saves only the sync source (`"sync"`: `midiClock`, `link`, `mtc` or `osc`; absent
  means internal). `sendMidiClock` stays per output (`MidiOutputTarget::sendClock`). OSC enable and port stay in the
  opt-in application file `OscRemote.xml`, so a shared project cannot open a network listener. There is no
  `mtcFrameRate` setting because `MtcSync.h` reads the rate from the incoming stream. There is no `SetSyncOptions`.
- **Link** is always built in (header-only, pinned in `CMakeLists.txt`); there is no `ALIEN_ENABLE_LINK` option.
- **Not verified in the app:** no real hardware clock, Link peer, MTC source, MCU surface or external synth has been
  used; the acceptance lists below still need a person with that hardware.

This spec turns the five P0 recommendations in the competitive audit into an
implementable plan: MIDI output and external instruments, synchronisation,
control surfaces, export options, and automation write modes. Each workstream
names the data-model change, the runtime change, the commands it adds, the
format/migration work, and the tests that prove it.

Tier A items A4 (CLAP/ARA) and A6 (more import formats) are deliberately not in
this spec. A4 is a host-architecture change on its own scale; A6 is small and
should ride with the export/import workstream as a follow-up. Neither blocks the
five items here.

## 0. Ground rules

These apply to every workstream.

- **Threading.** Device enumeration, file I/O and plugin loading happen on the
  message thread. Audio callbacks do not allocate, lock, log or block. The
  existing patterns to reuse are `MidiInputPipe` (a bounded SPSC ring,
  `src/MidiInputEngine.h:77-154`), `RetiringMailbox` for immutable snapshots,
  and the lock-free atomics in `TrackControls` (`src/TrackMixer.h:86-113`).
- **Undo.** Every user-visible edit is a named command. A command has a pure
  document edit in `command::applyTo` and a controller adapter in
  `CommandEngine::run`; `preview()` must predict exactly what `execute()` does.
  See `src/CommandEngine.h:34-40`.
- **Format.** `sessionProjectFormatVersion` is 60 today
  (`src/SessionProject.h:31`). Each merged workstream that changes the save
  model bumps it by one. A build rejects a file newer than it understands
  (`src/SessionProject.h:1138-1140`), so absent fields must always have a
  defined default and older files must keep loading unchanged.
- **Command stability.** Commands are appended to the end of the `Command`
  variant (`src/CommandEngine.h:357`) and to the `names`/`labels` arrays
  (`:371-372`). Never reorder or remove an existing command: scripts and saved
  macros refer to them by name, and a few code paths use the index.
- **Tests.** New logic goes in `tests/` and is registered with CTest. Every
  workstream below lists unit, command and integration tests. Real-time safety
  is checked by the existing allocation/peak suites where they apply.

## 1. Command registration checklist

Adding one command touches all of the following. Missing one is the usual cause
of a command that parses but does nothing, or that crashes on undo.

1. Define the argument struct in `src/CommandEngine.h` near its family.
2. Append the type to `using Command = std::variant<...>` (`:357`).
3. Append its stable name to `detail::names` and its UI label to
   `detail::labels`, and bump both array sizes (currently 196).
4. Add a `describe` branch in `src/CommandEngine.cpp:43`.
5. Add a pure `applyTo` branch in `src/CommandEngine.cpp:464`.
6. Add a `refusal` branch in `src/CommandEngine.cpp:551`.
7. Add the controller adapter in `CommandEngine::run`,
   `src/CommandEngine.cpp:889`.
8. Add the argument-name row to `CommandScript.cpp`'s `allowed` table
   (currently 196 entries, `src/CommandScript.cpp:452`) and its parse case in
   the index switch (`:757`).
9. Add a command test: name stability, arguments round trip, refusal on bad
   input, and `preview() == execute()`.

## 2. WS-1: MIDI output and external instruments

### 2.1 Goal

A track can send its note and controller output to an external MIDI port and
channel, in addition to or instead of an internal instrument. This is the single
largest adoption gap for hybrid studios.

### 2.2 Data model

Add a small value type, in a new `src/MidiOutputTarget.h`:

```
struct MidiOutputTarget {
    juce::String deviceIdentifier;  // JUCE MidiDeviceInfo identifier, for reconnect
    juce::String deviceName;        // shown when the port is missing
    int channel{1};                 // 1..16
    bool sendClock{false};          // this track emits MIDI clock (see WS-2)
    bool sendProgramChange{true};
    bool valid() const noexcept;    // empty identifier means "no output"
};
```

Extend `TrackSettings` (`src/TrackMixer.h:16-47`) with
`MidiOutputTarget midiOut{};` and include it in `valid()` (`:36-42`). Extend
`TrackControls` (`:86-113`) with atomics for channel, clock and program-change
flags, plus a fixed-capacity identifier buffer (the audio thread must not read a
`juce::String`). `snapshot()` and `set()` carry the new fields.

Do not put the live `juce::MidiOutput` anywhere in `SessionProjectData`. Save
only the identifier, name, channel and flags.

### 2.3 Runtime

- **Device manager.** Add `MidiOutputDeviceManager` mirroring
  `MidiInputDeviceManager` (`src/MidiInputDeviceManager.h:22-80`): a backend
  interface with `available()` and `open()`, message-thread refresh, hot-plug
  retry, and a state enum. The JUCE backend wraps
  `juce::MidiOutput::getAvailableDevices()` and `openDeviceByPosition()`.
- **Output pipe.** Add a `MidiOutputPipe` modelled on `MidiInputPipe`
  (`src/MidiInputEngine.h:77-154`): a bounded SPSC ring of timestamped
  three-byte messages plus a session token so a port change rejects in-flight
  events. The audio thread pushes; a dedicated `juce::Thread` drains with
  `sendMessageNow` and sleeps when empty. The audio thread never calls
  `sendMessageNow`.
- **Note funnel.** Today clip notes reach an instrument through
  `ToneEngine::sendPattern` (`src/ToneEngine.h:2220`) and live/preview notes
  through `routeToTrack` (`:2016`). Refactor both into one private
  `dispatchTrackNote(track, note, velocity, on, channel)` that (a) drives the
  internal instrument as now and (b) pushes to the track's output pipe when a
  target is set. Controller output taps `sendMidiControl` (`:2107`).
- **Panic.** On stop, seek, loop wrap, device change and project close, send
  all-notes-off and all-sound-off on every active output channel, then reset the
  pipe session. This is the output-side counterpart of
  `MidiInputPipe::requestReset`.
- **Latency.** External MIDI leaves with no audio latency compensation unless
  the user sets an offset. Add a per-target `offsetMs` now (default 0) so the
  field does not need a second format bump later.

### 2.4 Commands

| Name | Arguments | Effect |
| --- | --- | --- |
| `SetTrackMidiOutput` | `track`, `device`, `deviceName`, `channel` | Sets or clears the track's output target |
| `SetTrackMidiOutputOptions` | `track`, `clock`, `programChange`, `offsetMs` | Flags and latency offset |

`SetTrackMidiOutput` with an empty `device` clears the target. Both commands are
appended to the variant and registered per section 1.

### 2.5 Format and migration

- Bump to format 61.
- Write `midiOut` inside each track's settings object only when a target is
  set, matching how `drum`/`strings` are written
  (`src/SessionProject.h:575-577`).
- Parse it only when `formatVersion >= 61`; an absent object means "no output".
- `SessionProjectData::valid()` (`src/SessionProject.h:163`) validates channel
  range and identifier length.
- `toProjectData`/`fromProjectData` (`src/ProjectDocument.h:591`, `:665`) carry
  the field both ways.

### 2.6 Tests

- `MidiOutputPipeTests`: order, overflow policy, session-token rejection,
  no allocation on push.
- `MidiOutputDeviceManagerTests`: connect, disconnect, hot-plug retry, close
  quiesces the drain thread.
- `ExternalInstrumentTests`: a clip note produces exactly one note-on and one
  note-off on the target; stop and seek produce all-notes-off; loop wrap does
  not leave a stuck note; the internal instrument still plays when both are set.
- `SessionProjectTests`: format 60 file loads with no output; format 61 round
  trips; a bad channel is refused.
- Command tests: `SetTrackMidiOutput` add/clear/undo, and preview prediction.

### 2.7 Acceptance

- A four-bar clip on an external-instrument track plays a hardware synth in
  time, and stopping anywhere leaves no stuck notes.
- Removing the device mid-playback produces no crash and no stuck notes, and
  reconnecting resumes output.
- The audio callback makes no allocation or blocking call (verified by the
  existing real-time checks).

### 2.8 Risks

- `MidiOutput::sendMessageNow` can block; the drain thread must own it.
- Identifier stability differs by driver; keep the saved name for display and
  fall back to matching by name.
- MIDI 1.0 only in this workstream; MIDI 2.0/UMP stays in P2.

## 3. WS-2: Synchronisation

### 3.1 Goal

Alien Studio can follow or lead an external clock: Ableton Link, MIDI clock,
MTC/SMPTE, and OSC transport control.

### 3.2 Data model

Add `struct SyncSettings` to the document, saved in the project so a session
reopens in the same sync mode:

```
struct SyncSettings {
    enum class Source { internal, link, midiClock, mtc };
    Source source{Source::internal};
    bool sendMidiClock{false};      // lead: emit clock on selected outputs
    int mtcFrameRate{25};           // 24, 25, 29.97 drop, 30
    bool oscEnabled{false};
    int oscPort{9000};
    bool valid() const noexcept;
};
```

Add `SyncSettings sync{};` to `ProjectDocument` (`src/ProjectDocument.h:135`)
and `SessionProjectData` (`src/SessionProject.h:76`). Per-output clock flags live
on `MidiOutputTarget` (WS-1), not here.

### 3.3 Runtime

- **Clock source.** `ToneEngine` already publishes the play position
  (`timelinePosition`, `src/ToneEngine.h:164`) and tempo (`bpm`, `:132`). Add a
  `SyncController` on the message thread that reads these and, in follower
  mode, drives transport start/stop and tempo. Do not read device state from the
  audio thread.
- **Link.** Add an optional CMake dependency, `ALIEN_ENABLE_LINK` (default OFF,
  mirroring `ALIEN_ENABLE_ONNX_STEM_SEPARATION`, `CMakeLists.txt:16-24`), using
  `FetchContent` like JUCE (`:11-13`). The adapter converts Link's microsecond
  clock to timeline ticks and applies peer tempo. Because the project is GPLv3
  (`LICENSE`), Link's GPLv2-or-later option is compatible; record the license
  decision in the PR.
- **MIDI clock.** Follower: count 24 ppqn from the input pipe and derive
  start/stop/continue. Leader: emit 24 ppqn from the drain thread using the
  audio clock, with song-position pointer when supported.
- **MTC/SMPTE.** Decode quarter-frame messages into a timecode position; map to
  timeline ticks at the project frame rate. This is follower-only in v1.
- **OSC.** A small UDP listener on the configured port for `/transport/start`,
  `/transport/stop`, `/transport/seek` and `/tempo`. Binds on the message
  thread; commands are posted to the controller.

### 3.4 Commands

| Name | Arguments | Effect |
| --- | --- | --- |
| `SetSyncSource` | `source` | internal, link, midiClock or mtc |
| `SetSyncOptions` | `sendMidiClock`, `mtcFrameRate`, `oscEnabled`, `oscPort` | Flags and ports |

### 3.5 Format and migration

- Bump to format 62.
- Write `sync` only when it differs from the default; absent means internal.
- Validate source, frame rate and port range in `valid()`.
- No migration of existing projects: internal sync is the old behaviour.

### 3.6 Tests

- `SyncSettingsTests`: defaults, validation, round trip.
- `MidiClockTests`: 24 ppqn division, start/stop/continue edges, tempo follow,
  and no drift over a simulated minute.
- `LinkAdapterTests` (only when the option is ON): phase and tempo conversion,
  and behaviour with no peers.
- `OscTests`: parse valid and malformed datagrams, ignore unknown addresses, and
  confirm no socket work on the audio thread.
- `SessionProjectTests`: format 61 loads as internal; format 62 round trips.

### 3.7 Acceptance

- With MIDI clock as source, starting the external master starts Alien Studio at
  the master tempo, and stopping it stops playback.
- With Link enabled, two peers converge and tempo changes propagate.
- Disabling sync returns to internal transport with no stuck state.

### 3.8 Risks

- Link is a build dependency; keep the default build dependency-free.
- MTC and MIDI clock interact badly if both are enabled; enforce one source.
- Network listeners are a security surface; bind to loopback by default.

## 4. WS-3: Control surfaces

### 4.1 Goal

Beyond the MPK mini profile and five scene actions, users can map transport,
mixer and plugin parameters from any MIDI controller, with an MCU/HUI profile as
the first supported surface.

### 4.2 Data model

Replace the fixed five-action table in `MidiControllerMappings`
(`src/MidiControllerMappings.h:12-18`) with a bounded table of targets:

```
struct ControllerTarget {
    enum class Kind { scene, stopAll, transport, trackVolume, trackPan,
                      trackMute, trackSolo, send, pluginParameter, macro };
    Kind kind{Kind::scene};
    int track{-1};        // or rack/macro index, depending on kind
    int slot{-1};
    std::uint64_t instance{};   // plugin target
    juce::String parameterId;
};
```

Keep the existing lock-free publish/consume model: the UI writes a mapping, the
audio/MIDI callback reads an atomic index and posts an action. Do not put
`juce::String` on the callback path; resolve `parameterId` to an integer slot on
the message thread and publish that.

Add an optional MCU/HUI profile that maps faders, pans, transport and the
scribble strip onto the same targets. Device profiles are code, not data.

Mappings are project-scoped in v1 because plugin targets use project instance
ids. A future global default can layer on top.

### 4.3 Runtime

- Extend `MidiControllerProfile::translate` (`src/MidiControllerProfile.h:85`)
  so pads/knobs/buttons resolve through the target table rather than a fixed
  action index.
- `MidiControllerMappings::processCC` (`src/MidiControllerMappings.h:38`) keeps
  edge detection and conflict clearing, but returns a `ControllerTarget` slot.
- A message-thread dispatcher turns a slot into the existing command
  (`SetTrackVolume`, `SetTrackPan`, `SetTrackMute`, `SetTrackSolo`,
  `SetTrackSend`, `SetAutomationPoint` or a plugin-parameter command), so
  controller moves are undoable like any other edit.
- For continuous controls, use the existing coalescing key support in
  `CommandEngine::execute` (`src/CommandEngine.h:769`) so a fader drag is one
  undo step.

### 4.4 Commands

| Name | Arguments | Effect |
| --- | --- | --- |
| `MapController` | `target`, `track`, `slot`, `instance`, `parameterId`, `channel`, `controller` | Binds a MIDI message to a target |
| `ClearControllerMapping` | `channel`, `controller` | Removes a binding |

### 4.5 Format and migration

- Bump to format 63.
- Save the mapping table only when non-empty; absent means the legacy five
  scene actions, which are migrated into the new table on load.
- Validate that a plugin target names a device that exists in the project; drop
  stale targets on load rather than failing the file.

### 4.6 Tests

- `MidiControllerMappingsTests`: existing five-action behaviour preserved;
  learn, conflict clearing, and no allocation in `processCC`.
- `ControlSurfaceTests`: a fader maps to track volume and is one undo step; a
  knob maps to a plugin parameter; a stale plugin target is ignored.
- `McuProfileTests`: note/CC decoding for fader, pan, transport and button.
- `SessionProjectTests`: legacy project loads with migrated mappings; round trip.

### 4.7 Acceptance

- A generic controller can learn a fader, a pan and a plugin parameter, and each
  move is undoable.
- An MCU surface drives eight faders and transport.
- Unplugging the surface leaves the project unchanged.

### 4.8 Risks

- Feedback to motorised faders is not in v1; note it in the UI.
- HUI is undocumented; implement MCU first and treat HUI as best-effort.

## 5. WS-4: Export options

### 5.1 Goal

The user can choose sample rate, bit depth, format, dither and render range
instead of the fixed 48 kHz / 24-bit stereo WAV.

### 5.2 Data model

Extend `WavExportOptions` (`src/WavExport.h:23-30`):

```
enum class ExportFormat { wav, flac, aiff };
struct ExportSettings {
    int sampleRate{48000};     // 44100, 48000, 88200, 96000
    int bitDepth{24};          // 16, 24, 32 (float only for wav)
    ExportFormat format{ExportFormat::wav};
    bool dither{true};         // applied only when reducing to 16 or 24 bit
    bool normalize{false};
    std::int64_t fromTick{0};
    std::int64_t toTick{-1};
    bool valid() const noexcept;
};
```

Add `ExportSettings exportSettings{};` to the document so the choice persists,
and pass it through `WavExportOptions`.

### 5.3 Runtime

- Parameterise `openExportWriter` (`src/WavExport.h:62-68`): sample rate, channel
  count, bit depth and format instead of the literals.
- Replace `constexpr double exportRate = 48000.0` (`:97`) with
  `options.settings.sampleRate`, and use it everywhere the function currently
  uses `exportRate`, including `exportFrameCount` and the tail calculation.
- The render path prepares a fresh `ToneEngine` at 48 kHz in two places
  (`src/MainComponent.h:1814` and the plugin restore at `:1820-1821`). Thread
  the chosen rate through `prepare()`, `PluginHost::restore(...)` and
  `restoreRackChannels(...)`; a mismatch is a bug, not a resample.
- Add a dither stage at the final bit-depth reduction. Keep it off for 32-bit
  float.
- Keep 48 kHz / 24-bit stereo as the default so stems and existing tests are
  unchanged.

### 5.4 Commands

| Name | Arguments | Effect |
| --- | --- | --- |
| `SetExportSettings` | `sampleRate`, `bitDepth`, `format`, `dither`, `normalize` | Stores the project's export defaults |

The actual export stays a UI action (it writes files); the command only changes
saved settings.

### 5.5 Format and migration

- Bump to format 64.
- Write `exportSettings` only when it differs from the default.
- Validate the rate/bit-depth/format combinations; refuse float for FLAC/AIFF if
  the writer does not support it.

### 5.6 Tests

- `ExportFormatTests`: each rate and bit-depth writes a valid file of the
  expected length and header.
- `DitherTests`: 16-bit output is dithered; 32-bit float is untouched.
- `DeterministicStreamedExportTests`: still bit-identical at the default
  settings.
- `SessionProjectTests`: default project loads as 48/24 WAV; round trip of a
  non-default setting.
- Integration: export at 44.1 kHz with a plugin, and confirm the plugin was
  prepared at 44.1 kHz.

### 5.7 Acceptance

- Exporting at 44.1/16, 48/24 and 96/32 produces files that open in a third-party
  editor at the stated format and length.
- Existing stem export is unchanged at defaults.

### 5.8 Risks

- Plugins may not support every rate; report a clear error rather than silently
  resampling.
- Dither changes null-test expectations; keep it off in the deterministic tests.

## 6. WS-5: Automation write, latch and touch

### 6.1 Goal

Users can record automation by moving a control during playback, in write,
latch and touch modes, and choose more than linear/hold curves.

### 6.2 Data model

Extend `automation::Curve` (`src/Automation.h:17`) with `exponential` and
`bezier`, and extend `Point` with control handles for bezier (two floats,
defaulted). Keep `Lane::valueAt` (`:47`) allocation-free and branch-light; add
the new interpolation cases there and in `automation_edit::refusal`
(`src/AutomationCommands.h:133`).

Add a per-lane mode:

```
enum class WriteMode { read = 0, write = 1, latch = 2, touch = 3 };
```

Store it on `automation::Lane`, `ParameterLane` and `MacroLane`, defaulting to
`read`. This is a document field, not a transient UI flag, so it survives save
and undo.

### 6.3 Runtime

- Add an `AutomationWriter` on the message thread. While the transport plays and
  a lane is armed, it samples the target at a fixed UI tick (30 Hz) and appends
  points to a staging lane. Track volume/pan/send read from `TrackControls`
  (`src/TrackMixer.h:95`); plugin parameters read through
  `PluginHost::parameterValue` (`src/PluginHost.h:331`); macros read from the
  rack state.
- On stop, or on release for touch, commit the staging lane as one undo step:
  either a batch of `AddAutomationPoint`, or one new `WriteAutomationLane`
  command that replaces the range. Prefer the single command so the undo label
  is meaningful and the range replace is atomic.
- Modes:
  - **write**: replace existing points in the touched range while the control
    moves.
  - **latch**: start writing on first touch and keep writing the last value
    until stop.
  - **touch**: write only while touched; on release, return to the previous
    value and stop writing.
- Do not write on the audio thread. The writer only reads atomics and the
  document on the message thread.

### 6.4 Commands

| Name | Arguments | Effect |
| --- | --- | --- |
| `SetAutomationMode` | `track`, `parameter`, `instance`, `parameterId`, `stage`, `rack`, `macro`, `mode` | Sets read/write/latch/touch for a lane |
| `WriteAutomationLane` | `track`, `parameter`, ..., `fromTick`, `toTick`, `points` | Replaces a range with recorded points, one undo step |

`WriteAutomationLane` is not scriptable if it carries a large point array; follow
the existing "takes prepared data" pattern used by `PasteRackSteps`
(`src/CommandScript.cpp:444`).

### 6.5 Format and migration

- Bump to format 65.
- New curves and modes are written only when not the default; an absent mode is
  `read`, an absent curve is `linear`, so old files are unchanged.
- Validate bezier handles and that a mode is in range.

### 6.6 Tests

- `AutomationTests`: exponential and bezier evaluation at known samples;
  endpoints and single-point lanes.
- `AutomationWriteTests`: write replaces the range; latch holds after release;
  touch restores the prior value; each commit is one undo step.
- `AutomationCommandTests`: `SetAutomationMode` round trip and refusal; stale
  plugin targets refused.
- `SessionProjectTests`: format 64 loads all lanes as read/linear; format 65
  round trips modes and curves.
- Real-time check: playback with an armed lane makes no allocation in the
  callback.

### 6.7 Acceptance

- Recording a fader move in touch mode produces a curve that plays back the same
  gesture, and releasing restores the previous value.
- Latch keeps the final value after release.
- Write replaces the range without leaving old points behind.

### 6.8 Risks

- Plugin parameter writes depend on the plugin reporting values promptly; sample
  at UI rate, not audio rate.
- Touch restore must be captured before the first written point, or the return
  value is lost.

## 7. Format version plan

One bump per merged workstream keeps migrations small and reviewable.

| Version | Workstream | New saved fields |
| --- | --- | --- |
| 61 | WS-1 MIDI output | track `midiOut` |
| 62 | WS-2 Sync | project `sync` |
| 63 | WS-3 Control surfaces | project controller mappings |
| 64 | WS-4 Export options | project `exportSettings` |
| 65 | WS-5 Automation modes | lane `mode`, new curves, bezier handles |

Rules for every bump:

- Serialize only non-default values, matching `drum`/`strings`
  (`src/SessionProject.h:575-577`).
- Parse new fields only when `formatVersion >= N`; absent means the default.
- Extend `SessionProjectData::valid()` for the new fields.
- Add a fixture test that loads the previous format and a round-trip test for
  the new one.
- Never renumber or reuse a version. The parser rejects newer files by design,
  so a downgrade is a clear error, not silent data loss.

## 8. Test matrix

| Layer | What it proves |
| --- | --- |
| Unit | Pipe ordering and overflow, clock maths, curve evaluation, settings validation |
| Command | Name stability, argument round trip, refusal, `preview == execute`, one undo step |
| Project | Old-format load, new-format round trip, validation rejects bad data |
| Integration | Device connect/disconnect, sync follow, controller mapping, export at each format |
| Real-time | No allocation, lock, I/O or blocking call in the audio callback |
| Manual | Hardware synth sync, MCU surface, third-party editor opens the export |

## 9. Pull-request plan

Each PR is independently reviewable and merges behind the others only where
noted.

1. **PR-1, MIDI output core.** Pipe, device manager, note funnel refactor,
   `SetTrackMidiOutput*`, format 61. No sync dependency.
2. **PR-2, Sync.** Depends on PR-1 only for per-output clock flags; Link behind
   `ALIEN_ENABLE_LINK`. Format 62.
3. **PR-3, Control surfaces.** Depends on the command dispatcher; MCU profile
   can follow in the same PR or a second one. Format 63.
4. **PR-4, Export options.** Independent; touches `WavExport.h` and the two
   render preparation sites in `MainComponent.h`. Format 64.
5. **PR-5, Automation modes.** Independent of PR-1..4 except that it reuses the
   command checklist. Format 65.

Recommended merge order: 1, 4, 5, 3, 2. PR-1 and PR-4 remove the most friction;
PR-2 is the riskiest dependency and should land when the others are stable.

## 10. Open questions

- Should external-instrument tracks return hardware audio through the track
  input in v1, or is MIDI-only plus a separate audio track acceptable? MIDI-only
  is smaller and still useful.
- Should controller mappings be project-scoped (v1 proposal) or global with a
  project override?
- Does the export dialog need batch/stem selection in this pass, or only the
  format settings?
- For Link, is an optional build acceptable for release binaries, or should the
  official build ship with it on?
