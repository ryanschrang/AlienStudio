# Splitting the three largest source files (SPLIT-01)

Both audits of 2027-01-01 recommend this. The rule is: move code, change nothing. One file per pull request,
affected tests pass in Debug, and a file is only split when no open pull request or planned fix is changing it.

## Order and what each one waits for (checked 2027-01-01)

| Order | File | Lines | Waits for |
|---|---|---|---|
| 1 | `src/CommandEngine.cpp` | 2,407 | Done (pull request 1316) |
| 2 | `src/MainComponent.h` | 5,083 | Pull requests 1304, 1309, 1311, then fix 3 (Record to Song) if it changes this file |
| 3 | `src/ToneEngine.cpp` | 3,142 | Pull request 1304, audit fixes 1, 2, 3 and 8, and the fingerprint tests in pull request 1314 |

`ToneEngine.cpp` should be split before the multi-core work (phase 2 of that plan) starts, not during it.

## 1. `CommandEngine.cpp`

Split by what is done to a command. Each function moves whole; none is taken apart.

| New file | Holds |
|---|---|
| `CommandEngine.cpp` (stays) | `CommandEngine` members: `preview`, `execute`, `batch`, `run` |
| `CommandDescribe.cpp` | `describe` and `label` |
| `CommandRefusal.cpp` | `refusal` and the range and controller checks only it uses |
| `CommandApply.cpp` | `applyTo` |
| `CommandEdits.cpp` | The `...Edit` extractors that read one kind of edit out of a `Command` |
| `CommandWorkflows.cpp` | Record a performance to Song, quick sampler and multisample, prepared audio import |

A helper used by two of these moves to a small internal header. The new files join `ALIEN_COMMAND_SOURCES` in
`CMakeLists.txt`, which every target that compiles the engine already uses.

The audits suggest files per subject (drums, tracks, clips). That means taking apart `describe`, `refusal`,
`applyTo` and `run`, whose order of checks matters, so it is not a pure move. It can follow as its own change.

## 2. `MainComponent.h`

The class stays one class. The header keeps the declaration and members; member function bodies move to `.cpp`
files by responsibility:

| New file | Holds |
|---|---|
| `MainComponentWindow.cpp` | Layout, workspaces, views, appearance |
| `MainComponentProject.cpp` | New, open, save, recover, templates, foreign import and export |
| `MainComponentCommands.cpp` | Command palette, key presses, toolbar and top bar wiring |
| `MainComponentWiring.cpp` | Controller, editor and timeline wiring |
| `MainComponentExport.cpp` | WAV, MIDI, stem and video export |
| `MainComponentPlugins.cpp` | Plug-in racks, layers, presets, effects dock |
| `MainComponentRecording.cpp` | Recording, takes, tempo warp, freeze, stem separation |

Controller surfaces (MCU, OSC, Launchpad) move with the wiring file unless it grows too big.

## 3. `ToneEngine.cpp`

Same approach: `ToneEngine.h` is unchanged, so engine memory is unchanged.

| New file | Holds |
|---|---|
| `ToneEngine.cpp` (stays) | Construction, prepare, device callbacks, reset |
| `ToneEngineRender.cpp` | `renderBlock`, buses, rack rendering, channel automation |
| `ToneEngineTransport.cpp` | Timeline position, seeking, tempo changes, external sync and Link |
| `ToneEngineClips.cpp` | Clip start, stop, crossfade tails and session loops |
| `ToneEngineRecording.cpp` | Recording, Song takes, input capture |
| `ToneEngineMidi.cpp` | Note routing, monitoring, MIDI out, clip controllers and expression |

`renderBlock` is about 1,190 lines and moves whole. Breaking it up is the multi-core work's job.

## Checks for each pull request

1. Moved code compared with the original: every line of the old file is in exactly one new file.
2. Debug build and tests through `tools/agent_build.sh`, only the targets the file reaches.
3. For `ToneEngine.cpp`: the fingerprint tests give identical output. `MemoryPeakTests` runs if members change.
