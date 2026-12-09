# External Clock and Network Synchronization Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox syntax for tracking.

**Goal:** Synchronize Alien Studio transport with Ableton Link, MIDI Clock, MTC/SMPTE, and OSC using bounded real-time-safe handoffs.

**Architecture:** Add a source-arbitrating sync service that owns protocol adapters and publishes validated commands through a fixed-capacity lock-free mailbox to ToneEngine. Keep network/device lifecycle and UI on non-audio threads; derive MIDI Clock from sample/tick boundaries and pass timestamped messages through the existing MIDI output worker.

**Tech Stack:** C++20, JUCE 8 MIDI and OSC, Ableton Link 4.1.1 C++ library, CMake, existing CTest targets.

**Spec:** docs/superpowers/specs/2026-12-08-external-clock-sync-design.md

## Global Constraints

- Preserve the working 16-step prototype and existing CMake configuration.
- No blocking I/O, heap allocation, locks, or logging in audio callbacks.
- Keep MIDI/audio processing separate from GUI; use deterministic scheduling and explicit note-off handling.
- Do not edit docs/ROADMAP.md or docs/FEATURE_CHECKLIST.md; add one feature note under docs/changes/.
- Pin Link source and include its GPL notice in release materials.

## Review Focus

- F8 concurrent with channel messages or device reset: route only to sync, never change note gates.
- MIDI jitter, missing pulses, implausible bursts: reject invalid tempo without erratic transport movement.
- Stop, seek, loop, tempo change, output reset: discard stale clock pulses and retain deterministic phase.
- MTC drop-frame and incomplete quarter-frame sequences: invalid timecode never seeks transport.
- OSC malformed/high-rate traffic: bound processing and restrict configured peers.
- Link peer arrival/removal during playback: no blocking callback and deterministic source-loss policy.

---

### Task 1: Protocol-neutral transport sync core

**Files:** Create src/ExternalSyncEngine.h and tests/ExternalSyncTests.cpp; modify src/ToneEngine.h, src/ToneEngine.cpp, CMakeLists.txt.

**Interfaces:** Fixed-capacity SPSC mailbox of SyncCommand {generation, action, position, tempo, flags, timestamp}; bounded audio-side consume; source enum internal, midiClock, abletonLink, mtc, osc. No heap ownership or protocol virtual calls in the audio callback.

- [ ] Add tests for generation invalidation, full queue, ordering, source switch, and block-boundary application.
- [ ] Run focused tests and observe intended failures.
- [ ] Implement mailbox and transport command application; retain project tempo on source loss.
- [ ] Run ExternalSyncTests and related ToneEngine transport tests.
- [ ] Commit as feat: add real-time-safe transport sync core.

### Task 2: MIDI real-time input and clock output

**Files:** Create src/MidiClockSync.h and tests/MidiClockSyncTests.cpp; modify src/MidiInputEngine.h, src/MidiInputPanel.h, src/MidiOutputEngine.h, src/MidiOutputPanel.h, src/ToneEngine.h, src/ToneEngine.cpp, tests/MidiInputTests.cpp, tests/MidiOutputTests.cpp, CMakeLists.txt.

**Interfaces:** Separate bounded real-time input path for F8/FA/FB/FC, never passed to MidiNoteState. MidiClockSync accepts timestamped statuses and produces bounded sync commands/due pulses. Generalize MidiOutputPipe.Event fixed payload from 3 to 16 bytes; validate one-byte real-time, two-byte quarter-frame, and explicitly allowed MTC full-frame SysEx messages separately from channel voice validation.

- [ ] Test parser routing, tempo/phase estimate, jitter and interval bounds, start/continue/stop, block-size-independent pulses, one-byte event ordering, 10-byte full-frame SysEx, and stale-event discard.
- [ ] Run focused tests and observe intended failures.
- [ ] Implement clock estimator and output scheduler using existing worker queue.
- [ ] Run MIDI input/output/clock tests and ToneEngine transport coverage.
- [ ] Commit as feat: synchronize transport with MIDI clock.

### Task 3: Ableton Link peer adapter

**Files:** Create src/AbletonLinkAdapter.h and tests/AbletonLinkAdapterTests.cpp; modify CMakeLists.txt, THIRD_PARTY_NOTICES.md, src/ExternalSyncEngine.h, src/SyncSettingsPanel.h, src/ShellPanels.h, src/TopBar.h, src/MainComponent.h.

**Interfaces:** Pin Ableton Link 4.1.1 with recursive submodule retrieval as needed, disable examples/tests, and link only required library targets. Adapter publishes tempo/beat/phase and optional start/stop through SyncCommand; status/peer count is read outside the audio callback. Link enable and Link transport-sync enable are independent.

- [ ] Add fake session tests for tempo, phase, peer loss, enable/disable, and transport-sync-off.
- [ ] Configure Link dependency and verify its license/notice.
- [ ] Implement adapter and Link toggle/status UI; keep network calls off the audio callback.
- [ ] Build app and run adapter/core tests; record a real two-peer check as pending if unavailable.
- [ ] Commit as feat: add Ableton Link synchronization.

### Task 4: MIDI Time Code and SMPTE

**Files:** Create src/MtcCodec.h, src/MtcSync.h, tests/MtcCodecTests.cpp; modify src/MidiInputPanel.h, src/MidiOutputPanel.h, src/ExternalSyncEngine.h, src/SyncSettingsPanel.h, CMakeLists.txt.

**Interfaces:** Support 24, 25, 30000/1001 drop-frame, and 30 fps. Decode quarter-frame and full-frame locate into validated absolute frames. Convert frames to Song playhead time while retaining project tempo map as beat timing. Emit quarter-frame sequences and full-frame locate on seek/start as specified. Use the 16-byte pipe payload from Task 2 for full-frame messages.

- [ ] Test rates, drop-frame boundaries, round trips, malformed/incomplete sequences, locate, and timecode loss/holdover.
- [ ] Run MtcCodecTests and observe intended failures.
- [ ] Implement codec, bounded input assembly, and output scheduler.
- [ ] Run MTC and related transport tests.
- [ ] Commit as feat: add MTC SMPTE synchronization.

### Task 5: OSC adapter and control contract

**Files:** Create src/OscSyncAdapter.h, docs/OSC_TRANSPORT.md, tests/OscSyncTests.cpp; modify src/ExternalSyncEngine.h, src/SyncSettingsPanel.h, CMakeLists.txt.

**Interfaces:** Implement /alien/transport v1 from the design. Bind JUCE OSC receiver/sender outside audio callback. Apply configured peer/port policy, independent input/output enables, validation, and rate limiting before publishing SyncCommand.

- [ ] Test address/argument shapes, type/range errors, peer filtering, burst limits, outbound state, and shutdown.
- [ ] Run OscSyncTests and observe intended failures.
- [ ] Implement OSC service and settings.
- [ ] Run OSC tests and build the app.
- [ ] Commit as feat: add OSC transport sync.

### Task 6: Settings, persistence, and release validation

**Files:** Modify src/SessionProject.h, src/SessionProject.cpp, src/SyncSettingsPanel.h, src/ShellPanels.h, src/TopBar.h, src/MainComponent.h; create src/SyncSettingsPanel.h and docs/changes/T1-01-external-clock-sync.md; update tests/SessionProjectTests.cpp and CMakeLists.txt.

- [ ] Test defaults, settings round trips, disconnected identifiers, source selection, Link toggle, protocol toggles.
- [ ] Implement Sync settings UI and project serialization while preserving existing per-track sendClock behavior.
- [ ] Run targeted tests, full CTest suite, Windows x64 Debug and Release builds.
- [ ] Check Link peers, MIDI Clock hardware, MTC, OSC where available; distinguish unavailable checks in the report.
- [ ] Add one change note; do not edit roadmap/checklist.
- [ ] Commit as feat: complete external transport synchronization.

## Completion

The feature is ready for a draft PR only after focused tests and required builds pass. The PR must report which physical-device/network runtime checks were performed and which remain unverified.
