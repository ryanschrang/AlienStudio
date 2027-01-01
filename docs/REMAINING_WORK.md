# What is left to do

This is the one list of unfinished work in Alien Studio. Start here.

Checked against the code of `main` on 2026-12-30, with the pull requests merged up to 1294 taken into account, by reading it. Nothing was built, run or listened to for this list.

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

- **General AI assistant** (`AI-01` partly done, [AI_ASSISTANT_PLAN.md](AI_ASSISTANT_PLAN.md)): chords, and offline melody, bass line, synth sound and song layout help, are built. Not built: commands and questions in plain language for the rest of the app, mixing help, auditioning a suggestion before applying it, and an online model beyond the chord request.
- **Live co-editing and cloud collaboration** (`REQ-32`). Comparing and merging two copies of a project is built.
- **Four new instruments**: Starglass, Sirens, Orrery, Deep Field ([NEW_DEVICES_PLAN.md](NEW_DEVICES_PLAN.md)). Whistler is built, with its skin (Listening Post). The five new effects have no skins of their own.
- **Score / notation view.** MusicXML export of a clip exists.
- **DDP export** for disc mastering.
- **Modular patcher.** Parallel effect chains are built.
- **Visual device SDK** (`EXT-01`). The Script Console and JavaScript scripts are built.
- **Plug Studio device as one rack slot** (`REQ-21`; needs a project format change).
- **AI clean-up filter** for samples (`REQ-20`). Needs a model with a suitable licence or a paid service. Offline and live denoise are built.

## Partly built

- **Splice**: offline demo catalogue only. "Connect Splice" is permanently disabled, and two made-up results appear in the list. No sign-in, search or download (`BROWSE-01`).
- **Recording notes on the Song timeline**: there is no per-track Notes/Audio switch (adding one needs a project format change). An armed track's setup decides (`src/ProjectController.cpp`, `recordsSongNotes`), so an empty synth track with a working audio input records audio. Song takes also hold no controllers or pitch bend, and punch does not limit them.
- **Stem separation** is compiled out of default and released builds (`ALIEN_ENABLE_ONNX_STEM_SEPARATION` is off). "Add stems from a folder" works.
- **MIDI 2.0**: no device can be used in a released build. Pull request 1258 (draft, open) adds it. MIDI-CI and per-note controllers are not in it (`MIDI-10`).
- **More tracks, playing**: a project can hold 512 tracks, but the engine runs on one core, so on the development PC only about 64 to 100 playing MIDI tracks fit in real time. Left: multi-core processing, less CPU for idle tracks and less memory per used track ([TRACK_CAPACITY_DESIGN.md](TRACK_CAPACITY_DESIGN.md), `LIVE-04`).
- **Separate-process plug-ins**: experimental, off at every start, no MIDI output or extra outputs from a sandboxed instrument.
- **Effects are mono or stereo only.** Multi-output instruments are supported.
- **Live warp**: no algorithms beyond Re-Pitch and the four Stretch modes (`WARP-04`).
- **Control surfaces**: Ableton Push 1 and 3 are not supported; Push 2 is.
- **Surround**: discrete channel layouts and monitoring are built; Dolby Atmos is deferred.
- **DJ module**: no layouts for DJ controllers.
- **REX**: compressed `.rx2` and `.rcy` files are refused.
- **Installer**: no in-app update check and no code signing.

## Known problems

- Plug-ins that still do not load (`PLUG-01`): sets that work only inside their maker's program (the Cubase and WaveLab plug-in sets, LoopMash FX, VST Connect, VST AmbiConverter); plug-ins that need a library from that program (VST Renderer, DrumReplacer); 32-bit plug-ins; and plug-ins that hang on loading or on damaged saved state (WaveLab, Vital), which need to run out of process.
- **Automation of an instrument layer's own FX** does not wait for latent FX ahead of it in the layer, so it runs early by that latency.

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
