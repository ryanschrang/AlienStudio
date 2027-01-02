# Session performance

The Session workspace is a grid for launching clips and scenes during a live performance or while you develop ideas. Each row is a track, with its controls at the left end, and each column is a scene, with its launch button at the top. A clip in a cell can be a MIDI clip or an audio clip.

## Session overview

![The Session grid, with scene launch, capture, clip import and edit buttons.](screenshots/session.png)

- A **track** owns an instrument or audio source and its mixer routing.
- A **scene** is a column of cells across all tracks. Launching a scene launches every clip in that column.
- A project holds up to 512 tracks and 128 scenes; how many tracks play in real time depends on the computer (see Appendix C). A new project starts with a smaller grid. Add tracks and scenes when you need them.

Right-click a clip, a track name or a scene name to open its context menu.

## Creating clips

- To create a MIDI clip, select an empty cell and click **Edit clip**. The Piano Roll opens.
- To create an audio clip, select an empty cell and click **Import audio**, or drag an audio file from the sample browser to the cell.

## Launching clips and scenes

1. Click a clip to launch it. Click it again, or launch another clip on the same track, to replace it.
2. Click a scene name to launch every clip in the scene.
3. Choose a **Launch quantization** value. With **Bar**, a launched clip starts at the beginning of the next bar, so every change stays in time.
4. Click **Stop all** to stop all clips.

> **Note:** A short delay between clicking a clip and hearing it is normal when launch quantization is on. The clip waits for the next quantization boundary.

## Follow actions and scene tempo

A follow action automatically launches something else after a clip or scene has played for a set time. Use follow actions to create evolving performances or to play scenes in sequence.

1. Open the scene settings.
2. Choose a follow action and its timing.
3. Optionally add an alternative action and set the probability for each action.
4. Launch the scene and listen to several transitions.

A scene can also set the project tempo when it launches. The scene tempo accepts fractional values, for example 92.5 BPM.

## Playlists on a track

A playlist is an alternative set of clips, MIDI or audio, for one track. Use playlists to try another idea without losing the first one.

1. Right-click the track name and choose **Playlists**, then **New playlist...**. The clips that were showing are kept in **Playlist 1**, and the new playlist starts empty.
2. To switch, open **Playlists** again and choose a name. The showing playlist has a tick.
3. **Rename this playlist...** renames the showing playlist. **Delete playlist** removes one of the others.

Each of these is one Undo step. A track can have up to 16 playlists. A playlist cannot keep a Channel Rack clip, so a track that has one cannot add or switch playlists until you clear it. A track whose Session clips are used in the Song cannot add or switch playlists.

To make a synth track change its notes with the chords of the Song, use **Follow the chord track** in the same menu (see Section 9.13).

## MIDI clip envelopes and audio note pitch

- **Edit velocity envelope...** and **Edit CC envelope...** in a MIDI clip's menu add envelope points that shape velocity or a MIDI controller while the clip plays. The CC envelope drives CC1 (modulation) unless you enter another controller number (0 to 119) in its dialog; on a Song clip, pick it from **Edit CC envelope** in the clip's menu. You can optionally repeat the envelope independently of the notes. Linked cells share the pattern and its envelopes. The change is one undo step. If a clip is placed in the Song, a CC envelope on that placement takes precedence over the clip's own.
- **Edit note pitch...** in an audio clip's menu finds the notes of a melody and lists each with its note name and time span. One slider moves the note by up to 12 semitones either way. A second slider sets the depth of its vibrato, from 0 (flat) to 200%. A third slider moves its formants (the colour of its vowel) by up to 12 semitones without changing its pitch.
- **Edit note timing...** lists the same notes. One slider moves a note up to one second earlier or later, and another makes it 50% to 200% as long. The place that a note leaves becomes silent.

Both dialogs work on one voice or one instrument at a time. Double-click a slider to reset it. **Apply** renders the result as a new clip in the next empty cell and keeps the original clip. The tone colour (the formants) of a voice stays in place when you change its pitch. Large moves can still sound unnatural, and chords or noisy audio are detected poorly.

### Cleaning up an audio clip

Two commands in an audio clip's menu remove unwanted sound. Each creates a new clip in the next empty cell, and one Undo removes it.

- **Clean sample** removes rumble, offset and quiet noise. Choose the preset that matches the recording: **Speech**, **Vocal**, **Field recording** or **Music (gentle)**. It does not remove steady hiss.
- **Denoise...** removes steady noise, such as hiss or hum, from a clip of up to two minutes.

To denoise a clip:

1. Find a stretch of the clip that contains only the noise, for example a pause before the sound starts.
2. Right-click the clip and choose **Denoise...**.
3. Enter where the noise starts and ends, in seconds, and an amount from 0 to 100 percent.
4. Click **Denoise** and compare the new clip with the original.

> **Tip:** Start with a moderate amount. Strong settings can make the remaining sound dull or watery.

> **Note:** Note editing and clean-up need audio that is loaded into memory. They are not available for a long file that streams from disk.

### The audio clip editor

The audio clip editor changes a part of a clip, or the whole clip. It works on a copy, so the original clip stays as it is.

1. Right-click an audio clip and choose **Edit audio...**.
2. Drag across the waveform to select a part. Without a selection, the edits apply to the whole clip.
3. Click an edit. **Undo edit** removes the last one.
4. Click **Save as new clip**. The result goes to the next empty cell of the track.

| Edit | Result |
| --- | --- |
| **Cut** | Removes the selection and joins what is left. It needs a selection. |
| **Fade in**, **Fade out** | Fades the selection in from silence, or out to silence |
| **Apply gain** | Changes the level by the amount on the slider, up to 24 dB either way |
| **Reverse** | Plays the selection backwards |
| **Normalise** | Sets the highest peak of the selection to -1 dBFS |

Turn the mouse wheel to zoom, and hold `Shift` while you turn it to scroll.

To work on certain frequencies only, click **Spectrogram**. The display then shows time from left to right and frequency from bottom to top. Drag a box around a sound, such as a cough or a whistle, and click **Lower box 12 dB** or **Remove box**.

> **Note:** The editor opens clips of up to two minutes that are loaded into memory. It does not play the audio. Save the result as a new clip to hear it.

## Capturing and recording a performance

- **Capture scene** stores the combination of clips that is currently playing as a new scene.
- **Capture linked** captures the playing clips as linked copies of the originals.
- **Record to Song** records your Session performance into the Song arrangement, where you can edit it further.

To record new clips, arm a track and record into an empty cell. Loop recording, fixed-length recording and overdub workflows let you record several passes. Confirm the destination, the length and the arm state before you start.

## Track notes and colours

- **Track notes:** Open a track's menu to enter a note of up to 2,000 characters, for example lyrics or recording details. A dot marks a track that has a note. Hover over it to read the note.
- **Colour tracks by name:** In the track menu, this command colours tracks by common words in their names, such as *kick*, *snare*, *bass*, *vocal* and *synth*. An optional setting also colours a track when you rename it, as long as it still has its default colour. Press `Ctrl+Z` to restore the earlier colours.

## Launching clips from hardware

To launch clips from a pad controller:

1. Open the **Pad Bank** and select **Session clips** mode.
2. Choose the target track and bank, or click **Use selected clip** to start at the selected cell.
3. If your controller's layout differs from the default, use **MIDI Learn** to map its pads.

A hardware pad launches a clip in the same way as the corresponding virtual pad, including launch quantization. Launchpad X and Ableton Push 2 have dedicated control surface profiles. APC Mini MK2 and Launchpad layouts are included in the starter Pad Bank mappings. See Chapter 11.
