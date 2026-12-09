# External Instrument Implementation Plan (part 2 of 3)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A track whose instrument slot holds an "External Instrument" sends its notes to a hardware synth through the track's existing MIDI output, hears the synth back on a hardware audio input, and lines it up with the rest of the mix.

**Architecture:** The External Instrument is a stock processor that lives in the instrument slot (a first: stock processors so far are FX only). It reuses part 1's `HardwareIO` for the audio return and the ping, and the engine's existing per-track MIDI output pipe for the notes. Anything in the instrument slot already silences the internal synth and drum sampler (`PluginRuntime::hasInstrument`), so no new bleed logic is needed. Both devices share one hardware-link helper, pulled out of `ExternalEffect` first.

**Tech Stack:** C++20, JUCE 8, CMake. Tests are plain executables registered in `CMakeLists.txt` (see `tests/ExternalDeviceTests.cpp`).

**Spec:** `docs/superpowers/specs/2026-12-08-external-hardware-devices-design.md` (section "External Instrument (part 2)"). Part 1 plan: `docs/superpowers/plans/2026-12-08-external-audio-effect.md`.

## Global Constraints

- No allocation, locks, blocking I/O or logging in audio callbacks (AGENTS.md).
- The port and channel are the track's existing `MidiOutputTarget`, set with the existing command. The device shows them; it never stores its own copy.
- A MIDI output set without this device behaves exactly as today.
- Ping sends one note, C3 (MIDI 60), velocity 100, then the note-off; it measures when the return starts.
- A missing MIDI port or return channel leaves the track silent and says why on the device.
- The all-notes-off on stop, seek, loop wrap and device change is unchanged, and a ping in progress never leaves a note stuck.
- Offline export, stem export and freeze refuse while an active device would be rendered, naming the track and device (extends part 1's refusal to the instrument slot).
- Do not edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md`; add one note in `docs/changes/` (checklist-id FX-01 family; see `docs/changes/WS-1-external-audio-effect.md`).
- Branch is stacked on `hardware/external-audio-effect` (PR 713). Project format stays at 70 (see Ruling R1).

## Rulings in this plan (the plan's own decisions, for review)

- **R1: no format bump.** Part 1's 70 is already unmerged, so no released build exists that would drop a part 2 device. If part 2 merges separately and later than part 1 anyway, bump then. Cost if wrong: a build holding only part 1 loads a part 2 project with the device unloaded and an error, state kept.
- **R2: the device is allowed in the instrument slot only**, not in instrument layers. A layer is a second sound on the same notes; a hardware layer would also need its own MIDI channel. Cost if wrong: a user cannot layer a hardware synth over a software one; they use a second track.
- **R3: shared helper first.** Return reading, measurement state, ping detection and status wording move out of `ExternalEffect` into `HardwareLink`, with part 1's tests as the guard, so the instrument does not copy 100 lines.

## Review Focus

1. The track's MIDI output is not set, or its port is gone: the track is silent, the device says "No MIDI output set on this track" or "MIDI port not available", nothing crashes, no note is sent.
2. Playback stops, seeks, loops or the audio device changes while a ping is waiting: the ping ends as failed, the note-off is sent, the old latency is kept, no stuck note.
3. The return channel does not exist on this audio device, or returns NaN/Inf: silence for that block, never a non-finite sample in the mix.
4. The device is removed from the track: the internal synth plays again at once and the saved project has no instrument.
5. A hand-edited project puts the device in an FX slot, an instrument layer or a return/bus/master chain: it is refused with a message, the project still loads.

---

### Task 1: Pull the shared hardware link out of ExternalEffect

**Files:**
- Create: `src/HardwareLink.h`
- Modify: `src/ExternalEffect.h`
- Test: `tests/ExternalDeviceTests.cpp` (existing tests are the guard; add nothing yet)

**Interfaces:**
- Produces: `alien::HardwareLink`, holding what both devices share: return `Port`, `returnGain`, the measurement (`setMeasured`, `measuredSamples`, `measurementStale`), `offset` in ms, `targetLatency()`, `startPing/pingState/collectPing`, `status()`/`problem()` pieces that do not mention MIDI, and the ping detector `pingSample(...)` parameterised by a "click" callback so the effect sends audio and the instrument sends a note.
- Consumes: `HardwareIO` (part 1).

- [ ] **Step 1: Run the guard.** `ctest --test-dir build -C Release -R "ExternalDeviceTests|StockEffectsTests"` and keep the output. Expected: both pass.
- [ ] **Step 2: Move the shared state and methods into `HardwareLink` (header-only, same atomics and `parameters.state` mirroring pattern); `ExternalEffect` holds one and forwards.** No behaviour change; public method names on `ExternalEffect` stay.
- [ ] **Step 3: Rebuild and rerun the guard.** Expected: identical pass; if any ping or alignment assertion moves, the move changed behaviour, so fix the move.
- [ ] **Step 4: Commit** `External devices: share the hardware link`.

### Task 2: Stock instruments in the catalog and the instrument slot

**Files:**
- Modify: `src/StockEffects.h` (Info gets `bool instrument{}`; catalog entry 19 `{"externalinstrument","External Instrument",...}`; `describe` sets `isInstrument`; `create()` returns the new processor), `src/PluginHost.h` (`instantiateStock` accepts an instrument description for the instrument slot only, refuses an FX in the instrument slot and an instrument in an FX slot or layer), `src/PluginBrowser.h` (row shows "STOCK INSTRUMENT", choice goes to the instrument slot), `tests/StockEffectsTests.cpp` (count 20)
- Create: `src/ExternalInstrument.h` (class `stock::ExternalInstrument : juce::AudioProcessor, HardwareDevice`, silent for now)
- Test: `tests/ExternalDeviceTests.cpp`

**Interfaces:**
- Produces: `stock::ExternalInstrument`; `stock::Info::instrument`; the browser/add path that assigns it to a track's instrument slot.

- [ ] **Step 1: Write failing tests** `stockInstrumentLoadsInInstrumentSlot`, `stockInstrumentRefusedInFxSlot`, `stockInstrumentRefusedInLayer` (a hand-edited rack with the device in each place loads, reports a message naming the slot, and keeps the state), and update the catalog count to 20.
- [ ] **Step 2: Run them.** Expected: FAIL (no catalog entry; "Stock effects go in FX slots").
- [ ] **Step 3: Implement** the catalog entry, `instantiateStock` rules, browser row and the empty `ExternalInstrument` (stereo out, MIDI in, ignores notes).
- [ ] **Step 4: Run** `ExternalDeviceTests`, `StockEffectsTests`, `PluginPanelTests`, `PluginRuntimeTests`, `SessionProjectTests`. Expected: pass (the generic tests that loop over every catalog entry may need a skip for instruments: rule and ledger it).
- [ ] **Step 5: Commit.**

### Task 3: Return, latency, status and synth silence

**Files:**
- Modify: `src/ExternalInstrument.h`, `src/PluginRuntime.h` (bind the device to its track), `src/PluginHost.h` (`poll()` collects pings and re-reserves alignment for the instrument slot too)
- Test: `tests/ExternalDeviceTests.cpp`, `tests/ToneEngineTests.cpp`

**Interfaces:**
- Produces: `ExternalInstrument::setReturnPort/returnPort`, `returnGain`, `offset`, `targetLatency()`, `status()`, `problem()` ("No MIDI output set on this track", "MIDI port not available", "Input n is not available", "Shared with another device"); the instrument output is the return times its gain, delayed by nothing (the host aligns other tracks to its latency).

- [ ] **Step 1: Write failing tests:** `instrumentReturnsHardwareAudio` (loopback delay line, stereo and mono returns), `instrumentLinesUpWithDirectTrack` (a track with the device and a software track play the same click; they match to the sample once the host has aligned), `internalSynthStaysSilent` (engine test: a track with the device and a MIDI note plays nothing from the synth or drum sampler), `removingDeviceBringsSynthBack`, `missingReturnChannelIsSilentAndSaysWhy`, `nonFiniteReturnIsSilence`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement** return reading through `HardwareLink`, the latency report, `status()`/`problem()`, and the runtime/host changes.
- [ ] **Step 4: Run** `ExternalDeviceTests`, `ToneEngineTests`, `PluginRuntimeTests`, `MixerRoutingTests`. Expected: pass.
- [ ] **Step 5: Commit.**

### Task 4: Notes to the port, and the ping note

**Files:**
- Modify: `src/HardwareIO.h` (a note sink: `void (*sendNote)(void* context, int track, int note, float velocity, bool on, int sampleOffset)`, its `context`, and `bool midiReady(int track)`), `src/ToneEngine.cpp` (binds the sink to `sendExternalTrackNote` and `midiOutputActive`), `src/ExternalInstrument.h`
- Test: `tests/ExternalDeviceTests.cpp`

- [ ] **Step 1: Write failing tests:** `onePlayedNoteReachesThePortOnce` (note-on and note-off each arrive exactly once with the track's channel, none doubled by the device), `pingSendsC3AndMeasuresReturn` (known delay, to the sample, across block boundaries), `pingTimesOutOnSilenceAndSendsNoteOff`, `ping-with-no-midi-output-fails-with-message`, `transportStopDuringPingEndsItAndSendsNoteOff`, `audioDeviceRestartDuringPingEndsItAsFailed`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement** the sink, the ping note (note-on at the start of the measuring phase, note-off when the return is heard or on timeout/cancel), reusing part 1's noise window, in-flight wait and "sooner than one buffer is not the click" rules from `HardwareLink`.
- [ ] **Step 4: Run** `ExternalDeviceTests`, `ToneEngineTests`, `MidiOutputTests` (name as in `CMakeLists.txt`). Expected: pass; the existing all-notes-off tests unchanged.
- [ ] **Step 5: Commit.**

### Task 5: The device window

**Files:**
- Modify: `src/StockEffectEditors.h` or a new `src/ExternalInstrumentEditor.h` (follow `ExternalEditor`), `src/MainComponent.h` / `src/PluginPanel*` (the path that opens a slot's window must open this editor for the instrument slot)
- Test: `tests/PluginPanelTests.cpp`

- [ ] **Step 1: Find how the instrument slot's window opens** (`grep -n "openEditor\|createEditor" src/Plugin*.h src/MainComponent.h`) and write failing tests: the editor opens for the instrument slot, shows MIDI port and channel read from the track's target, has a Return menu, return gain, offset, Ping, and one status line.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement** the editor like `ExternalEditor` (640 wide, accent, `addKnob`/`layoutKnobs`, 32 px menu row, `ui::drawCaption`), with a read-only MIDI line "MIDI OUT: <port> ch <n>" and a menu/button that opens the track's existing MIDI Out panel rather than a second copy of the settings.
- [ ] **Step 4: Run** `PluginPanelTests`, `StockEffectsTests`. Expected: pass. Screenshot the window and compare it with `ExternalEditor`'s (as in part 1).
- [ ] **Step 5: Commit.**

### Task 6: Export and freeze refuse the instrument slot, and the change note

**Files:**
- Modify: `src/WavExport.h` (`externalDeviceBlockingRender` also checks each track's instrument slot, except for a frozen track whose rack is replaced by its frozen audio), `docs/changes/` (new note)
- Test: `tests/ExternalDeviceTests.cpp`

- [ ] **Step 1: Write failing tests:** `exportRefusesActiveInstrument` (names the track and "External Instrument"), `exportAllowsBypassedInstrument`, `stemsAndFreezeRefuseInstrument`, `projectWithoutDevicesExportsAsBefore`.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement** the check, then write the change note (one new file; run `python tools/fold_change_notes.py --check`).
- [ ] **Step 4: Run** `ExternalDeviceTests`, `ExportFormatTests`, `ProjectControllerTests`, `SessionProjectTests`. Expected: pass.
- [ ] **Step 5: Commit.**

### Task 7: Everything, a test build, and the pull request

- [ ] **Step 1: Full Release build and `ctest`** at low load (memory: `--parallel 1 -- -p:CL_MPCount=1`, one target at a time). Expected: every test program passes; name any failure.
- [ ] **Step 2: One independent whole-branch review** on the most capable model that has credits; fix Critical/Important with a failing test first; ledger the rest.
- [ ] **Step 3: Copy the Release exe to `C:/Users/ryans/AlienStudio/build-test/external-instrument/`.**
- [ ] **Step 4: Push `hardware/external-instrument`, open the PR against `hardware/external-audio-effect`'s successor on `main` (or against `main` once #713 merges), listing as unverified: real MIDI timing and jitter, how a hardware synth sounds in time, round-trip accuracy, driver latency.**
