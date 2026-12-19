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

**Saving a chain today.** An FX rack preset saves a rack's effects and macros and loads them onto another rack. An instrument rack preset saves the instrument, layers, effects and macros. That is the closest existing feature to a homemade plugin. There is no named user device in the plugin browser, no Plug Studio editor, and no device that is only a saved stock chain with its own name.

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

Goal: build a named effect from Alien Studio stock processors, save it, and insert it later like a plugin.

This is a studio inside the app. It is not a compiler that emits a VST3, and it does not host the user's chain as a third-party plugin file in the first slices.

### Slice 1 — Save the current stock chain as a user device

- On a track, bus, return or master rack whose devices are all stock effects, **Save as user device…** asks for a name.
- The file stores the ordered stock devices, their parameter values, host dry/wet, and the rack macros that target those devices. Third-party plugins in the rack refuse the save and say why.
- The plugin browser gets a **User devices** group. Inserting one adds those stock effects (or replaces the rack, matching how FX rack presets load today) in one Undo step.
- A missing or damaged file is refused. Tests: save, insert, parameter values match, Undo removes the insert, a rack that contains a VST3 cannot be saved as a user device.

Reuse the rack-preset writer where the data already matches. The new part is the name, the browser entry, and the refusal when the chain is not stock-only.

### Slice 2 — Plug Studio editor

A window, Plug Studio:

- Start empty or from a saved user device.
- Add stock effects from the same catalog the Plugins page uses, reorder, bypass, set defaults.
- Map up to eight macros, same rules as rack macros.
- Audition on the selected track without committing, then Save or Insert.
- Rename and delete from the user-device library. Delete does not change projects that already inserted the devices.

No new DSP in this slice. The editor only arranges stock processors.

### Slice 3 — User device as one rack slot (format bump)

Later, and only when a format number is free: one rack slot holds the whole user device, with its own name (related to REQ-16) and macros, instead of expanding into many slots. Older builds refuse a project that contains that slot. This slice needs the usual format review. Do not start it while another open PR owns the next format number.

Out of slice: exporting a user device as VST3/CLAP, parallel chains and a Patcher graph (PARITY-37), putting third-party plugins inside a user device, and a custom painted panel beyond macros and the stock editors.

## Suggested order

1. REQ-20 slice 1 (Clean sample from stock tools) — smallest useful cleanup, no new DSP.
2. REQ-21 slice 1 (save and insert a stock chain) — uses rack presets.
3. REQ-20 slice 2 (denoise) — new DSP, license check if a library is vendored.
4. REQ-21 slice 2 (Plug Studio window).
5. REQ-20 slice 3 (optional AI cleanup) — after the stock path works, and under the AI-01 key rules.
6. REQ-21 slice 3 (one-slot user device) — only with a free format number.

Each slice is its own branch and pull request, with tests, and with verified / not verified split. Do not mark cleanup or a user device done from a compile alone.

## Acceptance notes

- Original media stays on disk unless the user explicitly replaces it.
- Every accepted cleanup or insert is one Undo step through the Command Engine.
- Windows listening of a cleaned MP3, and a Plug Studio audition, stay unverified until someone does them.
