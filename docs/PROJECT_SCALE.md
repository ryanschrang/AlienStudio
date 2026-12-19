# Project key and scale (T2-04 / MIDI-06)

Project format 34 adds one `ProjectMusicalScale` to the project document and saved
project data: `defined`, root pitch class 0-11 and one of the existing ten ScaleType
values. Highlight and snap flags remain local view preferences. Future consumers
should read this shared context rather than introduce independent project keys.

In Piano Roll > Scale, choose a local Root and Scale, then **Use as project scale**.
This saves the context as one Undo step and enables **Follow project scale** in
that editor. A following editor uses the shared root/type for highlighting, Scale
rows and pitch snapping. Turn following off to restore its prior local key; turn
it on again to use the latest project key. To choose a different project key,
turn following off, edit Root/Scale, then publish it again. Changes never transpose
existing notes or retune audio. Notes outside the scale remain visible in Scale rows.

Executing a metadata edit sends a dedicated UI-context notification; it does not
republish audio or recreate plugin instances. Undo/Redo and reopening restore the
context through the existing document lifecycle. Busy, recording/count-in, invalid
values and stale project scopes refuse before metadata/history changes. No-op
edits preserve redo.

Files before version 34 load with an undefined project scale. Following an undefined
context falls back to the local settings. Older applications reject version 34 files
instead of silently dropping the new metadata. Follow mode is a local editor preference,
not a saved musical property.

Delivered: shared model/persistence, Piano Roll guide/fold/snap adoption, and optional
Channel Rack pitch-graph snapping. In Rack > Pitch graph, turn on **Scale** to snap
newly drawn pitches to the saved context. Undefined context leaves drawing chromatic.
The graph uses the existing MIDI-60 unity reference and searches inside its -24..24
semitone range, with ties downward. Samples retain that existing unity reference;
this does not infer a loaded sample's acoustic key. Right-click still resets to zero,
even when that pitch is outside the key. Existing steps are not rewritten, and playback
never resnaps them when the project key changes. The toggle is a local view preference.
A changed project, scale, row, pattern or pattern content cancels a stale draw gesture.

Piano Roll > Euclidean rhythm offers **Snap to project scale**. It snaps
the requested MIDI pitch to the nearest tone of the current shared context when
Apply is pressed (ties downward, bounded to MIDI 0-127). This option is independent
of the Scale tool's local settings and follow/snap toggles. An undefined project
key leaves the pitch chromatic. Changing the key later never retunes generated
notes. Generator settings are local and do not change the project format.

**Scale degree** selects a tone directly by degree and tonic octave. For example,
degree 3 at octave 4 gives E4 in C major and E-flat 4 in C natural minor. The
degree list follows the saved scale. Apply requires a defined scale and a valid
degree and MIDI pitch. One Undo removes the generated rhythm.

Piano Roll > Chord progression offers **Project scale** alongside Major and
Natural minor (claim #284). It builds triads on the four selected degrees of
the current project scale, including diminished and augmented triads. The
Tonic MIDI control chooses the octave and the saved project root supplies the
pitch class. Apply requires a defined seven-note scale. An undefined key,
pentatonic, blues or chromatic scale leaves the clip untouched. The four chords
are one Undo step and retain their notes when the project key changes.

Piano Roll > Randomize has a **Project scale** option (claim #295). With a
nonzero pitch range and a defined project scale, each selected note's proposed
pitch snaps to the nearest scale tone within the requested semitone range and
MIDI bounds. Ties go downward. If the range contains no scale tone, the original
pitch is kept. The seed still controls timing and velocity as before. Undefined
project keys use chromatic randomization.

Note-based rack rows can use the Piano Roll's existing follow option. Song sections
and the editable chord-track context are documented in SONG_SECTIONS.md and
SONG_CHORD_TRACK.md. Chord creation seeds its root from the saved key, but its
explicit quality and subsequent edits stay independent of that key. Pitch-choosing
Piano Roll generators use this scale: Euclidean, chord progression, randomize,
double, connect, pitch mirror, scale-step transpose, seed melody and shape melody.
Strum, quantize, legato and arpeggiate do not invent pitches. Section move, copy
and swap rearrange clips with the arrangement. Automatic accompaniment is Tier 3
(INTEL-01), documented in SONG_CHORD_TRACK.md. MIDI-06 and CHORD-01 are finished
in code. Windows listening, physical keyboard and DPI checks are recorded separately.

Verification: SessionProjectTests covers strict format validation and migration;
ProjectControllerTests drives the actual Scale controls and history/scoped guards;
TypingPianoFocusTests retains existing guide and focus coverage. Native listening,
physical keyboard/DPI checks and hardware acceptance are recorded separately.
