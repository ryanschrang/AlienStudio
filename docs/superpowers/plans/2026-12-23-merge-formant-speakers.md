# Plan: PARITY-42 Merge button, PARITY-39 formants, REQ-27 speaker sets

Three independent items, one branch and pull request each, no project format change in any of them.

## 1. PARITY-42: Merge button and the other copy's audio

The merge core (`src/ProjectMerge.h`) works on project text only. Missing: a way to run it, and the audio.

- `src/PortableProject.h`: one list of every file a project names (`forEachProjectFile`), used by saving and by merging.
- `src/ProjectMergeFiles.h` (new, no UI, runs on a worker):
  - `prepare(base, mine, theirs)`: each side's audio paths are rooted at its own folder and collected media gets a new
    folder name per save, so equal files look different. Files are therefore matched by exact content before merging.
    A file that is missing keeps its saved path.
  - `write(prepared, mergedText, target)`: files the open project already uses stay where they are; files only the
    other copy (or the base) has are copied beside the merged project. Never overwrites any of the three inputs.
- `src/ScriptConsole.h`: a **Merge...** button beside Compare: choose the version both started from, choose the other
  copy, choose mine or theirs per conflict, save as a new project.
- Tests: `ProjectMergeTests` (same audio under different paths is no change, their new audio is copied and opens, a
  missing file survives, the inputs are refused as targets, a failure leaves nothing behind) and the conflict rows.

## 2. PARITY-39: formants on their own

- `src/PitchNotes.h`: `Edit::formant` in semitones (-12 to 12). Grains are cut centred on the pitch pulse and read
  faster or slower while still being laid down at the note's own period, so the envelope moves and the pitch stays.
  With no formant edit the render is unchanged, sample for sample.
- `src/SessionView.h`: a third slider per note in "Edit note pitch...".
- Tests: `CommandEngineTests` (formant centre up and down, pitch kept, level kept, combined with a pitch move, limits),
  `SessionViewTests` (rows).

## 3. REQ-27: speaker-set switching

- `src/CueOutput.h`: a second speaker pair and a switch. `src/ToneEngine.cpp`: the main monitor glides between the two
  sets; if the second pair is not available the main speakers keep playing. Meters and exports are not affected.
- `src/SpeakerSets.h` (new): the pair is saved on this machine, like the monitor layout. The switch itself is not.
- `src/TrackMixerPanel.h`: an **Alt** key and a pair chooser on the master strip, shown when the device has a second pair.
- Tests: `GroupBusTests` (routing, fallback, glide, Dim/Mute, meters), `MixerRoutingTests` (controls), settings round trip.

## Order and checks

One item at a time: tests, Debug build of every suite that includes a changed header, app build, pull request, green
Debug CI, merge, then branch the next one from the new `main`. Compiles run one at a time at low load.
Listening and use in the running app stay owner checks.
