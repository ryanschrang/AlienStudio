# Stem separation, and the 2026-12-20 wish-list triage

Status: the stem separation design below is built (PARITY-35). The wish list is still a plan.

## Why

The owner asked for Alien Studio to split an audio file into stems, and quoted twelve things
users say other DAWs lack. This page records what already exists, the design for turnkey stem
separation (PARITY-35, CONV-02), and a feasibility ranking of the twelve wishes.

## What existed before PARITY-35

- `src/StemSeparation.h`: bounded chunk and overlap-add pipeline with injectable `Infer`.
- `src/OnnxStemModel.h`, `src/OnnxStemExport.h`, `src/StemFileExport.h`: ONNX Runtime adapter and a
  file-to-folder export (Drums, Bass, Other, Vocals WAVs).
- `src/StemImportPlan.h` and File > Add stems from folder: import four WAVs as tracks.
- Gaps: compiled out by default (`ALIEN_ENABLE_ONNX_STEM_SEPARATION`), needs a hand-built ONNX
  Runtime and hand-written manifest, input must already be at the model's sample rate, output
  goes to a folder and not onto aligned tracks. Never run with a real model.

## Design

1. **Model.** Meta's Stem Fission v1-Small (code and weights MIT), chosen by the owner on 2027-01-01. The app uses
   the 16-bit ONNX conversion `johannhartmann/stem-fission-onnx` (about 890 MB, MIT; encoder and separator). The
   official weights are PyTorch files (1.8 GB). HT-Demucs was the first choice and was dropped: this plan called it
   MIT, which is true of its code only. Its authors say the licence of the weights is not clear (demucs README) and
   that the MIT licence does not cover them (facebookresearch/demucs#327).
2. **Delivery.** Download on first use, only after a click, to the user data folder. Check size
   and SHA-256 against values built into the app. The model is not in the installer. Attribution in THIRD_PARTY_NOTICES.md.
3. **Runtime.** ONNX Runtime with the DirectML provider where available, CPU otherwise
   (on an Intel Arc 140V an 8 s piece takes about 5 s, and one to four minutes on the processor alone). On the graphics card the separator runs with ONNX Runtime graph optimisation off: with it on, DirectML returns wrong masks (about 3 dB from Meta's output, against 43 dB with it off). The DirectML is the copy that comes with Windows. Release builds turn the option on.
4. **Front end.** Resample to 44.1 kHz, mono to stereo, the mel and complex spectrograms, complex masks, iSTFT and chunk cross-fades around the model, as in the reference code. The separator takes the spectrum planes as left real, left imaginary, right real, right imaginary, which is Meta's order; the converted model's card lists another, which is wrong.
5. **UI.** Song clip menu "Separate stems into tracks": one worker, progress, Cancel, then four
   tracks aligned to the clip's start and warp, in one Undo step through the Command Engine.
   File > Separate audio into stems keeps writing WAVs to a folder.
6. **Tests.** Mock `Infer`: four aligned tracks and one Undo step; cancel cleans up; bad hash,
   missing and damaged model give clear messages. Sound quality and DirectML on other GPUs are
   listening and hardware checks for the owner.

## Feasibility of the twelve wishes (easiest first)

| # | Wish | Verdict | ID |
| --- | --- | --- | --- |
| 1 | CPU per plugin | Easy: extend REQ-17 timing to rack slots | REQ-22 |
| 2 | Folder and naming templates | Easy: wildcards in project and export paths | REQ-24 |
| 3 | Hover-to-map MIDI | Easy to medium: hover target on the MIDI Learn bar; native plugin editors use the parameter list | REQ-23 |
| 4 | Stem separation | Medium: mostly built; see Design | PARITY-35 |
| 5 | Preview of closed projects | Medium: cached preview file beside the project | REQ-25 |
| 6 | Branching undo | Medium: `DocumentHistory` becomes a tree with bookmarks | REQ-26 |
| 7 | Post-fader inserts, Control Room | Medium (inserts), larger (Control Room) | REQ-27 |
| 8 | Fast piano roll entry | Medium; slides need a note-model change | REQ-28 |
| 9 | Modulators on any parameter | Medium to high; builds on PARITY-34 | REQ-29 |
| 10 | Project interchange | High; DAWproject, not AAF/OMF | REQ-30 |
| 11 | Plugin version recall | Hard; record and warn only | REQ-31 |
| 12 | Online co-editing | Very hard; Tier 4 research | REQ-32 |

## First wave

REQ-22, REQ-23, PARITY-35, one PR each, after this docs PR. Tier 1 work keeps priority.
