# Song chord track (T2-04 / CHORD-01, format 36)

The **Chords** strip below Song sections holds up to 256 non-overlapping harmonic
ranges. Set a loop, right-click empty space in the strip and choose **Create ...
Major chord from loop**. The menu shows the exact root to be created: the saved
project root, or C when no project key is defined. Major is an explicit default,
not an inference about the project's scale.

Right-click a chord to choose its Root or Quality, use the current loop as its
range, go to its start, loop it or delete it. Click a chord to seek to its start.
Quality choices reuse the Piano Roll chord vocabulary: Major, Minor, Diminished,
Augmented, Sus2, Sus4, Dominant 7, Major 7 and Minor 7. Root is a pitch class
0-11, displayed with canonical sharp names; there is no octave or inversion in
this harmonic context. Labels and colours derive from root/quality.

Each edit is one Undo/Redo step. Ranges must fit inside the Song and be at least
one sixteenth long; adjacent ranges and gaps are allowed. Overlaps, invalid values
and capacity refuse atomically. No-ops/refusals preserve redo. Busy edits refuse;
deferred actions check project scope, chord identity/content and any captured loop
range. Tempo/meter edits preserve musical ticks, adding Song bars when needed.
The Song cannot be shortened below a chord's end.

`Timeline::chordAt(tick)` is the shared read-only context query. Endpoints are
exclusive; a gap returns no chord. `SongChord` uses the existing `ChordType` enum
so future consumers can use the same quality definitions as the Piano Roll.
The document owns this context; future audio consumers must compile it into their
immutable playback snapshots rather than read a changing document on the callback.

Use **Create MIDI clip on** in a chord's menu to choose a Song track and turn the
chord into an editable MIDI clip. The clip uses the existing Piano Roll voicing
rooted at MIDI 60 plus the pitch class, with notes sustained for the exact chord
range. The clip belongs to the Song and its notes are independent of later chord
edits. One Undo removes the clip.

**Create arpeggio MIDI on** and **Create bass line MIDI on** (chord and section menus, T2-04) make the same clip in
another style: an arpeggio puts a sixteenth note on each step, rising through the chord's tones from the root at C4
and starting again; a bass line holds each chord's root at C2 for the chord. The clip's name says its style, and the
range, track and Undo rules are the same as for held chords.

**Move chord to playhead** shifts an existing chord so it starts at the play
position, keeping its duration, root and quality, in one Undo step. It is
refused when the destination is outside the Song or overlaps another chord
(other than itself). **Swap with previous chord** and **Swap with next chord**
trade places with the neighbouring chord on either side, each keeping its own
length and harmony; a chord lying in the way of the new ranges refuses the swap.
**Copy chord to playhead** remains the non-destructive counterpart.

Open a Song-owned MIDI placement in Piano Roll, then choose **Chord stamp** and
enable **Use Song chord**. The source cursor maps to its first occurrence inside
the opened placement, accounting for left trim and source repeats. The chord
track supplies the root pitch class and quality. The Root MIDI control supplies
the octave, with C4 at MIDI 60. Preview and Apply use the current Song chord.
Apply in a gap or outside the placement leaves notes and history intact. A stamp
creates ordinary MIDI notes in one Undo step, and shared placements still share
those notes.

**Fit notes to the chord track** (Song clip menu, T2-04) moves each note of a
Song-owned MIDI clip to the nearest tone of the chord it is heard under, down on
a tie, read through the placement's offset and loop like Chord stamp. Notes in a
gap keep their pitch; notes the fit lands on the same pitch and start become one
note with the longer length. It is one Undo step through `SetPlacementClipNotes`,
shared placements hear the change, and a placement of a Session clip is refused
until it is made unique, so the Session clip stays as it is.

Creation requires an empty range on the destination track and supports up to
256 sixteenth notes. Recording, busy or frozen targets refuse the operation.
The menu resolves the chosen track by identity, including after track reorder.
Section move/copy/swap carry wholly-contained chords with the arrangement.
Automatic accompaniment and deeper INTEL-01 consumers remain Tier 3 follow-ups.
Annotation edits are excluded from playback equality. Choosing Loop this chord
explicitly changes the playback loop.

Format 36 saves required `timeline.chords` objects with integer start/exclusive end,
root and quality. Runtime identities regenerate on load like sections/markers.
Strict validation rejects invalid types, roots, qualities, ranges, order, overlaps
or capacity. Versions through 35 load with an empty chord track, retaining their
existing sections. Older applications reject 36 rather than silently drop chords.

TimelineTests covers all roots/qualities, shared-context boundaries, limits,
identity/history equality and tempo/meter behavior. SessionProjectTests covers
canonical persistence, strict field/range rejection and legacy migration.
TimelineViewTests drives real root/quality/context menus, navigation, one-step
history, refusal/redo preservation and stale actions alongside existing UI suites.

## Manual acceptance (not yet run)

- Create a progression from successive loop ranges. Try all root and quality
  menus, adjacent short chords, gaps, scrolling/zoom and 100/150/200% DPI. Existing
  markers, ruler controls, sections, loops and clip rows must remain usable.
- Edit root/quality/range, Undo/Redo, delete and restore, save/reopen. Check chords
  keep their ticks across tempo and meter changes and protect Song end length.
- Navigate and loop a chord during playback. Annotation edits must not retune or
  play notes, stop transport or recreate plugins. Compare playback and WAV export
  before/after metadata-only edits; only explicit loop/navigation actions differ.
- Leave root/quality/create/range menus open, change the chord, loop or project,
  then complete them. Stale actions must leave the current target unchanged.
