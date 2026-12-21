# Steps page note grid (PROD-01, PR 1) Implementation Plan

**Goal:** draw the 16-step melody and its velocities on a grid instead of one pad and two sliders.
**Spec:** docs/superpowers/specs/2026-12-21-step-sequencer-ux-design.md
**Architecture:** new `src/StepNoteGrid.h` (grid, keyboard column, velocity lane, mouse and keys); `src/StepSequencerView.h` becomes help line, Snap to key button, grid and scrollbar. Edits use `command::CommandEngine::batch(commands, label, strokeKey, true)` with `SetStepOn`, `SetStepPitch`, `SetStepVelocity`. No format change, no engine change.
**Reference:** `ChannelRackGrid` / `ChannelRackGraph` (stroke keys, tooltips as status hints), `PianoRollEditor` audition.

## Interface
`StepNoteGrid(ProjectController&)`; `cellBounds(step, pitch)`, `velocityBounds(step)`, `keyBounds(pitch)`, `lowestPitch()`, `setLowestPitch(int)`, `cursorStep()`, `cursorPitch()`, `setSnap(bool)`, `setPlayhead(int)`, `refresh()`, `onAudition(int pitch, float velocity)` (velocity 0 = release), `onScrolled()`.

## Gestures
Drag draws; press on a note or right-drag erases; Shift-drag up/down transposes a note; Alt-drag changes its velocity; the lane draws velocities (right-click resets to 102); keys audition; arrows, Enter, Delete, Shift+Up/Down, PageUp/Down.

## Review focus
Fast drags leave gaps; a busy project must change nothing; audition notes must always be released; Ctrl shortcuts must pass through; pitches at 0 and 127.

## Tasks
- [ ] Failing `tests/StepSequencerViewTests.cpp`, registered in CMakeLists.txt
- [ ] `src/StepNoteGrid.h` and the new view; wire `onAudition` to `engine.notes` in MainComponent
- [ ] Build all, run tests, screenshot, copy exe to build-test/
- [ ] Manual, `docs/changes/`, `docs/status-updates/PROD-01.md`, draft PR
