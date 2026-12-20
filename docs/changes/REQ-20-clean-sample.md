# REQ-20 slice 1: Clean sample

A Session audio clip can be cleaned with one menu choice. No new DSP, no model and no network.

## What changed
- `src/SampleCleanRender.h`: `sample_clean::renderClip(clip, preset)` renders a decoded clip offline through the stock `MultimodeFilter` (steep high-pass), `Gate`, `DeEsser`, `Compressor` and `Limiter` from `StockDsp.h`, after removing the clip's DC offset. The limiter's look-ahead delay is dropped, so the result lines up with the original and has the same rate, channels and length.
- Presets: Speech, Vocal, Field recording, Music (gentle). The values are in `chainFor`.
- `command::cleanSampleClip(controller, track, scene, folder, preset)` saves `<name> clean.wav` and places it in the next empty cell through `saveAndPlaceClip`, as one Undo step named "Clean sample". It follows `pitchCorrectClip` exactly.
- `SessionView.h`: a **Clean sample** submenu on a Session audio clip's context menu.

## Limits
- At most two minutes of decoded audio; streamed and key-zone clips, frozen tracks and MIDI clips are refused.
- It does not remove steady hiss or broadband noise. That is REQ-20 slice 2 (denoise device). The AI filter is slice 3.
- The browser action named in the plan is not built; the action is on Session clips.

## Tests
`tests/SampleCleanTests.h`, run inside `CommandEngineTests`.

## Not verified
Not listened to on a real MP3 or any real recording. The menu was not opened in the running app.
