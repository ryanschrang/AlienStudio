# Out-of-process plugin hosting (roadmap 8.2)

Goal: a plugin that corrupts the heap, hangs or crashes on its own thread must cost the user one
plugin, never the session or unsaved work. `FaultGuard.h` already contains the common faults on the
calling thread; it cannot contain heap corruption, a crash on a plugin-owned thread or a fail-fast
exit, and it cannot recover from a hang. Only a process boundary does.

## Shape

```
host process                                      worker process (one per sandboxed plugin)
  audio thread ── HostPort::exchange ──┐          ┌── WorkerPort ── plugin (VST3 now, CLAP next)
                                       ▼          ▲
            shared memory:  [audio host->worker ring] [audio worker->host ring]
                            [event host->worker ring] [event worker->host ring]
                            [header: heartbeats, state, generation, shutdown]
  message thread ── Sandbox::poll ── Watchdog ── WorkerProcess (start / kill / restart)
```

* One worker per plugin instance (a crash takes out that plugin only).
* The audio exchange is **synchronous with a deadline**: the host sends block N, waits at most the
  deadline for block N's answer, and on a miss outputs silence and counts a dropout. This keeps
  latency at zero extra blocks and makes failure local to one block. Latency compensation (letting
  the worker run one block behind, reported to `PluginRuntime`'s alignment) is a later option.
* **One deadline per audio callback** (PLUG-01, `src/CallbackDeadline.h`): the engine starts it at the
  top of the device callback at 75% of the callback's length, and every sandboxed plugin waits only
  for what is left of it, so any number of stalled workers cost one wait. Late blocks are counted.
  Only the first late plugin of a callback is held responsible, since it may have used up the time of
  the others. Late audio adds up and punctual audio works it off at a quarter of its length; at half a
  second owed the plugin is bypassed (an effect passes its input on, an instrument is silent) and the
  user is told once. Lateness while the worker answers a request of the host's (a state save, an ARA
  edit) is counted but not held against the plugin. The plugin is tried again when it is prepared or
  loaded again or its worker is replaced. An offline render waits up to 2 s per block and never bypasses.
* Rings are single-producer single-consumer, framed, lock-free and wait-free; push and pop allocate
  nothing, lock nothing and make no system call (tested).
* The host never waits for a dead worker: `HostPort::setAvailable(false)` makes `exchange` return
  silence immediately. The supervisor only touches the rings after the audio thread has left
  `exchange` (`busy()`), then resets them and starts a replacement on the same channel, so the audio
  thread's `HostPort` stays valid across restarts.
* Health: the worker raises a heartbeat every loop pass. `Watchdog` turns (heartbeat, process alive,
  clock) into starting / healthy / stalled / dead. A dead or stalled worker is replaced (a stalled
  one is killed first).
* Orphans: on Windows the worker is in a kill-on-close job object, and the worker exits itself if the
  host's heartbeat stops. Neither depends on the other.
* Crash dialogs: the worker sets `SEM_NOGPFAULTERRORBOX` so nobody has to click one.

## Delivered in part 1 (`src/SandboxTransport.h`, `tests/SandboxTransportTests.cpp`)

The transport only: rings, shared block, `HostPort`, `WorkerPort`, `Watchdog`, `WorkerProcess`,
`Sandbox`. No plugin is loaded and nothing in the application uses it yet; no project format change.

Tested on Windows with a real second process (this test program started with `--worker`): 300 blocks
round-trip; a worker that really dereferences null is detected (exit code `0xC0000005`), silence plays
meanwhile and a replacement serves correct audio again; a worker that really hangs is killed and
replaced; a worker whose host went quiet exits by itself.

## Delivered in part 2 (`src/SandboxProtocol.h`, `src/SandboxPlugin.h`, `src/SandboxPluginWorkerMain.cpp`)

Worker + first host use (B7 slice):

* `AlienPluginWorker` loads one **VST3 effect** via the existing `instantiatePlugin` path, serves
  audio on `WorkerPort`, and answers `load` / `prepare` on the event rings.
* Host `SandboxedPlugin` (`AudioProcessor` proxy) owns a `Sandbox`, exchanges audio on the audio
  thread, and is polled from `PluginHost::poll`.
* Opt-in: Scan menu **Run effect plugins in a separate process (experimental)** sets
  `PluginHost::sandboxEnabled` (default off). Stock devices stay in-process. (Instruments: see part 3 below.)
* `SandboxPluginTests` load `AlienTestPlugin` through the worker.

Still deferred in this part: MIDI for instruments, editors, parameter/state queries over the event
ring, auto-restart with state restore, AU/CLAP workers.

## Delivered in part 5: state on crash (`src/SandboxPlugin.h`, `src/SandboxProtocol.h`, worker)

* New messages: `getState` (host to worker) and `state` (worker to host, base64). A worker whose plugin
  crashes while saving exits, like a crash while processing.
* The host asks for the state every 5 s (150 ms wait, message thread) and whenever the project saves
  (`getStateInformation`, 250 ms wait, message thread only), so a saved project holds the live settings
  and not the state the plugin was loaded with. A state too large for the event ring is skipped; the
  last copy that fit stays.
* When the worker dies or stalls, `SandboxedPlugin::service()` restarts it and walks load (with the last
  state) -> prepare -> ready one step per call, never blocking the message thread. Audio is silence
  meanwhile. At most 3 restarts in 60 s; after that the slot is faulted as before.
* Stale queue (was an open question): decided that the host restarts the worker. A stall already ends in
  a kill and a replacement, and a restart resets the rings and the sequence, so no stale block is served.
* Held notes after a restart: see part 3 below (the replacement starts with all-sound-off and all-notes-off).

Not verified: built and run on Windows (`SandboxPluginTests` has a real crash and restore case).

## Delivered in part 3: instruments and MIDI (`src/SandboxTransport.h`, `src/SandboxProtocol.h`, `src/SandboxPlugin.h`, worker)

* **MIDI rides in the audio frame.** The event ring has one producer (the message thread), so the audio thread
  cannot push MIDI there. Each host-to-worker audio frame now carries `BlockHeader::midiBytes` bytes of MIDI after
  its samples (`uint32 sample offset, uint16 length, bytes` per event; `ChannelConfig::midiBytes` sets the room, 16 KB
  for instruments, 0 for effects). The worker therefore sees exactly this block's events at their sample positions,
  and nothing needs a lock or an allocation. Protocol version is now 2.
* **Instruments.** `instantiateSandboxedPlugin(..., instrument = true)` loads a VST3 instrument in the worker. The
  proxy reports a stereo output only and `acceptsMidi()`. Only the instrument's main stereo output comes back: an
  instrument with aux or extra outputs loses them in the sandbox (keep those in-process). MIDI output from an
  instrument is not carried back yet.
* **Opt-in.** Scan menu **Run instrument plugins in a separate process (experimental, stereo output only)** sets
  `PluginHost::sandboxInstruments` (default off, separate from the effects switch). Already loaded slots are not moved.
* **Stuck notes.** The proxy keeps no copy of held notes; it makes sure note-offs are never lost:
  * A block the worker never received (ring full) hands its note-offs and all-notes-off to the next block.
  * An event that does not fit the block's MIDI room is dropped and counted (`droppedMidiEvents()`); if it was a
    note-off it is carried to the next block like the case above. Overflow of the carry list (128) sends
    all-sound-off and all-notes-off on every channel at the start of the next block.
  * While the worker is down every block ends in `unavailable`, which arms a panic: the first block that reaches the
    replacement starts with all-sound-off and all-notes-off on all 16 channels. Notes begun before the crash are not
    replayed (the replacement never saw their note-on), so their later note-offs are harmless.
* **Tests.** `SandboxTransportTests` covers the frame format, the room limit and no allocation (run on Linux, passes).
  `SandboxPluginTests` loads the test plugin as a synth: a note placed 200 samples into a block starts there, holds,
  and a note-off ends it; and a worker that crashes with a note held is replaced without a stuck note.

Not verified: the JUCE side (`SandboxPlugin.h`, worker, `SandboxPluginTests`) has not been built or run; only the
transport and protocol were compiled and tested (Linux, g++).

## Next parts

3. **Fuller host integration** (instruments and MIDI delivered, see above; still open): proxy
   presets/automation/state; keep one code path in `PluginHost` for editors and automation; aux outputs and
   instrument MIDI output.
4. **Editor windows**: the worker owns the editor window and the host shows it as a child window
   (Windows: parented HWND), or the worker shows its own top-level window first.
5. **State on crash** (delivered, see above): the host keeps the last saved plugin state (the existing project autosave plus a
   periodic `getStateInformation` snapshot) so the replacement worker is restored to it. Held MIDI notes
   are not replayed; the host sends explicit note-offs to the replacement before its first block.
6. **CLAP** as a second format running through the same worker, then **ARA2** (needs its own SDK
   license check and a document-controller model the timeline does not have yet). AU workers when
   macOS hosting is enabled.

## Open questions

* ~~After a stall the host's queue can be full of stale blocks.~~ Decided in part 5: the host restarts.
* Cost: one process per plugin means memory and start-up time for large racks. Possible: share one
  worker across instances of the same plugin vendor (weaker isolation) as a setting.
* Latency: synchronous exchange adds one IPC round trip per block (measured under 0.4 ms worst case in
  the transport test on the development PC, not under plugin load). A worker running one block ahead
  would tolerate more jitter at the cost of one block of reported latency.
* Linux and macOS paths (`shm_open`, `posix_spawn`) are written but untested.
