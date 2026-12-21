# Session performance

The Session workspace is a grid for launching clips and scenes during a live performance or while you develop ideas. Each column is a track and each row is a scene. A clip in a cell can be a MIDI clip or an audio clip.

## Session overview

![The Session grid, with scene launch, capture, clip import and edit buttons.](screenshots/session.png)

- A **track** owns an instrument or audio source and its mixer routing.
- A **scene** is a row of cells across all tracks. Launching a scene launches every clip in that row.
- A project supports up to 32 tracks and 64 scenes (see Appendix C). A new project starts with a smaller grid. Add tracks and scenes when you need them.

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

## MIDI clip envelopes and audio note pitch

- **Edit velocity envelope...** and **Edit CC envelope...** in a MIDI clip's menu add envelope points that shape velocity or a MIDI controller while the clip plays. The CC envelope drives CC1 (modulation) unless you enter another controller number (0 to 119) in its dialog; on a Song clip, pick it from **Edit CC envelope** in the clip's menu. You can optionally repeat the envelope independently of the notes. Linked cells share the pattern and its envelopes. The change is one undo step. If a clip is placed in the Song, a CC envelope on that placement takes precedence over the clip's own.
- **Edit note pitch...** in an audio clip's menu finds the notes of a melody, lists each with its note name and time span, and gives each a slider of up to 12 semitones either way. **Apply** renders the moved notes into a new file in the next empty cell and keeps the original. Large moves have the artefacts of a simple pitch shifter, and polyphonic or noisy audio is detected poorly.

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
