# QA findings (started 2027-01-01)

Plan and coverage: [QA_PLAN.md](QA_PLAN.md). Bugs already listed in the 2027-01-01 audit plan are not repeated.
Severity: **High** loses work or crashes; **Medium** a feature gives a wrong result; **Low** cosmetic or awkward.

## Bugs

### QA-2 (High): A project with a wrong `synthPreset` value crashes Alien Studio's project loader

- **Status: fixed** by pull request 1319, merged as `12e27c87` on 2027-01-02. Checked on 2027-01-02: the damaged-input
  test passes with out-of-range values included, also at 1500 copies per file with the two saved crash files added.
  The review of that pull request found a second loader crash (a meter change with denominator 0, fixed there too),
  which the damaged-input test here had not found. The description below is from before the fix.
- **Found by:** the damaged-input test (reproduced in the loader; not tried through the app window).
- **Steps:** in `examples/live/LivePerformance.alienstudio` change `"synthPreset": 0` to `65536` or `5000000` and
  load it with `parseSessionProject`.
- **What happens:** access violation (the test process ends with a segmentation fault). The memory-checked build reports
  a read of 920 bytes outside the preset table, also for `-1`, which the ordinary build happens to refuse.
- **Expected:** the project is refused with a message.
- **File:** `src/SessionProject.cpp`, `parseSessionProject`: `presets[parsed.synthPreset]` is read at about line 2070
  before anything checks the number. `validate` checks the range later, which is too late.
- **Why High:** opening a damaged or hand-edited file takes the app down, and any unsaved work in the open project with
  it (autosave may recover it). Whether autosave recovery of such a file crashes again at every start was not tried.

### QA-1 (Low): Mute and Solo look the same in the Mixer at the smallest window size

- **Found by:** running the app (reproduced).
- **Steps:** open the Mixer, then shrink the main window as far as it goes.
- **What happens:** both track buttons read "...". Only their place tells them apart until one is on and takes its colour.
  "Monitor", "Mute" and "TB dim" in the top strip are cut to "Mo...", "Mu..." and "TB di...", and a return's dB value to
  "0.0 ...".
- **Expected:** "M" and "S" stay readable at every size the window allows.
- **File:** `src/TrackMixerPanel.h`, `layoutRows`: Mute and Solo share what is left of the button row after the polarity
  (26 px) and Cue (30 px) buttons, which leaves too little for one letter.

## Seen, not counted as bugs

- After Undo then Redo back to the saved state, the title still says the project is unsaved. This looks like a choice (the
  app counts revisions).
- Export audio with a bar range outside the Song closes the dialog after the message, so the range is typed again.
- One test copy of the app was gone after about 40 idle minutes. Windows logged no crash and it did not happen again, so
  there is nothing to act on.
- `PluginScanTests` fails 3 checks in the memory-checked build only. The memory checker turns a deliberate crash into
  exit code 1, and the helper program starts slowly enough under it to miss the 2 second limit the test gives it.

## Checked and passed

Run in the app, on a Release test build of commit `3e19997e` (not the newest `main`), with its own settings folder:

| Check | Result |
|---|---|
| First-run scan of 32 installed plug-ins | All scanned |
| Save, save again, Save-changes prompt (Save and Don't Save), exit | Passed |
| Autosave, process killed, relaunch, Recover | Notes and Channel Rack steps came back |
| Undo and Redo of loading example notes | Passed |
| Piano Roll, Session, Song, Mixer, Rack at default and smallest size | All usable; see QA-1 |
| Window layout after relaunch | Restored |
| About 60 view switches | Memory, handles and threads levelled off after the first pass |
| Place a pattern in the Song, export the whole Song to 48 kHz 24-bit WAV | File length matched the Song |
| Export range outside the Song | Refused with a clear message |

Checked without running:

| Check | Result |
|---|---|
| Trial merge of each open pull request (1258, 1309 to 1316) into `main` at `e439fa43` | All merge cleanly |
| Trial merges of 1309 to 1314 with each other | Only 1310 with 1311 conflicts, in `docs/OWNER_TESTING.md` |
| Project format numbers across the open pull requests | Only 1310 raises it (171); no two claim the same number |
| 1309 (DDP export), 1310 (device wiring), 1313 (CLAP host), read through | No bug found by reading. Nothing was run. |
| 1316 (file split) | Holds documents only so far |
| JSON and XML nesting in damaged files | JUCE stops at 256 levels |

Run as tests, as of 2027-01-02:

| Check | Result |
|---|---|
| `QaDamagedInputTests` through CTest, Release (100 damaged copies per file) | Passed, before and after the QA-2 fix |
| The same, 1500 copies per file, Release | No further bug |
| The same, 250 copies per file, memory-checked build | No further bug |
| `SessionProjectTests`, `ClapHostTests`, `RackIntegrationTests`, memory-checked build | Passed |
| `ToneEngineTests`, `SongRecordingTests`, `ProjectControllerTests`, `CommandEngineTests`, memory-checked build | Passed, no memory error. Run as programs: the memory checker is too slow for their CTest time limits. |
| `SessionProjectTests`, `ProjectControllerTests`, `ProjectChangesTests`, `CommandEngineTests`, Release | Passed |

## Not tested, or not finished

- The rest of the Release suite was still running (15 tests passed, none failed, on `main` before the QA-2 fix was merged in). The Debug suite is not started.
- Only the nine tests named above ran memory-checked. Leaks were not checked: MSVC's memory checker does not report them.
- Opening a project through the app: the test tool cannot type into Alien Studio's own Open dialog.
- The app built from the newest `main`.
- Export of MIDI, stems, DAWproject and DDP; file import; most menus; detached views and multiple monitors.
- The stem separation pull request (1311) was not reviewed: it is a draft that is still changing. 1258, 1314 and 1315 were
  only trial-merged.
- Audio, listening and audio hardware: the owner's, left out on purpose.
