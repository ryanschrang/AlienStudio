# PARITY-35 part 3: Replace the original clip with its stems

After a separation, the "Add the stems to the Song?" dialog already offered "Under the original clip" (stems lined up with the
Song clip of that file, which is muted). It now also offers **Replace the original clip**: the same line-up, but the original clip
is deleted from the Song instead of muted. The track creation, names and the deletion are one Undo step, so one Undo puts the
clip back.

- `src/StemImportPlan.h`: `Placement::remove` and `stem_import::replaceOriginal(clips)` (same clip and tick as `underOriginal`).
- `src/MainComponent.h`: the extra button, `DeleteSongClips` instead of `SetSongClipsMuted` when `remove` is set, and its status line.
- Only an aligned clip (starts at the file's first sample, unstretched, not transposed, not already muted) qualifies, as before.

Not in this slice: stems for a selected range (the separation itself would have to run on part of the file) and other stem layouts.

## Tests
`StemSeparationTests`: replace picks the same clip and tick as "under the original" and asks for removal; no aligned clip means no
offer; the other placements never remove a clip.

## Not verified
The dialog and the Undo were compiled, not run in the app. No real separation model was run.
