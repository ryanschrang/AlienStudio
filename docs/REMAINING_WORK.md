# What is left to do

This is the one list of unfinished work in Alien Studio. Start here.

Checked against the code of `main` on 2026-12-30, with the pull requests merged up to 1269 taken into account, by reading it. Nothing was built, run or listened to for this list.

## How to keep it right

- When a pull request finishes something listed here, **delete that line** in the same pull request.
- When new work is agreed or a gap is found, **add one line** under the right heading.
- Keep one item to one line, so that parallel pull requests rarely conflict.
- "Built" means the code is in and connected. It does not mean anyone has tried it.

What the other documents are for:

| Document | Use it for |
|---|---|
| This file | What is not finished |
| [ROADMAP_STATUS.md](ROADMAP_STATUS.md) | Item-by-item state of the tracked IDs (generated; do not edit) |
| [ROADMAP.md](ROADMAP.md), [FEATURE_CHECKLIST.md](FEATURE_CHECKLIST.md) | History and detail of each item |
| [OWNER_TESTING.md](OWNER_TESTING.md), [WINDOWS_AUDIO_CHECKLIST.md](WINDOWS_AUDIO_CHECKLIST.md) | What to try by hand |
| Plan and design documents | How something was designed. Their status lines are not maintained. |

## Not built

- **Simple / Pro switch** that hides advanced controls (`REQ-39`).
- **General AI assistant**: the assistant suggests chords only. Melody and bass lines, synth sound suggestions and arrangement help are not in it (`AI-01`, [AI_ASSISTANT_PLAN.md](AI_ASSISTANT_PLAN.md)).
- **Live co-editing and cloud collaboration** (`REQ-32`). Comparing and merging two copies of a project is built.
- **Four new instruments**: Starglass, Sirens, Orrery, Deep Field ([NEW_DEVICES_PLAN.md](NEW_DEVICES_PLAN.md)). Whistler is built. The new devices also have no skins of their own.
- **Saving your own preset for one effect**, and a script command that loads a factory preset ([FACTORY_PRESETS_PLAN.md](FACTORY_PRESETS_PLAN.md)).
- **Score / notation view.** MusicXML export of a clip exists.
- **DDP export** for disc mastering.
- **Modular patcher.** Parallel effect chains are built.
- **Visual device SDK** (`EXT-01`). The Script Console and JavaScript scripts are built.
- **Plug Studio device as one rack slot** (`REQ-21`; needs a project format change).
- **AI clean-up filter** for samples (`REQ-20`). Needs a model with a suitable licence or a paid service. Offline and live denoise are built.

## Partly built

- **Splice**: offline demo catalogue only. "Connect Splice" is permanently disabled, and two made-up results appear in the list. No sign-in, search or download (`BROWSE-01`).
- **Recording notes on the Song timeline** works only on a track with a plug-in instrument, one track at a time. Other armed tracks record audio (`src/ProjectController.cpp`, `startSongTake`).
- **Stem separation** is compiled out of default and released builds (`ALIEN_ENABLE_ONNX_STEM_SEPARATION` is off). "Add stems from a folder" works.
- **MIDI 2.0**: no device can be used in a released build. Pull request 1258 (draft, open) adds it. MIDI-CI and per-note controllers are not in it (`MIDI-10`).
- **More tracks, playing**: a project can hold 512 tracks, but the engine runs on one core, so on the development PC only about 64 to 100 playing MIDI tracks fit in real time. Left: multi-core processing, less CPU for idle tracks and less memory per used track ([TRACK_CAPACITY_DESIGN.md](TRACK_CAPACITY_DESIGN.md), `LIVE-04`).
- **Separate-process plug-ins**: experimental, off at every start, no MIDI output or extra outputs from a sandboxed instrument.
- **Effects are mono or stereo only.** Multi-output instruments are supported.
- **Chords**: the saved Chord MIDI device has no diatonic mode or custom shapes; progressions cannot be saved straight from the chord track; no custom chord banks; the Song timeline takes no MIDI file drops.
- **Live warp**: no algorithms beyond Re-Pitch and the four Stretch modes (`WARP-04`).
- **Control surfaces**: Ableton Push 1 and 3 are not supported; Push 2 is.
- **Surround**: discrete channel layouts and monitoring are built; Dolby Atmos is deferred.
- **Video** (`PARITY-43`): built, never run on Windows. Pull request 1253 (draft, open) adds Windows tests.
- **Long recordings**: recorded or tempo-rendered audio over 128 MiB is saved but not loaded into Session. Imported files that size do play.
- **DJ module**: the main output has no limiter (it clips at full scale); no layouts for DJ controllers.
- **REX**: compressed `.rx2` and `.rcy` files are refused.
- **Installer**: no in-app update check and no code signing.
- **DAWproject** (`REQ-30`): import and export are built; no file from another DAW has been tried.

## Known problems

- Some plug-ins have been reported not to load (`PLUG-01`). Two causes are fixed (pull request 1254); plug-ins that crash or time out may still fail.
- A frozen track with Alien Saturator sounds slightly different from the live one.
- A warped clip starting at the play position fades in late.

## Waiting for a person to try it

Most finished work has never been tried by hand.

- [WINDOWS_AUDIO_CHECKLIST.md](WINDOWS_AUDIO_CHECKLIST.md): no physical-device results are recorded.
- [OWNER_TESTING.md](OWNER_TESTING.md): the owner's short list.
- [PLUGIN_COMPATIBILITY.md](PLUGIN_COMPATIBILITY.md): the in-app plug-in checks have no results.
- Switching to Windows Audio used to hang for over a minute. The fix (pull request 1266) has not been run from the app's audio settings.
- Hardware not tried: audio interface under 256 frames, control surfaces, pad controllers, MIDI 2.0 devices, a second computer.

## Deliberately not planned

- AAF and OMF interchange (see [ROADMAP.md](ROADMAP.md), `REQ-30`).
- VST2 plug-ins.

## Documents still known to be wrong

- **User manual**: chapter 8 describes the Session grid sideways (in the app tracks are rows and scenes are columns); the settings called "Appearance" are named "Theme, shortcuts and scaling" on screen; the live arpeggiator and talkback are not described.
- **README.md**: old notes give a 128-note limit (it is 4,096), 4 returns (8) and 16 rack channels (64), and call separate-process plug-ins not part of the release.
