---
name: Alien Studio
description: Build, test, and change the Alien Studio C++20/JUCE DAW safely. Use for any task in this repository - audio engine, commands, project format, plugins, UI or docs.
---

# Alien Studio

Open-source Windows 11 DAW. C++20, JUCE 9.0.7 (FetchContent), CMake 3.24+,
GPL-3.0. The differentiator is one shared project and audio engine across Create,
Perform and Arrange.

## Build and test (Windows)

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure --no-tests=error
```

Release:

```powershell
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

- The first configure downloads JUCE and needs internet.
- CI runs Debug with `-DALIEN_HEAVY_TEST_LANES=2`, plus Release groups with
  `-DALIEN_WINDOWS_RELEASE_CI_GROUPS=ON`; see `.github/workflows/windows-ci.yml`.
- Useful options: `ALIEN_SESSION_TRACKS` (16), `ALIEN_SESSION_SCENES` (32),
  `ALIEN_BUILD_TEST_PLUGIN` (ON), `ALIEN_ENABLE_ONNX_STEM_SEPARATION` (OFF).
- A green build or test run is not hands-on audio acceptance. Say what is
  verified and what is not.

## Non-negotiable audio rules

- Audio callbacks: no heap allocation, locks, logging, blocking I/O, or
  device/plugin/file loading.
- Cross threads with bounded lock-free structures: `MidiInputPipe`
  (`src/MidiInputEngine.h`), `RetiringMailbox`, and the atomics in
  `TrackControls` (`src/TrackMixer.h`).
- The message thread owns device enumeration/open/close, plugin loading and file
  I/O.
- Deterministic scheduling and explicit note-off. No stuck notes after stop,
  seek, loop wrap or a device change.
- Add focused tests for timing, MIDI parsing, voice allocation and DSP.

## Architecture map

- `src/ToneEngine.h` - the `AudioIODeviceCallback`. Note funnels:
  `sendPattern` (`:2220`), `routeToTrack` (`:2016`), `sendMidi` (`:2067`),
  `sendMidiControl` (`:2107`). Play position: `timelinePosition` (`:164`).
- `src/ProjectDocument.h` - in-memory document. `SessionProjectData`
  (`src/SessionProject.h`) is the save model; `toProjectData`/`fromProjectData`
  convert between them.
- `src/CommandEngine.h` - named, undoable commands. Variant at `:357`,
  names/labels at `:371-372`. Implementation: `describe` in
  `src/CommandDescribe.cpp`, `applyTo` in `src/CommandApply.cpp`, `refusal` in
  `src/CommandRefusal.cpp`, `run` in `src/CommandEngine.cpp`.
- `src/PluginHost.h` / `src/PluginRuntime.h` - VST3 hosting, stereo-only bus
  layouts, plugin parameter automation.
- `src/WavExport.h` - export path (48 kHz stereo today).
- `src/Automation.h` / `src/AutomationCommands.h` - track, plugin and macro
  lanes, curves, point edits.
- `src/MidiControllerMappings.h` / `src/MidiControllerProfile.h` - controller
  learn and device profiles.

## Adding a command

Every command needs all nine, or it will parse and do nothing:

1. Argument struct in `src/CommandEngine.h`.
2. Append to the `Command` variant (`:357`). Never reorder or remove.
3. Append to `detail::names` and `detail::labels` and bump both sizes
   (currently 196).
4. `describe` branch in `src/CommandDescribe.cpp`.
5. `applyTo` branch in `src/CommandApply.cpp`.
6. `refusal` branch in `src/CommandRefusal.cpp`.
7. Controller adapter in `run` in `src/CommandEngine.cpp`.
8. `CommandScript.cpp` argument row in `allowed` (currently 196, `:452`) and a
   parse case in the index switch (`:757`).
9. Tests: name stability, arguments round trip, refusal, `preview() ==
   execute()`, and one undo step.

## Project format

- `sessionProjectFormatVersion` is in `src/SessionProject.h` (60 at the time of
  writing).
- Bump it once per merged feature. Serialize only non-default values, parse new
  fields only when `formatVersion >= N`, and treat an absent field as its
  default.
- Extend `SessionProjectData::valid()` for new fields.
- Add a previous-format load test and a new-format round-trip test.
- Older builds reject newer files by design; never reuse a version number.

## Docs and process

- Do not edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md` in a feature PR.
  Add one note in `docs/changes/` (format in `docs/changes/README.md`) and fold
  it with `tools/fold_change_notes.py` in a separate docs-only PR.
- Work on a feature branch; never push to `main`.
- Never commit credentials, tokens or build artifacts.
- Planning context: `docs/COMPETITIVE_AUDIT.md` and
  `docs/P0_IMPLEMENTATION_SPEC.md`.
- Keep branding, artwork and code original; check dependency licenses for a
  GPL-3.0 project.

## Verification habit

Report separately: it compiles, tests pass, and it was heard or seen running.
Never claim runtime behaviour from a successful compilation.
