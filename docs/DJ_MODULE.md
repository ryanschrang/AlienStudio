# DJ module (optional add-on)

Alien Studio can load an optional DJ module, `AlienDJ.dll`, shipped by its own Setup
(`AlienStudio-DJ-Setup-<version>.exe`). Someone who only produces music never installs it and the app
shows nothing DJ-related. The plan and phases are DJ-01 to DJ-06 (workstream claims are open pull requests
titled with the ID).

## What exists (DJ-01)

| Piece | Where |
| --- | --- |
| The binary interface (plain C types, exact version match) | `src/DjModuleAbi.h` |
| Finding, loading and unloading the module | `src/DjModuleLoader.h` |
| The module itself (starts, reports its name and version, stops) | `src/dj/DjModule.cpp`, CMake target `AlienDJ` |
| Tools > DJ module... (status window, shown only when a module file exists) | `src/DjModulePanel.h`, `MainComponent.h` |
| Separate installer | `packaging/windows/AlienDJ.iss`, `tools/build_dj_installer.ps1` |
| Loader tests against real libraries | `tests/DjModuleLoaderTests.cpp` |

There is no audio, no deck and no mixer yet.

## Where the module is looked for

In order: the folder named by the `ALIEN_DJ_MODULE_DIR` environment variable (development), the folder
beside `Alien Studio.exe`, then `%APPDATA%\Alien Studio\Modules`. The first file that loads wins. A missing
file is normal and silent. A file that is there but refused (wrong version, not a DLL, wrong exports, cannot
start) keeps the menu entry so the window can say why; the reason is also written to
`%APPDATA%\Alien Studio\Logs\dj-module.log`.

## Why a plain C boundary and no JUCE in the module

A component built in a second copy of JUCE would use that copy's message manager, desktop and
look-and-feel singletons, which the running app never initialised. Instead nothing from JUCE or the
standard library crosses the boundary: the app draws the window and the module is driven through four
functions (`alien_dj_abi_version`, `alien_dj_create`, `alien_dj_destroy`, `alien_dj_info`). From DJ-02 on,
the audio device callback stays in the app and calls into the module, with a command queue in and a state
snapshot out. The module carries the engine, analysis and effects chains, not a second UI framework.

The version is an exact match (`ALIEN_DJ_ABI_VERSION`). The app and module are built from the same sources
and installed at the same version; any other number is refused with a message naming both versions. Change
a struct or a function signature in `DjModuleAbi.h` and bump the number in the same change.

## Not done in DJ-01

- Listening, audio and controller checks (nothing plays yet).
- Installing the DJ Setup on a clean Windows 11 machine, and upgrading or uninstalling it (the script is
  written and compiled by the nightly workflow, but nobody has run the result).
- Third-party notices: nothing is ported from Open DJ or ClubCraft in DJ-01. Add them to
  `THIRD_PARTY_NOTICES.md` when a later phase ports an algorithm.
