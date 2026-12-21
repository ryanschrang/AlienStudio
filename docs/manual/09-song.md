# Song arrangement

The Song workspace is a linear timeline for arranging a complete piece of music. You place Channel Rack patterns, Session clips and audio on track lanes, then add tempo changes, automation and markers. When the arrangement is finished, you export it as an audio file.

## Song overview

![The Song workspace, with the ruler, markers, loop range, track lanes and the placement browser.](screenshots/song.png)

The Song workspace contains:

- The **ruler**, which shows bars and beats, the loop range and markers.
- The **track lanes**, which hold the placed clips, and their track headers.
- The **placement browser** on the right, which lists the patterns and clips that you can place.

Enable **Song mode** to make **Play** play the arrangement from any workspace. With **Follow** on, the view scrolls with the playback position.

| View control | Function |
| --- | --- |
| **Snap** | Sets the grid for placing and moving clips |
| `Ctrl` + mouse wheel, or `+` / `-` | Zooms in and out |
| `Ctrl+0`, or **Fit** | Shows the whole song |
| **Height** | Sets the height of the track rows. Click to cycle through Small, Normal and Large. |

## Placing patterns and clips

1. Select a Channel Rack pattern or a Session clip in the placement browser.
2. Drag it to a lane, or double-click a lane to place the selected item at that position.
3. Place it again to repeat it, or drag the right edge of a placed pattern to extend it.

## Editing clips

| Action | How to do it |
| --- | --- |
| Move a clip | Drag it |
| Resize a clip | Drag its left or right edge |
| Slip the audio inside a clip | `Alt`-drag the audio clip |
| Stretch an audio clip | `Shift`-drag the right edge |
| Fade in or out | Drag a top corner of the clip |
| Split at the cursor | `S` |
| Mute or unmute | `M` |
| Loop the clip | `L` |
| Delete | `Delete` or `Backspace` |
| Consolidate | Select clips or a time range and press `Ctrl+J` |
| Play or stop | `Space` |

> **Tip:** Edits in the Song workspace never change your original audio files. Press `Ctrl+Z` to compare an edit with the previous version.

## Markers, sections and notes

- Press `K` to add a marker at the cursor. Markers name important positions, such as *Verse* or *Chorus*.
- Use sections to jump to, loop or zoom to a part of the song. Press `Ctrl+Shift+Left` or `Ctrl+Shift+Right` to jump between section starts.
- To add a text note to a marker, open the marker's menu and choose **Note...**. A dot shows that a marker has a note.
- To add a note to a track, open the track header menu. Notes can be up to 2,000 characters and are saved with the project.
- To see every note at once, right-click the ruler or marker strip and open **Notes (n)**. It lists the track notes first, then the marker notes by position. Choose one to open it for editing.

## Tempo and tempo ramps

The tempo track stores tempo changes over the course of the song. To add a single tempo change, right-click the ruler and choose **Add tempo change here...**. To change the tempo gradually:

1. Place the cursor where the tempo change should start.
2. Right-click the ruler at the position where the change should end.
3. Choose **Ramp tempo from the cursor to here**, then select a curve: **Straight**, **Ease in**, **Ease out** or **S-curve**.
4. Enter the tempo at the end of the ramp.

You can also draw a ramp on the ruler. Hold **Ctrl** (**Cmd** on macOS) and drag from where the tempo change should start to where it should end. Drag up to finish faster or down to finish slower, one BPM for each pixel. The ruler shows the start and end tempo while you drag. Hold **Alt** to draw without snapping, and press **Esc** to give up the drag. A drawn ramp is straight; for a curve, use the menu.

Each ramp is a single edit that you can undo.

## Automation

Automation changes a parameter over time, for example a filter cutoff, a send level or a fader.

1. Open **Automation** and choose a parameter lane.
2. Draw points in the lane. Select an interpolation to set the shape between points.
3. Play the song and listen to the change.

When **Automation follows clips** is on, automation moves with clips when you move them.

The automation tools transform a loop range or a whole lane:

- **Flip upside down** inverts the values.
- **Reverse** plays the automation backwards in time.
- **Tilt** adds a gradual rise or fall across the range.

To reuse automation, select a range and choose **Save range as automation clip...**.

## Takes, playlists and comping

When you record several passes over the same range, each pass becomes a take. Takes are shown in take lanes below the track. Select the best parts of each take to build a single composite performance, called a comp.

Track playlists store complete alternative versions of a track. Switch playlists to compare arrangements or performances without losing any of them.

## Audio editing tools

### Warping and tempo matching

To make an audio loop follow the project tempo, first set the loop's original tempo. Then warp it in the Song workspace, or render a tempo-matched copy in **Audio lab** with **Render tempo match**. Warp markers fix points in the audio to positions on the grid. Always check the result by listening. Detected tempos and transients are estimates.

### Live Stretch and Live Re-Pitch

In the menu of an audio clip, open **Warp mode** to choose how the clip follows the tempo:

- **Live Re-Pitch** speeds the clip up or slows it down by resampling, so its pitch changes with the tempo.
- **Live Stretch (keeps pitch, follows tempo live)** stretches the clip in real time and keeps its pitch. It follows tempo changes and marker edits as you make them, and there is no cache to prepare.

Both modes need decoded audio, so they are not available for a long file that streams from disk. Live Stretch is also not available for a reversed or transposed clip; such a clip uses its cached warp. A track plays one stretched region at a time. Listen to the result on your own material, and watch the CPU meter in a full arrangement.

### Quantizing audio

In the menu of a warped audio clip, choose **Quantize audio to grid (from transients)**. Alien Studio detects the transients and moves warp markers toward the nearest grid lines. The original file and the clip boundaries do not change, and the operation is one undo step.

### Splitting stereo to mono

Select a stereo audio clip and choose **Split stereo into two mono tracks** from its menu. Alien Studio places the left and right channels on two new mono tracks, panned hard left and hard right, and mutes the original clip. Effects and automation are not copied to the new tracks. Listen to the result before you delete the original.

### More audio tools

- **REX import** loads sliced REX loops.
- **Audio to MIDI** and **Detect chords** create notes, and chords on the chord track, from audio. Check and correct the generated notes.
- **Separate audio into stems...** (and **File › Add stems from a folder...**) ask where to put the four stem tracks. Choose **At the cursor** (offered when the cursor is past bar 1) or **At the start**. If a Song clip plays the separated file from its first sample, untrimmed, unwarped and untransposed, you can also choose **Under the original clip**, which puts the stems at that clip's start and mutes the clip, as one undo step. **Separate audio into stems...** splits a mix into drums, bass, vocals and other parts. This feature needs a separate, user-supplied ONNX model and runtime.

## Exporting the song

1. Enable **Song mode** and listen through the complete song.
2. Check mute, solo, levels and routing.
3. Choose **File › Export song...**, or **File › Export loop...** to export only the loop range.
4. In the export dialog, set the following options:

| Option | Choices |
| --- | --- |
| Range | The selected bar range |
| Format | WAV, FLAC or AIFF, optionally with Ogg Vorbis, MP3 and M4A (AAC) copies |
| Bit depth | 16-bit, 24-bit or 32-bit floating point |
| Sample rate | 44.1, 48, 88.2 or 96 kHz |
| Dither | On or off, for integer bit depths |
| Normalize | Off, a -1 dBTP true peak, or a loudness of -14, -16, -18 or -23 LUFS |
| Channels | Stereo or **Mono** |
| Tags | Optional **Title** and **Artist** |

5. Choose the file or the parent folder and start the export.

A loudness target turns the whole song up or down by one amount. It never takes the true peak above -1 dBTP, and nothing is limited. If the peak limit stops the song short of the target, the export message says which loudness it reached. To get closer, use a limiter on the Master (see Chapter 12).

When you add compressed copies, Alien Studio renders the song once and writes all files together into a new export folder. MP3 is encoded at 320 kbps and M4A at 256 kbps stereo or 128 kbps mono.

> **Note:** MP3 and M4A export need a separate FFmpeg executable with MP3 and AAC encoding. Alien Studio looks for FFmpeg on the system path, or asks you to select the executable.

A cancelled or failed export leaves existing files and folders unchanged. Stems, freezes and consolidation render offline. Realtime export records the song through the audio device, which is useful when the song uses external hardware.
