# Competitive capability audit - 2026-12-06

Status: analysis only. No source or build files were changed for this audit.

**Status as of 2026-12-29:** this is a historical baseline. Only the Status column, the recommendation
marks and the notes that say 2026-12-29 are current; the summary, strengths table, counts, line
numbers, implementation sketch and appendix describe the code of 2026-12-06. For what is open now,
read [REMAINING_WORK.md](REMAINING_WORK.md).

**Status as of 2026-12-20:** the text below is the 2026-12-06 baseline. Each gap row now has a Status column and each recommendation a mark: ✅ done, 🟡 partly done, ⬜ open. Marks cite the PARITY ID or PR and were checked against `main`; hardware and listening checks are still owner-only.

This document records what Alien Studio's source actually implements, where that
falls short of the current DAW market, and a prioritised order for closing the
gaps. It is deliberately written from code and automated-test evidence rather
than from the roadmap, because several roadmap and checklist entries are stale
relative to the implementation (see "Documentation drift" below).

## Method

- Read `CMakeLists.txt`, the docs directory, and every file under `src/*.h` and
  `src/*.cpp`.
- Checked each claim in this document against a specific symbol or line. File
  and line references are listed inline and collected in the appendix.
- Absence claims (for example "no MIDI output") were checked by searching all of
  `src/*.h` and `src/*.cpp` for the relevant JUCE class, API or term, not by
  inferring from missing UI.
- This is a source audit. It does not establish runtime quality, plugin
  compatibility, hardware behaviour, listening results or performance on real
  projects. Those remain separate acceptance tracks, consistent with the
  project's existing hardware and listening gates.

## Executive summary

Alien Studio already has a unusually broad feature set for its size: a
50-preset synth, 18 stock effects, a 23-tool piano roll, MPE, Scala tuning,
pitch correction, audio-to-MIDI, audio chord detection, stem-separation
foundations, buses/returns/sidechain/macros, comping, warp markers, a chord
track, sections, follow actions, a command engine, detachable layouts and a
large automated test suite.

The gaps that most limit competitive adoption are not DSP quality. They are
integration and workflow gaps:

1. No MIDI output and no external-instrument tracks.
2. No synchronisation (Ableton Link, MIDI clock, MTC/SMPTE, OSC).
3. Almost no control-surface support (one MPK mini profile, five scene actions).
4. VST3-only plugin hosting.
5. Fixed 48 kHz stereo WAV export and WAV/MP3-only import.
6. Automation is point-edited only: no write/latch/touch recording, and only
   linear/hold curves.

Those six are the "a professional cannot switch" list. Closing them, in that
order, buys more competitive ground than any additional DSP feature.

## Verified strengths

These are implemented in code, not just described in the docs.

| Capability | Evidence |
| --- | --- |
| 50 synth presets | `src/SynthEngine.h:208` |
| 18 stock effects, hosted in the same racks as VST3 | `src/StockEffects.h:21` |
| 23 piano-roll processing tools | `src/PianoRollEditor.h` |
| MPE expression (pressure, bend, slide) in the note lane | `src/PianoRollEditor.h:40` |
| Scala tuning | `src/Tuning.h`, used by `src/SynthEngine.h` |
| Arpeggiator, note repeat, MIDI capture | `src/MidiCapture.h` and engine headers |
| Pitch correction as a stock effect | `src/StockEffects.h:39` (`pitchcorrect`) |
| MIDI file import (beat-timed files; SMPTE-timed files rejected with a message) | `src/MidiClipImport.h:9`, `:75` |
| Audio chord detection and audio-to-MIDI | audio tooling headers under `src/` |
| Stem separation foundations (optional ONNX adapter) | `CMakeLists.txt:16-24` |
| Buses, returns, sidechain keying, macros | routing headers and `src/CommandEngine.h` |
| Comping/take lanes, warp markers, freeze/stems | `src/StemCapture.h`, `src/ArrangementWarp.h` |
| Tempo and meter maps, chord track, sections, follow actions | `src/Timeline.h`, `src/SessionProject.h` |
| Command engine (196 command labels) | `src/CommandEngine.h:372` |
| Detachable window layouts | `docs/WINDOW_LAYOUTS.md`, workspace headers |

Differentiators worth protecting in any roadmap: the shared clip model across
Create, Perform and Arrange; the command engine; the musical-intelligence
features; the real-time-safe engine; the sampler/synth; and the
open-source positioning. Most competitors have none of the first three.

## Gap analysis

### Tier A - adoption blockers for professional users

| # | Gap | Code evidence | Market comparison | Status |
| --- | --- | --- | --- | --- |
| A1 | No MIDI output or external-instrument tracks. MIDI is input-only. | `src/MidiInputPanel.h:36` enumerates input devices only; no `juce::MidiOutput` anywhere in `src/` | Every mainstream DAW routes MIDI to hardware and virtual ports | ✅ done: MIDI out and external instruments (PARITY-27, #713, #715) |
| A2 | No synchronisation: no Ableton Link, MIDI clock, MTC/SMPTE or OSC | no `Link`, `MidiClock`, `MTC` or `OSC` symbols in `src/` | Link and MIDI clock are standard; OSC is common in professional DAWs | ✅ done: Link, MIDI clock, MTC and OSC clock (PARITY-19, #892) |
| A3 | Control surfaces limited to one keyboard profile and five scene actions | `src/MidiControllerMappings.h:16-18` (`sceneCount = 4`, plus stop-all); `src/MidiControllerProfile.h:26-28` (MPK mini) | MCU/HUI, Mackie, generic MIDI learn for plugin parameters are expected | 🟡 partial: MCU, HUI, FLkey, Launchpad X, Push 2 and learn done (PARITY-21); Push 1 and 3 not supported |
| A4 | VST3-only hosting; no CLAP, AU or ARA | `CMakeLists.txt:33`, `:75` define only `JUCE_PLUGINHOST_VST3` | CLAP is now widely supported; ARA is expected for Melodyne-style work | ✅ done in code: AU on Apple (#797), CLAP effects (#956) and instruments, ARA 2 hosting (PARITY-38); commercial CLAP and ARA plug-ins not tried |
| A5 | Export is fixed at 48 kHz stereo, 24-bit or 32-bit float WAV | `src/WavExport.h:62-68` (writer), `:97` (`exportRate = 48000.0`) | Users expect 44.1/48/88.2/96 kHz, 16/24/32-bit, and format choice | ✅ done: rate, depth, dither, formats, lossy (PARITY-36, #764, #767, #949) |
| A6 | Import is WAV and MP3 only | `src/AudioClipImport.h:36` | FLAC, AIFF, OGG, CAF and others are routine | ✅ done: FLAC, AIFF, OGG, M4A, REX1 (PARITY-03; compressed REX2 refused) |
| A7 | Automation is point-edit and read only; two curve shapes | `src/Automation.h:17` (`Curve { linear, hold }`); command set has only "Set automation read" and add/move/remove point | Write, latch and touch modes and curved/bezier automation are standard | ✅ done: write, latch, touch and exponential/bezier curves (`src/Automation.h`) |

### Tier B - workflow parity gaps

| # | Gap | Code evidence | Status |
| --- | --- | --- | --- |
| B1 | No arbitrary MIDI CC lanes; the note lane offers velocity and MPE only | `src/PianoRollEditor.h:40` | ✅ done: CC and pitch-bend lanes (PARITY-06, #736, #950) |
| B2 | No per-track MIDI FX chain; MIDI learn is limited to scene actions | `src/MidiControllerMappings.h:16-18` | ✅ done: MIDI FX rack and learn (PARITY-09, PARITY-21) |
| B3 | No humanise and no groove pool (the existing "groove" feature is drum-pattern import) | `src/ChannelRackView.h:1867` is `Import drum groove...`, not a groove pool | ✅ done: groove pool and humanise (PARITY-29) |
| B4 | No track folders, VCA faders, track versions or playlists | no `VCA`, `playlist` or track-group symbols in `src/` | ✅ done: folders, playlists/versions, VCA (PARITY-11, PARITY-32, #878) |
| B5 | No cue mixes, talkback or hardware inserts | no matching symbols in `src/` | ✅ done: cue bus, talkback, hardware inserts (PARITY-13, PARITY-27) |
| B6 | Plugin I/O is stereo-only; extra buses are switched off | `src/PluginHost.h:41-48` (`supportedChannels`, "Extra buses ... are switched off") | 🟡 partial: multi-output instruments (PARITY-20, #758); effects stay mono/stereo (`src/PluginHost.h:78`) |
| B7 | No plugin sandbox; faults are contained in-process | `src/FaultGuard.h:13-16` ("containment of the common faults, not isolation") | 🟡 partial: opt-in VST3 sandbox for effects and instruments with editor windows, off by default (PARITY-38) |
| B8 | Hard caps of 16 tracks and 32 scenes | `CMakeLists.txt:8-9` ("only 16 is supported", "only 32 is supported") | ✅ done: 32 tracks and 128 scenes default, up to 64/256 at build time (PARITY-14, #752, format 162) |
| B9 | No MIDI file export, batch export or render-in-place | MIDI import exists (`src/MidiClipImport.h`); no MIDI writer in `src/` | ✅ done: MIDI export, render-in-place, batch (PARITY-22, PARITY-07, PARITY-36) |
| B10 | Audio device is opened as 0 in / 2 out | `src/MainComponent.h:272` (`initialiseWithDefaultDevices(0, 2)`) | ✅ done: audio input no longer fixed at 0 (PARITY-02, #724) |

### Tier C - pro-studio and differentiator territory

| # | Gap | Code evidence | Status |
| --- | --- | --- | --- |
| C1 | No notation or MusicXML | no `MusicXML` or notation symbols in `src/` | 🟡 partial: MusicXML clip export only; no score view |
| C2 | No video or timecode sync | no `video` symbols; SMPTE appears only to reject SMPTE-timed MIDI files (`src/MidiClipImport.h:75`) | 🟡 partial: SMPTE scoring, hit points, a video reference with preview and muxed export (PARITY-43); not run on Windows |
| C3 | No surround or Atmos | no `surround` or `Atmos` symbols in `src/` | 🟡 partial: discrete channel layouts and surround monitor; Atmos deferred |
| C4 | No per-note pitch/time editing, spectral repair, audio quantise or drum replacement | not present in the audio tooling headers | ✅ done in code: note-level pitch and timing editor, spectral editor (PARITY-39) and audio quantise from transients; drum replacement not found |
| C5 | No AAF/OMF/DDP interchange | no matching symbols in `src/` | 🟡 partial: DDP 2.00 CD image export (unverified by a replication plant); no AAF/OMF |
| C6 | Limited accessibility, localisation, custom keymaps and themes | hard-coded shortcuts and layout, per the source audit | ✅ done: keymaps, themes, scaling, localisation (PARITY-40, #731) |
| C7 | No user-facing scripting UI (the command engine is internal) | `src/CommandEngine.h` is not exposed as a scripting surface | 🟡 partial: Script Console and MIDI SDK (PARITY-42, #760, #761) |
| C8 | No AI assistance, collaboration or cloud sync | not present; `docs/AI_ASSISTANT_PLAN.md` is a plan, not code | 🟡 partial: chord assistant with an optional online part, off by default, and project compare/merge (PARITY-42); the general assistant (AI-01) and cloud collaboration are not built |
| C9 | No sample tagging or Splice-style integration | not present in the browser headers | ✅ done: tags, collections, similarity (PARITY-12, #727) |
| C10 | No MIDI 2.0, poly pressure or program-change handling | no `polyPressure`/`aftertouch`/`UMP`/`MIDI 2` symbols in `src/` | 🟡 partial: poly pressure, program change, UMP in/out and a SysEx librarian (PARITY-41); rest of MIDI 2.0 open (MIDI-10) |

## Prioritised recommendations

Ranked by competitive impact per unit of effort, weighted towards the
project's identity: composition-first, open source, shared clip model.

### P0 - close the "a professional cannot switch" gaps

✅ 1. **MIDI output and external-instrument tracks.** New track type that owns a
   MIDI output port and channel, sends scheduled note/CC data, and handles
   latency compensation and note-off on stop, seek and device change.
✅ 2. **Synchronisation.** Ableton Link first (the strongest collaboration
   signal), then MIDI clock in and out, then MTC/SMPTE, then OSC.
🟡 3. **Control-surface framework.** Start with MCU/HUI, then a generic
   parameter-learn path that can bind plugin parameters, not just scene actions.
✅ 4. **Export options.** Sample rate, bit depth, format, dither, and a render
   range. The render path already takes a sample rate internally
   (`src/WavExport.h:71-88`), so most of this is plumbing and UI.
✅ 5. **Automation write/latch/touch** plus exponential and bezier curves.

The data model, commands, tests and format plan for these five items are in
[P0_IMPLEMENTATION_SPEC.md](P0_IMPLEMENTATION_SPEC.md).

### P1 - workflow parity

✅ 6. MIDI CC lanes in the piano roll (generalise the existing lane model).
✅ 7. Per-track MIDI FX chain.
✅ 8. Humanise and a groove pool (natural extensions of the 23 note tools).
🟡 9. Multi-output plugin routing and a true plugin sandbox (separate process).
✅ 10. Track folders/VCA, track versions, cue mixes.
✅ 11. Batch export, render-in-place, MIDI file export.

### P2 - differentiation and scale

✅ 12. Raise the track and scene caps once capacity work lands.
🟡 13. Notation/MusicXML and video/timecode.
✅ 14. Per-note pitch/time editing and audio quantise.
🟡 15. A scripting UI over the existing command engine - a genuine open-source
    differentiator, since the engine already exists.
✅ 16. CLAP and ARA support.

## Quick wins

*2026-12-29: all of these have since been built; the list is kept as written.*

High value for low effort, because the underlying model already exists:

- **Export dialog.** `openExportWriter` hard-codes 48 kHz and stereo
  (`src/WavExport.h:62-68`); parameterise it and surface sample rate, bit depth
  and dither.
- **MIDI file export.** The note/clip model and a MIDI importer already exist;
  add the writer.
- **CC lanes.** The piano roll already draws velocity/MPE lanes
  (`src/PianoRollEditor.h:40`); generalise the lane data to arbitrary CCs.
- **Humanise/groove.** Implement as note transforms beside the existing 23
  tools.
- **Extra automation curves.** Extend the `Curve` enum and interpolation in
  `src/Automation.h`.
- **MIDI clock out.** Much cheaper than Link and immediately covers hardware
  sync.
- **Plugin-parameter MIDI learn.** Extend `src/MidiControllerMappings.h` from
  scene actions to parameters.

## Suggested sequence

1. Sync and MIDI out - unblocks hybrid studios and collaboration.
2. Export/import flexibility and automation write modes - removes delivery
   friction.
3. CC lanes, MIDI FX and groove/humanise - composition depth.
4. Control surfaces, plugin sandbox and multi-output - studio integration.
5. Raise limits, notation/video, scripting UI - scale and differentiation.

Each phase should be its own feature branch and pull request, per `AGENTS.md`.

## P0 implementation sketch

Short notes to seed a detailed spec. Each item names the touch points and the
tests that would prove it, without committing to a design.

**MIDI output / external instruments**

- Touch points: a new track/instrument kind in `src/SessionProject.h`; a
  `juce::MidiOutput` owner on the message thread with a lock-free hand-off to
  the audio thread; scheduling in the playback path that already produces note
  events for hosted instruments; device hot-plug and save/restore of port and
  channel.
- Must handle: note-off on stop, seek, loop wrap, device removal and project
  close; latency compensation against audio.
- Tests: scheduled note on/off ordering; no stuck notes across transport and
  device changes; save/load round trip.

**Synchronisation**

- Link: add the Ableton Link dependency, a beat/phase source, and a policy for
  who is master. MIDI clock: derive transport from 24 ppqn and send it.
- Must handle: tempo changes, start/stop/continue, and drift correction without
  blocking the audio thread.
- Tests: clock division maths, start/stop edges, and tempo-follow behaviour.

**Control surfaces**

- Generalise `src/MidiControllerMappings.h` from a fixed five-action table to a
  parameter-target table, keeping the existing lock-free publish/consume model.
- Add an MCU/HUI profile on top of the same mapping layer.
- Tests: learn/unlearn, conflict resolution, and no allocation on the audio
  thread.

**Export options**

- Parameterise `openExportWriter` and `exportArrangementWav`
  (`src/WavExport.h:62-68`, `:92-97`); keep 48 kHz stereo as the default so
  existing tests and stems stay stable.
- Add dither at the final bit-depth reduction.
- Tests: each format/rate combination writes a valid file of the expected
  length; existing stem tests remain unchanged at defaults.

**Automation write modes**

- Add a mode per parameter (read/write/latch/touch) and a capture path that
  records incoming parameter changes into `src/Automation.h` data.
- Extend `Curve` with exponential and bezier interpolation.
- Tests: write produces the same points as the input gesture; latch holds after
  release; touch returns to the previous value; curve evaluation matches
  expected samples.

## Documentation drift

*2026-12-29: this section describes 2026-12-06. The project format is now 163.*

The docs lag the code and should be reconciled before this audit is turned into
a roadmap:

- The project is at format 60 (`src/SessionProject.h`).
- MPE, Scala tuning, arpeggiator, note repeat, pitch correction, audio-to-MIDI,
  audio chord detection, MIDI file import and stem-separation foundations are
  implemented, but several are still listed as planned in
  `docs/FEATURE_CHECKLIST.md`.
- `docs/ROADMAP.md` and `docs/FEATURE_CHECKLIST.md` must not be edited in a
  feature pull request. Per `AGENTS.md`, add a note in `docs/changes/` and fold
  it in with `tools/fold_change_notes.py` in a separate docs-only pull request.

Until that reconciliation happens, planning from the checklist will both
re-plan work that is already done and miss the Tier A gaps above.

## What this audit did not verify

- Runtime behaviour, audio quality, latency or CPU use on real projects.
- Commercial plugin compatibility beyond what the existing tests cover.
- Hardware, control-surface or multi-monitor behaviour.
- Whether any gap is intentionally out of scope for the product.

## Appendix - key references

- `CMakeLists.txt:8-9` - 16 track / 32 scene caps.
- `CMakeLists.txt:33`, `:75` - VST3-only plugin hosting.
- `src/Automation.h:17` - linear/hold curves only.
- `src/AudioClipImport.h:36` - WAV/MP3 import only.
- `src/CommandEngine.h:372` - 196 command labels.
- `src/FaultGuard.h:13-16` - in-process containment, not isolation.
- `src/MainComponent.h:272` - audio device opened 0 in / 2 out.
- `src/MidiClipImport.h:9`, `:75` - MIDI import; SMPTE-timed files rejected.
- `src/MidiControllerMappings.h:16-18` - four scene actions plus stop-all.
- `src/MidiControllerProfile.h:26-28` - MPK mini profile.
- `src/MidiInputPanel.h:36` - input devices only.
- `src/PianoRollEditor.h:40` - velocity/MPE lane only.
- `src/PluginHost.h:41-48` - stereo-only layouts, extra buses disabled.
- `src/StockEffects.h:21` - 18 stock effects.
- `src/SynthEngine.h:208` - 50 presets.
- `src/Timeline.h:102-109` - stepped tempo changes, no ramps.
- `src/WavExport.h:62-68`, `:97` - 48 kHz stereo writer, fixed export rate.
