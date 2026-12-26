# PARITY-38: ARA crossfade tail follow-ups

Follows PR 1099 (the outgoing tail of a crossfade between ARA-rendered clips). Three gaps were listed; one is closed.

## Already on main

A crossfade from an engine-played clip into an ARA-rendered one: commit 54430a49 (`fadeIntoRendered` in ToneEngine,
TimelinePlaybackTests). Nothing to do here.

## 1. Export and freeze have a test of their own

Export and freeze do not reuse the live plug-in. They restore the racks into a fresh `PluginHost` on a fresh
`ToneEngine`, give a fresh `ara::Coordinator` the song (document before the first prepare), then call
`exportArrangementWav`, with `freezeTrack` set for a freeze.

Test, in `tests/SandboxAraTests.cpp`: a project with the ARA test plug-in on a track and two clips that crossfade,
run through exactly those steps, once as an export and once as a freeze. Read the WAV back and compare the samples
before, inside and after the crossfade with the equal-power sum of both clips. If it fails, fix what it finds.

## 2. The tail instance follows the insert's settings as they change

Today the second instance copies the insert's state only when the song is published or the audio is prepared.

- New `src/AraTailMirror.h`: listens to every parameter of the insert and sets the same parameter (by index) on the
  tail instance. Attached when the tail instance is made, detached before it goes. No JUCE message loop needed.
- A plug-in that changes something that is not a parameter (a program, internal state) tells the host through
  `audioProcessorChanged`; the mirror then marks the state stale, and the worker copies the whole state at its next
  message-thread turn with the audio lock held.
- Test, `tests/AraTailMirrorTests.cpp`, with two in-process test processors: a parameter change reaches the second
  one at once; a non-parameter change marks the state stale; after detach nothing is forwarded.

The ARA SDK test plug-in has no parameters, so the worker's use of the mirror is covered by the unit test and by the
existing SandboxAraTests still passing, not by a rendered-sample test.

## Done means

- Both tests fail before their change (or, for item 1, show whether export and freeze were already right) and pass after.
- `docs/changes/` note under checklist row PLUG-01, checked with `python tools/fold_change_notes.py --check` before each push.
- Builds through `tools/agent_build.sh`; Release exe copied to `build-test/current`.
- PR `PARITY-38: ...` opened as a draft first, merged when the Debug `build` job is green.

Not covered: listening, a commercial ARA plug-in.
