# Song arrangement sections (T2-04 / CHORD-01, format 35)

The Song has a **Sections** strip below its bar ruler. Sections are named,
coloured annotations over musical tick ranges, separate from point markers.
Up to 64 sections can exist; they may touch but cannot overlap. Each range must
fit inside the song and be at least one sixteenth long. Names are trimmed and
bounded to 32 UTF-8 bytes, matching the point-marker name limit.

Set the loop range, then right-click empty space in the Sections strip and choose
**Create section from loop**. It starts with a numbered name. Right-click a section
to rename, colour or delete it, or choose **Use current loop as section range**
to change its boundaries. Existing clips and point markers stay untouched.
Clicking a section seeks to its start. **Loop this section** sets and enables
that exact loop range as one undoable edit; **Go to section start** only seeks.
Other section edits each have one Undo/Redo step. Busy edits refuse and stale
menus/rename dialogs cannot change a replaced project or changed section.

Choose **Create progression MIDI on** from a section's menu to turn its
overlapping chords into one editable Song clip. Notes stop at the section
boundaries, and gaps remain silent. The clip spans the full section, uses the
Piano Roll voicings rooted at MIDI 60 plus each pitch class, and takes one Undo
to remove. Choose an empty range on a track. Sections longer than 256 sixteenth
notes exceed the clip limit.

Sections keep musical ticks across tempo and meter changes. They prevent the
song from being shortened past their ends. Metadata changes do not retime clips
or affect playback; setting the playback loop remains a separate action.

**Move section, clips and chords to playhead** (issue #309, command
`MoveSongSection`, no format change) makes the play position the section's new
start and shifts the section and every clip and chord wholly inside it by the
same distance, in one Undo step. Lanes, clip lengths, sources, groups and the
gaps between clips are kept. Tempo and time signature changes, markers,
automation, recorded takes and the loop stay at their Song positions; the menu
item says so. It is refused, with the reason shown, when a clip or chord crosses
a section edge, a clip inside is grouped with one outside, the destination is
outside the song, on another section or on clips or chords outside the section,
a track holding one of the clips is frozen, or the project is busy or recording.

**Copy section, clips and chords to playhead** (T2-04, command `CopySongSection`,
no format change) keeps the section and adds a copy of it, with the same name
and colour, starting at the play position, holding copies of the clips and
chords wholly inside it in one Undo step. Copied MIDI placements and rack
patterns play the same notes as the originals, as Copy does; tempo, markers and
automation are not copied. It has the move's refusals, plus a copy that would
overlap its own section or exceed chord capacity.

**Swap with previous section** and **Swap with next section** (T2-04, command
`SwapSongSections`, no format change) reorder the arrangement in one Undo step:
the two sections trade places, each with the clips and chords wholly inside it,
and what lay between them stays between them. Tempo, markers and automation stay
at their Song positions, as for a move; the same refusals apply, and grouped
clips that the swap would pull apart are refused.
The separate chord-track foundation is documented in SONG_CHORD_TRACK.md.
CHORD-01 foundation is complete in code; Windows listening and DPI checks remain.

Project format 35 adds a required `timeline.sections` array of objects with
integer `start`/exclusive `end`, string `name` and byte `colour`. Runtime identities
are regenerated on load like marker identities. Invalid types, ranges, overlaps,
names, ordering or capacity refuse the entire file. Version 34 and earlier load
with no sections. Older applications reject version 35 rather than drop sections.

TimelineTests covers bounds/overlap, capacity, equality, length and tempo/meter
behavior. SessionProjectTests covers canonical persistence and strict migration.
TimelineViewTests drives actual context menus, navigation, scope guards and history
alongside the existing marker/loop/layout suites.

## Manual acceptance (not yet run)

- At 100/150/200% DPI, check the new strip, clipped labels, short adjacent sections,
  zoom/scroll and interactions near the header. Existing markers, loop handles,
  tempo/meter ruler controls and clip rows should retain usable hit targets.
- Create Intro/Verse/Chorus sections from different loop ranges. Rename, colour,
  resize through the current loop and delete them. Test single-step Undo/Redo,
  save/reopen, blank names, overlap refusal and the 64-section bound.
- Click a section during playback and choose Loop this section. Check seek and
  loop boundaries with MIDI and audio at different tempos/meters. Metadata edits
  should not interrupt playback or recreate plugins. Compare Song WAV export
  with the same loop before adding annotation-only sections.
- Leave a section menu or rename dialog open, change its section/project, then
  complete it: the old action must leave the new target untouched.
- Fill a section with MIDI, audio and rack-pattern clips, put the play position
  elsewhere and choose Move section, clips and chords to playhead. Check each clip's
  lane, spacing and sound at the new place, Undo/Redo and save/reopen. Try a
  move of less than the section's length, a clip across a section edge, a
  destination with clips in the way and a frozen track; each refusal should say
  why and leave the Song as it was.
