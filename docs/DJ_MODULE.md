# DJ module (optional add-on)

Alien Studio can load an optional DJ module, `AlienDJ.dll`, shipped by its own Setup
(`AlienStudio-DJ-Setup-<version>.exe`). Someone who only produces music never installs it and the app
shows nothing DJ-related. The plan and phases are DJ-01 to DJ-06 (workstream claims are open pull requests
titled with the ID).

## Installing

Install Alien Studio first. The DJ Setup asks for administrator rights and installs into the same folder as
Alien Studio, whether that was installed for all users (Program Files) or for one user.

## What exists (DJ-01)

| Piece | Where |
| --- | --- |
| The binary interface (plain C types, exact version match) | `src/DjModuleAbi.h` |
| Finding, loading and unloading the module | `src/DjModuleLoader.h` |
| The module itself (starts, reports its name and version, stops) | `src/dj/DjModule.cpp`, CMake target `AlienDJ` |
| Tools > DJ module... (status window, shown only when a module file exists) | `src/DjModulePanel.h`, `MainComponent.h` |
| Separate installer | `packaging/windows/AlienDJ.iss`, `tools/build_dj_installer.ps1` |
| Loader tests against real libraries | `tests/DjModuleLoaderTests.cpp` |

## What exists (DJ-02)

| Piece | Where |
| --- | --- |
| Two decks, trim and channel faders, crossfader (sharp or smooth), master, headphone cue bus | `src/dj/DjEngine.h` |
| ABI version 2: `prepare`, `load_track`, `command`, `state`, `overview`, `render` | `src/DjModuleAbi.h`, `src/dj/DjModule.cpp` |
| The module's audio on the shared device (main to outputs 1-2, cue to the project's cue output pair) | `src/DjHostAudio.h` |
| File decode (any format Alien Studio imports) and resample to the device rate | `src/DjTrackDecoder.h` |
| Deck window: load or drop a file, play, cue, seek on the waveform, tempo, keylock, faders, meters | `src/DjModulePanel.h` |
| Engine tests (bit-exact playback, tempo, pitch, crossfader, cue bus, no allocation, no torn state) | `tests/DjEngineTests.cpp` |

How a deck plays: at unity tempo it copies samples (bit-exact); with a tempo change and Keylock on it uses
`LiveStretcher` (Signalsmith, pitch kept); with Keylock off it resamples (Hermite) so the pitch follows.
Tracks are held in memory as floats, resampled to the device rate when loaded, up to 15 minutes each
(streaming from disk comes later). If the device's sample rate changes, loaded tracks are dropped and must
be loaded again.

Threads: `prepare`, `load_track`, `command`, `state` and `overview` belong to the message thread. `render`
belongs to the audio thread: no lock, no allocation (tested). Commands go in through a lock-free queue and
the state comes out through a seqlock, so the window never waits for the audio thread.

Headphone cue goes to the cue output pair set for the project (`CueOutput.h`) and is dropped when there is
none active; the window says so.

## What exists (DJ-03)

| Piece | Where |
| --- | --- |
| Beat grid fit: constant tempo to 0.01 BPM and the first beat, from the onset curve | `src/dj/DjBeatGrid.h` |
| Track analysis (tempo and grid, key) on the decoder thread, reusing the sample tempo and key detectors | `src/DjAnalysis.h`, `src/DjTrackDecoder.h` |
| Sync (tempo follow with half and double time, phase lock) and quantized start | `src/dj/DjEngine.h` |
| BPM, key (name and Camelot code), beat phase bar, Sync and Quantize in the window | `src/DjModulePanel.h` |
| Tests | `tests/DjBeatGridTests.cpp`, `tests/DjEngineTests.cpp` |

The app analyses a track (first two minutes for tempo, first 90 seconds for key) while it decodes and sends the
module the BPM, a beat position and the key as commands (ABI version 3). The module never analyses audio itself.

Sync on a deck needs a grid on it and another deck that is playing to a grid. The synced deck takes the other deck's
heard tempo (at half or double time when that is nearer, without phase lock) limited to +/-16 %, then speeds up or
slows down by up to 3 % until the two beats line up (the bar in the window turns from amber to the accent colour
within 0.02 of a beat). Moving the tempo slider ends sync. With Quantize on, pressing Play on a deck while the other
plays moves its start to the nearest matching beat.

The grid is one constant tempo per track; tracks whose tempo drifts, or whose detector locks to the wrong octave
or beat, need the grid editing, which is not built yet. Key is the detector's best guess and can be the relative
major or minor.

## What exists (DJ-04)

| Piece | Where |
| --- | --- |
| 8 hot cues per deck (empty pad sets, set pad jumps, Shift-click clears), snapped to the beat with Quantize | `src/dj/DjEngine.h` |
| Loops: auto loop of 0.25 to 32 beats (the same size again leaves it), manual in and out, halve and double, reloop | `src/dj/DjEngine.h` |
| Beat jump (+/-8 and 4 beats in the window; any size up to 256 through the ABI) | `src/dj/DjEngine.h` |
| 3-band EQ (-26 to +6 dB, 200 Hz and 2.2 kHz crossovers) with a kill per band, and a one-knob low-pass or high-pass filter | `src/dj/DjMixer.h` |
| Pads, loop buttons, jump buttons, EQ with kills and the filter in each deck, and cue and loop marks on the waveform | `src/DjModulePanel.h` |
| Tests | `tests/DjMixerTests.cpp`, `tests/DjEngineTests.cpp` |

ABI version 4: `AlienDjCommand` gained `index` (the pad or band), and the deck state carries the cues, the loop, the
EQ, the kills and the filter.

In direct mode a loop repeats the source bit for bit. With keylock or a tempo change the stretcher restarts at each
wrap, so a very short loop (under about a tenth of a second) may sound rough. Without a grid a beat is taken as half
a second so loops and jumps still work. EQ and filter come after the deck and before its fader, and the headphone cue
is taken after them and before the fader (pre-fader, post-EQ, post-effects), so you hear what you are about to bring in.

Not in DJ-04: a library browser (decks take a file by button or drag and drop for now), saving cues with the track,
and loop roll and slip mode.

## What exists (DJ-05)

| Piece | Where |
| --- | --- |
| Three effect slots per deck: any Alien Studio stock effect or a scanned VST3 effect, each with bypass, dry/wet and its editor | `src/DjFxChain.h`, `src/DjModulePanel.h` |
| Insert hook in the module (ABI version 5): called per deck and chunk, after the EQ and filter, before the fader and the cue send | `src/dj/DjEngine.h`, `src/DjModuleAbi.h` |
| Effects that follow tempo (delay, auto pan, beat repeat) read the deck's tempo (track BPM with its tempo change) as the host tempo | `src/DjFxChain.h` |
| Tests | `tests/DjFxChainTests.cpp`, the insert block in `tests/DjEngineTests.cpp` and `tests/DjModuleLoaderTests.cpp` |

The module is JUCE-free, so it cannot host effects. It calls the hook the app gives it (`alien_dj_set_insert`), set
before audio starts, and the app's chain processes the deck's audio in place on the audio thread.

A plugin that crashes, throws or returns NaN is switched off, the deck plays on without it (that chunk's audio is
restored), the slot shows why, and the plugin is parked and never called again, not even to be destroyed. Changing a
slot takes a short spin lock; if the audio thread meets it, that deck plays dry for that chunk. Plugins load in this
process behind the fault guard.

Not in DJ-05: the plugin sandbox worker (third-party plugins load in this process), latency compensation (an
effect that reports latency, such as a look-ahead limiter, is not aligned), saving slots with the DJ settings,
effects on the master bus, MIDI learn of plugin parameters, and beat-synced effect presets.

## Not done yet

Layouts for DJ controllers. Keyboard and pad controller mapping is built (below).

The main output has a limiter: after the master level, a peak above -0.3 dBFS turns both channels down at once,
and the gain comes back in about a tenth of a second. A quieter mix passes unchanged. The cue output has none.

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

## Not verified

- Listening checks: how it sounds, latency, the headphone cue on a real interface, and a loaded device at
  64 / 128 / 256 sample buffers.
- Installing the DJ Setup on a clean Windows 11 machine, and upgrading or uninstalling it (the script is
  written and compiled by the nightly workflow, but nobody has run the result).
- Third-party notices: nothing is ported from Open DJ or ClubCraft in DJ-01. Add them to
  `THIRD_PARTY_NOTICES.md` when a later phase ports an algorithm.

## Window

The DJ window uses the app theme and a normal title bar: it can be moved to another monitor, resized and maximised. When it is smaller than the panel was designed for (1000x880), the panel is scaled down so nothing is cut off. Every slider is labelled.

## What exists (DJ-07)

- **Gain** per deck (-12 to +12 dB) with a level meter that shows the deck after EQ, effects and gain.
- **Crossfader side** per deck: A, B or through.
- **Cue / Master mix** in the headphones: the cued decks, the main mix (before the master level), or a blend.
- **Record** writes the DJ output (not the rest of Alien Studio) to a 24-bit stereo WAV while you play. Closing the DJ window does not stop it. An unfinished take is kept by the same recovery used for Alien Studio recordings. A change of sample rate ends the take.

## What exists (DJ-08)

- **Tempo range** per deck: 8, 16 or 50 percent either way.
- **Loop sizes** 1, 2, 4, 8 and 16 beats.
- **Key shift** of up to 6 semitones at the same speed, and **Match**, which picks the smallest shift that mixes with the other deck (same key, relative major or minor, or a fifth).
- **Time remaining** beside the position; the waveform border flashes in the last 30 seconds.

## What exists (DJ-09)

- **Bend -/+**: hold to run 4 percent slower or faster; the Tempo slider does not move and sync waits.
- **Slip**: the track keeps time under loops, hot cues, brake and reverse; letting go returns to it.
- **Roll**: hold for a loop of 1/8 to 2 beats that always returns on release.
- **Brake** slows to a stop in about a second; **Reverse** plays backwards while held.

## What exists (DJ-10)

- **Sampler**: 8 pads under the decks, for sounds up to a minute. Click an empty pad or drop a file on it to load; click to play; right-click to loop; Clear then a pad empties it (shift-click too). Hot cues have the same Clear button, and right-click removes one. A file a pad refuses is named on the pad for a few seconds ("Over 1 minute" or "Can't load"). One level for all pads, mixed in before the master level (and so included in recordings). No beat sync.

## Controllers and keyboard (DJ-06)

**Learn a knob or pad.** Turn the device on in the Devices view, open the DJ window, press **Learn**, click a control,
then move a knob or hit a pad. Right-click a control (while Learn is on) removes its mapping. Press Learn again to finish.
A knob does nothing until it reaches the value on screen, so nothing jumps.

While the DJ window is open, mapped knobs and pads work the decks and are not passed to the studio.

**Akai MPK mini IV.** **Controller: MPK mini IV** loads a starter layout for the factory user preset:

| | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Pads, bank A | Hot cue 1 | Hot cue 2 | Hot cue 3 | Hot cue 4 | Play | Cue | Sync | Deck A / B |
| Pads, bank B | Sample 1 | Sample 2 | Sample 3 | Sample 4 | Sample 5 | Sample 6 | Sample 7 | Sample 8 |
| Knobs | EQ low | EQ mid | EQ high | Filter | Gain | Volume | Tempo | Crossfader |

Bank A and knobs 1 to 7 work the deck shown on the **Controls: Deck** button. If your device sends other numbers,
use Learn (the layout expects the pads on MIDI channel 10, so the keys stay playable). An empty sample pad is loaded with the
mouse. Mappings are saved in `%APPDATA%\Alien Studio\dj-controls.json`, not in the project.

**Keyboard**, while the DJ window is in front:

| | Play | Cue | Sync | Hot cues 1-4 | 4-beat loop | Reloop / exit | Bend - / + | Slip | Brake | Reverse |
|---|---|---|---|---|---|---|---|---|---|---|
| Deck A | Q | W | E | 1 2 3 4 | A | S | Z X | D | F | R |
| Deck B | P | O | I | 7 8 9 0 | L | K | , . | J | H | U |

Bend, brake and reverse act while the key is held. Shortcuts are fixed in this version.

Not yet: layouts for DJ controllers, relative ("endless") knob mode, pad lights.
