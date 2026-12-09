# External Clock and Network Synchronization Design

## Goal

Keep Alien Studio transport aligned with external MIDI devices and network peers through Ableton Link, MIDI Clock, MTC/SMPTE, and OSC. Preserve sample-accurate tempo-map behavior and never make the audio callback wait on a network or device operation.

## Current architecture

- ToneEngine owns playback and advances Session beats or Song ticks in the audio callback. Song tempo changes are handled at sample boundaries.
- Each external MIDI track has a MidiOutputPipe: a bounded single-producer queue written by the audio callback and consumed by a dedicated MIDI output worker. It currently accepts channel voice messages only, although each track persists a sendClock setting.
- MidiInputPanel owns the selected MIDI input device. Its device callback writes channel messages into MidiInputPipe; the audio callback consumes those messages.
- JUCE 8 is already fetched by CMake and includes MIDI and OSC modules. Alien Studio is GPL-3.0. Ableton Link upstream is GPL-2.0-or-later, compatible with this project.

## Design

### Shared transport sync core

Add an ExternalSyncEngine outside the audio callback. It owns source selection, protocol adapters, peer/device lifetimes, and sync status. A bounded lock-free mailbox publishes compact, validated transport commands to ToneEngine; the audio callback consumes a bounded number per block. Commands carry action, source generation, timestamp/beat or tick position, tempo if available, and validity flags. A source-generation change invalidates stale commands. No adapter calls ToneEngine directly or holds a lock while publishing.

The selected transport source is one of Internal, MIDI Clock, Ableton Link, MTC, or OSC. Internal is the default. A source switch, disconnect, malformed packet, or device reset stops external following, retains current project tempo, and releases pending external transport requests. Link enable controls peer participation. When selected as source, Link tempo and beat/phase drive transport. Link start/stop synchronization has its own toggle.

### MIDI Clock

Route system real-time messages from MIDI input callbacks to a dedicated sync path, never through note-state logic. Recognize F8 clock, FA start, FB continue, and FC stop. Estimate tempo from a bounded rolling interval window, reject implausible intervals, and align beat phase at 24 pulses per quarter note. MIDI Clock has no absolute bar position; Start uses configured origin, Continue preserves position.

Schedule 24 PPQN output pulses from audio sample/tick boundaries into the existing bounded MIDI output worker queue. Support one-byte system events, timestamped from the audio block clock, and send Start/Continue/Stop at transport transitions. Existing per-track sendClock enables clock for that track's selected output. Pulse generation stays deterministic across variable block sizes, tempo-map changes, seeks, loops, stop, and device reconnection. Overflow fails safe and is observable outside the audio thread.

### Ableton Link

Use the upstream C++ Link library pinned to a stable 4.x release and configured in CMake with examples/tests disabled. Do not use the proprietary LinkKit SDK. Query/commit session state at defined audio-block boundaries using monotonic block timestamps; peer discovery and UI status stay on a worker/message thread. Keep all crossings bounded and real-time safe. The Link toggle enables/disables participation; show peer count and status. Link is peer-based, not master/follower.

### MTC/SMPTE

Receive and send MIDI Time Code quarter-frame and full-frame locate messages. Decode 24, 25, 29.97 drop-frame, and 30 fps; validate assembled timecode and convert to/from absolute frames. MTC-follow positions the Song playhead by timecode. MTC does not carry musical tempo, so the project tempo map continues to define beat timing while the playhead follows external time. Loss of timecode freezes at last valid position and reports holdover/lost status. Output MTC uses a configured frame rate and selected MIDI output devices.

### OSC

Use JUCE OSC receiver/sender on a dedicated non-audio service thread. Define a versioned /alien/transport namespace:
- /alien/transport/start and /stop: no arguments.
- /alien/transport/continue: resumes at current position.
- /alien/transport/tempo: one finite float, BPM.
- /alien/transport/position: one finite float, quarter-note beat position.
- /alien/transport/state: outbound bundle with running state, beat position, tempo, and source name.

Accept only configured peers/ports. Validate types/ranges and rate-limit before enqueueing compact commands. UDP I/O never occurs in the audio callback. Incoming control and outgoing status have independent enables.

### UI and project settings

Add Sync settings reachable from existing MIDI/device settings and a compact Link toggle/status affordance in the top bar. Expose source, MIDI clock input device, clock output targets, Link tempo and start/stop sync, MTC device and frame rate, OSC listen/send ports and peer address, and enable toggles. Persist stable identifiers/settings in the project; disconnected devices remain recoverable configuration. Keep existing track-level MIDI sendClock behavior compatible.

## Test boundaries

- MIDI real-time parser: F8/FA/FB/FC, unsupported bytes, malformed input, and device-generation reset.
- MIDI clock estimator/phase: pulse intervals, jitter, invalid intervals, start/continue/stop, and queue overflow.
- Link adapter: fake state boundary tests plus a two-instance local check where available.
- MTC codec: all frame rates, drop-frame edges, malformed quarter-frame sequence, full-frame locate, round trips.
- OSC router: address/argument shapes, bounds, configured-peer policy, malformed messages, rate limit.
- ToneEngine handoff: start/stop/seek/tempo/position take effect at block boundaries without blocking, allocation, or locks in the callback.
- MIDI output worker: one-byte event ordering/timestamps; reset discards stale pulses after stop or device change.

## Delivery sequence

1. Shared sync engine and MIDI Clock input/output, with source arbitration and settings foundation.
2. Ableton Link integration and top-bar peer state.
3. MTC/SMPTE codec and MIDI device routing.
4. OSC adapter and documented address contract.
5. End-to-end device/network validation, test report, and draft PR.

Each stage remains testable. The final feature PR adds one new note under docs/changes/ and does not edit the roadmap or feature checklist.

## Risks and explicit semantics

- MIDI Clock has no absolute position: Start resets to configured origin; Continue preserves it.
- MTC carries frame position, not musical BPM. The project tempo map remains the beat clock while MTC repositions the playhead.
- Link and MTC/OSC add external state and device lifetime complexity; all audio callback handoffs remain bounded and lock-free.
- Release packaging includes Link's license/notice and pinned source revision.
- Windows runtime tests with physical MIDI hardware and peers are required before claiming end-to-end lock; protocol tests and compilation alone do not establish device synchronization.
