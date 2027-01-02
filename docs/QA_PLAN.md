# QA test plan (started 2027-01-01)

Goal: find bugs that Windows CI would not. Findings are in [QA_FINDINGS.md](QA_FINDINGS.md).
Bugs already listed in the 2027-01-01 audit plan are not repeated.

Left out on purpose: audio, listening and audio-hardware tests (the owner does these).

## What CI covers, and the gaps this plan aims at

| CI does | CI does not |
|---|---|
| Debug build and tests on pull requests, 32 tracks | 512 tracks on a pull request (Release jobs run after merge, or with the `release` label) |
| Release test groups after merge | Running the app as a person does: windows, dialogs, crash recovery, resizing |
| 50 runs of the fault guard test | Damaged or truncated input files, memory checking, combinations of open pull requests |

## Method

1. **Automated suite** locally: every CTest test, Release with 512 tracks, then Debug. One queue turn per build and per run
   (`tools/agent_build.sh`). Tests run with `USERPROFILE` and `APPDATA` pointed at a scratch folder.
2. **Running app**: a copy of the test build in a scratch folder, with its own `USERPROFILE`, so settings, plug-in list,
   autosave and recent files are separate from the owner's. The installed copy is never opened. Documents is redirected to
   OneDrive by Windows and does not follow `USERPROFILE`, so every test file is saved to an explicit scratch path.
3. **Damaged input**: `tests/QaDamagedInputTests.cpp` truncates and corrupts the repository's own projects, MIDI, FLP and WAV
   files. A loader may refuse a file. It must not crash, hang, or accept a project that it cannot reopen after saving it.
4. **Memory checking**: a separate MSVC AddressSanitizer build (`build-asan`).
5. **Open pull requests**: trial merges with `main` and with each other, and a reading of the riskiest diffs.

## Coverage, highest risk first

Status: **done**, **partly**, **running**, **not started**. "Done" means done as the notes say, not that no bug can remain.

| Risk | Area | How | Status | Notes |
|---|---|---|---|---|
| 1 | Project save, reopen, autosave, crash recovery | App, tests, damaged input | partly | App: save, crash recovery, save on close |
| 2 | Damaged project files | Damaged input, memory check | partly | Done for projects; QA-2, fixed |
| 3 | Damaged MIDI, audio, preset, foreign project files | Damaged input, memory check | partly | MIDI, FLP and WAV done; presets, audio other than WAV not done |
| 4 | Release suite, 512 tracks | CTest | running | First 15 tests pass |
| 5 | Debug suite | CTest | not started | |
| 6 | Memory errors and leaks | AddressSanitizer, long-use run | partly | Nine tests memory-checked; only QA-2 found |
| 7 | Undo and redo | App, tests | partly | Piano Roll example load |
| 8 | Views and window sizes | App | partly | Piano Roll, Session, Song, Mixer, Rack at default and minimum size (QA-1) |
| 9 | Menus and dialogs | App | partly | File menu; Save, Save-changes and Export audio dialogs |
| 10 | Export (audio, MIDI, DAWproject, stems) | App, tests | partly | Whole-Song WAV export and a bad bar range |
| 11 | File import (audio, MIDI, foreign projects) | App, tests | not started | |
| 12 | Plug-in scanning and loading | App, tests | partly | First-run scan of the installed plug-ins |
| 13 | Song recording, AI commands, plug-in loading, Plug Studio rack slot, warp modes, in combination | Tests, app, code reading | not started | |
| 14 | Open pull requests before merge | Trial merges, code reading | partly | Trial merges of all; 1309, 1310, 1313 read; no bug found |
| 15 | Long and repeated use | App loop, memory and handle counts | partly | About 60 view switches: memory and handles level off |
| 16 | Multiple monitors (detached views, saved window positions) | App | partly | Window layout restored after relaunch; detached views not tried |
