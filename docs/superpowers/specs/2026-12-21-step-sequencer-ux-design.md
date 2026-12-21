# Step sequencer UX improvements (Steps page and Channel Rack)

## Context
You want the step sequencer to be better to use, borrowing what similar software does well. You chose **both** surfaces, and these pains: pitch is clumsy, editing is slow, things are hard to see, making ideas is hard, and it is hard to learn.

## What the code does today
**Steps page** (`src/StepSequencerView.h`, 16 steps, one synth line)
- Each pad is a toggle button: no drag painting, no right-drag erase.
- Pitch is one 0–127 slider for the selected step only, so a melody cannot be seen or drawn.
- No copy, shift, fill, random or clear tools; fixed 16 steps (`StepSequence` in `src/ProjectDocument.h`).
- No view tests (only command tests in `tests/StepCommandTests.h`).

**Channel Rack** (`src/ChannelRackView.h`)
- Already good: drag paint and erase, row copy/paste, fill/rotate/reverse, 8-lane graph editor, per-row length and rate.
- No keyboard step cursor (only Ctrl shortcuts); no selecting a range of steps.
- Pitch is unlabelled ±24 bars in the graph editor.
- The view does not scroll to follow the playhead.
- Most tools are buried in a long right-click menu.
- No Euclidean or random generator (Euclidean exists only in the Piano Roll).

## What others do better
| Idea | Seen in | Status |
|---|---|---|
| Per-step pitch drawn on a small keyboard/note grid | FL Studio keyboard editor | from my own knowledge |
| Fill tool with Euclidean and randomise, on the channel | FL Studio | confirmed in its manual |
| Step rate and length in view, playback direction, live record | Logic Step Sequencer | confirmed in search |
| Hold a pad, then set velocity or choose steps; mute a step without deleting it | Ableton Push | confirmed in its manual |
| Scale fold: only in-key notes shown | Ableton Live | from my own knowledge |

Probability and trigger conditions, a common request elsewhere, already exist in the Rack.

## Approach
Keep the two surfaces, but give them the **same gestures and keys**, so learning one teaches the other. Rejected: merging Steps into the Rack (you want both); one shared grid component (their data models differ too much to be worth it).

Shared gestures:
- Drag paints; right-drag erases (as the Rack does now).
- Alt-drag up/down on a step changes velocity; Shift-drag changes pitch.
- Arrows move a step cursor, Enter toggles, Up/Down with Shift changes pitch, audition on change.
- A status-line hint always says what the pointer can do.

## Delivery: one PR each, in this order
1. **Steps page: note grid (biggest win for pitch).** Replace the pad row plus sliders with a pitch × step grid (a two-octave scrolling window with a keyboard at the left) and a velocity bar lane below. Draw melodies by dragging; scale highlight and snap from the project key (`rack::snapStepPitchToScale` in `src/RackScale.h`). Audition on edit. Each drag is one undo step, using the existing `SetStepOn`, `SetStepPitch`, `SetStepVelocity` commands.
2. **Rack: fast editing and pitch.** Keyboard step cursor, the drag gestures above, step-range select with copy/paste/nudge. In the Pitch lane add semitone/octave gridlines, note names (relative to the channel's sound) and a taller, resizable graph editor.
3. **Seeing and learning (both).** Follow-playhead scroll in the Rack (with an off switch); visible buttons for the common row tools (Fill, Shift, Random, Clear) instead of menu only; value readout while dragging; short first-run hint and empty-row prompt; clearer captions on the Steps page.
4. **Idea tools (both).** Euclidean (move the distribution maths out of `src/PianoRollEuclidean.h` and reuse it), random with density, humanise velocity, shift, "variation". All seeded and one undo step each.
5. **Steps page: 16/32/64 steps and live step entry.** Needs a new project format version; older projects open as 16 steps. Step entry from the typing keyboard or MIDI, following the Piano Roll's step recording.

Not in scope: playback direction, note-lane parameter locks, merging the two surfaces.

## How each PR is done
- Save this as `docs/superpowers/specs/2026-12-21-step-sequencer-ux-design.md`, then write the detailed task plan for PR 1.
- New branch from `main` (not the current Starter Pack branch); open a draft PR titled with its workstream ID, per `AGENTS.md`; load `cross-agent-coordination` first and check no other PR holds these files.
- Check existing UI patterns before writing UI (`src/StudioWidgets.h` colours, cards, tooltips).
- Test first. Edits go through `command::CommandEngine` so undo and saving keep working. No allocation on the audio thread.
- Update `docs/manual/05-channel-rack.md`, `docs/manual/04-interface.md`, screenshots and `docs/FEATURE_CHECKLIST.md`.

## Verification
- New `tests/StepSequencerViewTests.cpp` (register in `CMakeLists.txt`): drag paint, note-grid drawing, keys, one undo step per gesture, scale snap, busy-project refusal.
- Extend `tests/ChannelRackViewTests.cpp` and the rack command tests for the cursor, range editing, follow scroll and generators.
- For PR 5: project round-trip of new and old files, playback tests for 32/64 steps.
- Build all targets, one at a time at low load; run tests; copy the Release exe to `build-test/<feature>` for you to try.
- Left to you: listening, and judging how the gestures feel with a real mouse.
