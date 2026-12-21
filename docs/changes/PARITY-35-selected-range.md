# PARITY-35 part 4: Stems for a selected time range

Shift-drag across the Song's bar ruler to pick a time range, right-click the ruler and choose **Separate time selection into
stems...**. Only that part of the audio is separated, so a long track does not have to be processed whole. The four stems are
that long, and the "Add the stems to the Song?" dialog offers **At the selected range**: the four tracks are created with every
stem starting where the range starts, so they sit exactly under the part that was separated (one Undo step, as before).

- The source is the selected Song audio clip, or the audio clip under the range when none is selected. It must play its file from
  the first sample, unstretched and not transposed (the same "aligned" rule as "Under the original clip"). A range over clips of
  different files asks for one clip.
- `src/StemImportPlan.h`: `stem_import::rangeOf(clip, from, to, tempoMap, rate, sourceFrames)` turns the range into file frames
  (seconds follow the tempo map, since an unwarped clip plays at the file's own speed) and the tick the stems start at. A range
  before the clip starts at the clip; one past the end stops at the file's end; under half a second or outside the clip gives nothing.
- `src/StemFileExport.h`: `exportFiles(..., std::optional<FrameRange>)` reads and writes only those frames; a range outside the file
  is refused and leaves no folder. `src/OnnxStemExport.h` / `OnnxStemModelCompile.cpp` pass the range through.
- `src/TimelineView.h`: the ruler item (shown only when stem separation is built in). `src/MainComponent.h`: `separateTimeRange`.
- No project format change and no new command: nothing is stored until the stems are added, and that uses the existing tracks and
  import path.

## Tests
`StemSeparationTests`: a range separates into four stems of exactly its length holding the file's frames 10 to 29; ranges that start
below 0, are empty or run past the file are refused with no folder left; `rangeOf` for a range inside the clip, one that starts before
it, one past the end, ones that plan nothing (before the clip, under half a second, empty, clip not aligned) and one across a tempo change.

## Not verified
The ruler item, the dialogs and the ONNX path in `MainComponent.h` are compiled only when `ALIEN_ENABLE_ONNX_STEM_SEPARATION` is on,
which this build is not: that code was read, not compiled or run. No real separation model was run, and nothing was listened to.
