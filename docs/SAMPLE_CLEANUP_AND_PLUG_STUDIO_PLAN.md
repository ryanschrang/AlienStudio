# Sample cleanup and Plug Studio (REQ-20, REQ-21)

Status: **planned, not scheduled.** Nothing in this document is implemented.
Tier 1 stays first. These rows do not pull effort away from the foundation.

Two owner requests from 2026-12-18:

1. Import an MP3 (or other supported audio) and clean it up, with an optional AI cleanup filter.
2. Build a personal effect inside Alien Studio from the stock tools, and reuse it like a plugin. Working name: **Plug Studio**.

Related open work that this plan does not replace: PARITY-39 (note pitch editor and a spectral audio editor), PITCH-01 (pitch editing), PARITY-37 (parallel effect racks / Patcher-style routing), AI-01 (composition assistant), REQ-16 (rename a plugin instance).

## What already exists

**Import.** Session, Song, browser, drag-and-drop, samplers and pads accept `.mp3` and the other formats in `src/AudioImportFormats.h`. On Windows the MP3 path depends on the system codec. Import decodes the file. It does not clean it.

**Clip edits that help a little.** Song audio clips can be trimmed, faded, reversed, gained and normalized. A Session clip can be pitch-corrected to the project scale into a new take. These are not noise, click, hum or room cleanup.

**Stock processors that can tidy a sound, by hand.** Alien EQ, Filter, Gate, De-Esser, Compressor, Limiter, Transient Shaper and Pitch Correct. None of them is a denoise, declick or de-hum tool. Status text on the AI assistant page already says noise clean-up is not built.

**Saving a chain today.** An FX rack preset saves a rack's effects and macros and loads them onto another rack. An instrument rack preset saves the instrument, layers, effects and macros. That is the closest existing feature to a homemade plugin. There is no named user device in the plugin browser, and no graphical Plug Studio where a person builds that device by placing stock tools on a canvas.

**Audio lab.** The Audio lab view records a take, recovers unfinished takes, and renders a tempo match. It does not denoise or repair a sample.

**AI.** AI-01 is a plan for chords, patterns and arrangement, off by default, with the user's own key. It is not an audio cleanup model.

## REQ-20 — Import and clean a sample

Goal: drop in an MP3, hear a cleaned copy, keep the original file, undo the edit.

### Slice 1 — Clean sample (no model, no network)

A clip or browser action, **Clean sample…**, on decoded audio the importer already accepts.

- The user picks a preset: Speech, Vocal, Field recording, or Music (gentle).
- The action renders offline on a worker through a fixed stock chain chosen for that preset (high-pass or EQ, gate, de-esser where it fits, light compression, peak ceiling).
- The result is a new WAV in the project takes folder. The original clip or file stays. One Undo removes the new take or restores the previous clip audio.
- Refuse, with a reason: no decoded audio, a clip past a length budget (same spirit as the one-minute pitch-correct limit, raised only if tests show it is safe), or a render already running.
- Tests: a short fixture with hiss and a click; the cleaned copy is a different file; Undo restores; a MIDI clip and a missing file are refused. Listening on a real MP3 is a Windows check, not a CI claim.

This slice uses tools the app already has. It will not remove steady noise the way a denoiser does. The dialog should say that.

### Slice 2 — Denoise device

A stock effect, offline first, realtime only after the offline path is proven.

- **Profile denoise:** the user marks a quiet stretch; the processor learns that spectrum and subtracts it. Identity test: silence in, silence out; a tone plus the learned noise loses the noise and keeps the tone within a set error.
- **Speech denoise (optional dependency):** a permissively licensed local model may be vendored only after a license check. RNNoise (Xiph, BSD-3-Clause) is a candidate for speech at 48 kHz. It is a poor fit for music beds. Do not bundle it until the check is recorded. No model download at runtime unless the user asks.
- Insert on a track like any other stock effect, and callable from Clean sample as an extra step.
- No heap allocation, lock or log in the audio callback. Parameters automatable. State saved with the device.

Spectral painting, click repair by hand, and a full wave editor stay with PARITY-39. This slice is one processor plus the Clean sample step.

### Slice 3 — Optional AI cleanup filter

Off by default. Alien Studio still cleans with slices 1 and 2 when this is off.

- A **Cleanup** choice on Clean sample: Stock only (default), or AI cleanup when the user has turned it on.
- Two allowed backends, both explicit:
  - A local model the user installed, if a later license review accepts one for music as well as speech.
  - A network service, only with the user's own key, stored the same way as AI-01 (Windows Credential Manager, never in the project or the repo).
- Show what will be sent before a network request. Audio leaves the machine only after that click.
- The returned audio is untrusted: check length, channel count, sample rate and peak before preview. Preview, then Accept writes a new take as one Undo step. Reject leaves the project unchanged.
- Runs on a worker. The audio callback does not call the model or the network.
- Tests use a fake backend that returns a known buffer, a truncated buffer (refused) and a cancel. No live API in CI.

Out of slice: stem separation, vocal tuning beyond existing Pitch Correct, destructive overwrite of the source MP3, and claiming cleanup quality from a passing test.

## REQ-21 — Plug Studio

Goal: open a graphical studio, build a named effect from Alien Studio stock processors, save it, and insert it later like a plugin.

Creating the device happens in that window. Saving whatever is already on a track rack is a shortcut, not the way the feature is used.

This is a studio inside the app. It is not a compiler that emits a VST3, and it does not host the user's chain as a third-party plugin file in the first slices.

### The Plug Studio window

View > Plug Studio, and a button on the Plugins page, opens a resizable window (detachable, same as the other editors).

Layout, left to right:

- **Stock tools.** The same catalog the Plugins page uses, searchable. Drag a tool onto the canvas, or double-click to append it.
- **Canvas.** The custom plugin as a left-to-right chain of blocks. Each block shows the stock name, a bypass switch, and a small level or the most important knob. Drag to reorder. Drop on the trash or press Delete to remove. Click a block to open that stock effect's own editor.
- **Face.** The plugin the user is making: name, colour, and up to eight macro knobs. Each macro maps to parameters on the blocks, with the same rules as rack macros. The face is what Insert puts on a track.
- **Library.** Saved user devices. Open one onto the canvas, rename, duplicate, or delete. Delete does not change projects that already inserted the device.

Transport on the window: Audition plays the selected track through the canvas chain without writing the project. Stop restores the track. Save writes the user device. Insert adds it to the selected rack as one Undo step. A chain that is empty, over the rack's FX limit, or contains a third-party plugin cannot be saved, and the window says why.

Keyboard: the window takes focus like the other editors. Undo inside Plug Studio undoes canvas edits until Save. After Save, the project Undo stack is unchanged until Insert.

No new DSP. The window only arranges stock processors and their existing editors.

### Slice 1 — Graphical studio, save, and insert

Ship the window above, plus the user-device file and the **User devices** group in the plugin browser.

- The file stores the name, colour, ordered stock devices, parameter values, host dry/wet, and macros.
- Insert expands the device into those stock effects on the selected rack (same load path as an FX rack preset) in one Undo step.
- **Save rack as user device…** on a stock-only rack opens Plug Studio with that chain already on the canvas, so the graphical editor is still where the name and face are finished.
- Tests: build a two-effect device in the window model (add, reorder, bypass, macro, save), reload it, insert it, parameter values match, Undo removes the insert, an empty canvas and a VST3 block are refused. Window layout checks can follow the other editor tests. A person still has to open the window on Windows.

Reuse the rack-preset writer where the data already matches.

### Slice 2 — User device as one rack slot (format bump)

Later, and only when a format number is free: one rack slot holds the whole user device, with its own name (related to REQ-16) and the face macros, instead of expanding into many slots. The Plug Studio face becomes the slot editor. Older builds refuse a project that contains that slot. This slice needs the usual format review. Do not start it while another open PR owns the next format number.

Out of slice: exporting a user device as VST3/CLAP, parallel chains and a Patcher graph (PARITY-37), putting third-party plugins inside a user device, and a free-form painted panel beyond the blocks, macros, and the stock editors.

## Suggested order

1. REQ-20 slice 1 (Clean sample from stock tools) — smallest useful cleanup, no new DSP.
2. REQ-21 slice 1 (Plug Studio window: build, save, and insert a stock chain).
3. REQ-20 slice 2 (denoise) — new DSP, license check if a library is vendored.
4. REQ-20 slice 3 (optional AI cleanup) — after the stock path works, and under the AI-01 key rules.
5. REQ-21 slice 2 (one-slot user device) — only with a free format number.

Each slice is its own branch and pull request, with tests, and with verified / not verified split. Do not mark cleanup or a user device done from a compile alone.

## Acceptance notes

- Original media stays on disk unless the user explicitly replaces it.
- Every accepted cleanup or insert is one Undo step through the Command Engine.
- Windows listening of a cleaned MP3, and opening Plug Studio to build and audition a device, stay unverified until someone does them.
