# REX / REX2 import

PARITY-03 first slice. Session and Song audio import, sample browser wildcards, and
disk readers accept `.rex` and `.rx2` beside the other import formats
(`src/AudioImportFormats.h`). Slice markers feed the existing drum-pad slicer
(`DrumPadEdit` / `SliceDrumPad`).

## What this build does

| Extension | Behaviour |
| --- | --- |
| `.rex` (REX1) | Import as AIFF-based 16-bit PCM. Optional `MARK` chunk positions become `SessionAudioClip::importSliceBounds` and can map onto up to eight drum pads. |
| `.rx2` (REX2 open subset) | Import only when `SDAT` is uncompressed 16-bit big-endian PCM whose size equals `frames * channels * 2`, with `SINF` metadata and optional nested `CAT`/`SLCL`/`SLCE` slice starts. Fixtures use this layout. |
| `.rx2` (commercial / compressed) | Refused. Propellerhead's lossless codec needs the REX Shared Library, which Alien Studio does **not** bundle. |
| `.rcy` | Refused. ReCycle project/session files are not loop imports; export `.rex` or WAV/AIFF from ReCycle. |

Corrupt or truncated containers return a non-empty error and no clip.

## Codec and license constraints

- **REX Shared Library** (Reason Studios / Propellerhead) is the supported way hosts decode proprietary REX2 audio. Playback integration was opened to third parties for a free developer download historically; the library remains a separate binary with its own terms and is not shipped in this repository.
- Alien Studio therefore **does not** decode proprietary locked REX2 variants in this slice. Export WAV, AIFF, or REX1 from ReCycle/Reason, or use another DAW that embeds the shared library.
- Propellerhead ecosystem sync (ReFill, Reason song round-trip) is out of scope.
- REX1 is ordinary AIFF PCM plus markers; no proprietary decoder is required.
- The uncompressed RX2 subset exists so CI can exercise container and slice parsing without redistributing Reason Studios binaries or encrypted sample libraries.

## Tests

`RexImportTests` builds REX1 (AIFF+MARK) and uncompressed RX2 fixtures, checks Session import, slice-to-pads via `drum_pad::apply`, proprietary RX2 refusal text, corrupt files, and `.rcy` refusal. `AudioClipImportTests` covers extension registration.

## Not in this slice

- Bundling or dynamically loading the REX Shared Library
- Tempo-synced REX clip playback / MIDI groove export from slice tables
- Full Propellerhead ReFill or Reason project interchange
