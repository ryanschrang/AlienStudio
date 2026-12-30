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
- To keep a marker at the same moment when you change the tempo, open its menu and choose **Lock to timecode** (see Section 9.11).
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

### The tempo lane

The tempo lane shows the tempo of the whole song as a line below the tracks. Click **Tempo** below the timeline to show or hide it.

![The tempo lane below the tracks, with tempo changes at bars 5, 7 and 9. The ruler shows the same changes.](screenshots/tempo-lane.png)

| Action | How to do it |
| --- | --- |
| Add a tempo change | Click in the lane. The height sets the tempo. |
| Move a change or set its tempo | Drag its point |
| Remove a change | Right-click its point |
| Draw a series of changes | `Shift`-drag across the lane. Each grid step gets its own change. |
| Set the project tempo | Drag the point at the start of the song up or down |

New points snap to the grid and to whole BPM values. Hold `Alt` to place a point exactly and to use two decimals. Each action is one undo step.

The line moves in steps because the tempo stays the same until the next change.

## Automation

Automation changes a parameter over time, for example a filter cutoff, a send level or a fader.

1. Open **Automation** and choose what to automate: a track, the Master, a return, a bus or a Channel Rack channel.
2. Choose a parameter lane. Tracks, returns, buses and Channel Rack channels have **Volume**, **Pan** and **Mute** lanes. The Master has volume and mute lanes. Each plugin in a rack has a **Bypass** lane.
3. Draw points in the lane. Select an interpolation to set the shape between points.
4. Play the song and listen to the change.

A track that plays the built-in synth also has lanes for the synth's cutoff, resonance, filter envelope, drive, bit crush and chorus, when its sound uses them.

Mute and bypass lanes have only two values, on and off, so the line between their points is always a step.

### Recording automation

To record the movement of a fader or control instead of drawing it:

1. Choose the lane and set its write mode.
2. Play the song and move the control. For a volume or pan lane, use the fader or pan control in the Mixer or the Channel Rack. The mute lane of the Master can only be drawn.
3. Stop playback. The recorded movement is one undo step.

| Mode | What it records |
| --- | --- |
| **Write** | Replaces the automation for as long as the song plays |
| **Latch** | Starts when you move the control and continues until you stop |
| **Touch** | Records only while you hold the control |
| **Off** | Nothing. The lane plays back. |

### Automation tools

The **Tools** menu transforms the loop range, or the whole lane when the loop is off:

- **Flip upside down** inverts the values.
- **Reverse** plays the automation backwards in time.
- **Tilt** adds a gradual rise or fall across the range.
- **Time skew** moves the points earlier or later inside the range without moving its ends.
- **Thin out points** removes points that hardly change the shape.
- **Scale or compress** makes the movement larger or smaller.
- **Stamp an LFO (needs a loop)** draws a repeating wave across the loop.

When **Automation follows clips** is on, automation moves with clips when you move them.

### Automation clips

To reuse automation, set a loop range and choose **Save range as automation clip...**. Insert it elsewhere with **Stamp automation clip**.

A linked stamp stays connected to its clip. Insert one with **Stamp linked automation clip**. To change every linked copy at once, edit the points of one copy and choose **Update linked clip from this range**. **Unlink stamps on this lane** keeps the points but ends the connection. Linked stamps work on track and plugin lanes, not on macro or MIDI effect lanes.

## Takes, playlists and comping

When you record several passes over the same range, each pass becomes a take. Takes are shown in take lanes below the track. Select the best parts of each take to build a single composite performance, called a comp.

Track playlists store complete alternative versions of a track. Switch playlists to compare arrangements or performances without losing any of them.

## Audio editing tools

### Warping and tempo matching

To make an audio loop follow the project tempo, first set the loop's original tempo. Then warp it in the Song workspace, or render a tempo-matched copy in **Audio lab** with **Render tempo match**. Warp markers fix points in the audio to positions on the grid. Always check the result by listening. Detected tempos and transients are estimates.

### Live Stretch and Live Re-Pitch

In the menu of an audio clip, open **Warp mode** to choose how the clip follows the tempo:

- **Live Re-Pitch** speeds the clip up or slows it down by resampling, so its pitch changes with the tempo.
- **Live Stretch: Tones** stretches the clip in real time and keeps its pitch. It suits melodic and full-mix material.
- **Live Stretch: Beats** does the same but keeps attacks sharp. Use it for drums and percussion.
- **Live Stretch: Texture** gives a smoother result for pads and ambience.
- **Pitch-preserving** renders the stretched audio in advance.

The Live Stretch modes follow tempo changes and marker edits as you make them, and there is no cache to prepare. They also work on reversed, transposed and detuned clips. Live Re-Pitch and the Live Stretch modes both work on long files that stream from disk. A track plays one stretched region at a time. Listen to the result on your own material, and watch the CPU meter in a full arrangement.

### Looping and reversing audio

In the menu of an audio clip, choose **Loop source** to repeat the audio for as long as the clip lasts. It repeats from the point where the clip starts in its file to the end of the file. Choose **Reverse** to play the audio backwards. You can use both together, and both work on long files that stream from disk. The file itself doesn't change.

### Quantizing audio

In the menu of a warped audio clip, choose **Quantize audio to grid (from transients)**. Alien Studio detects the transients and moves warp markers toward the nearest grid lines. The original file and the clip boundaries do not change, and the operation is one undo step.

### Applying a groove to audio

A warped audio clip can take its feel from the Groove Pool.

1. Right-click the clip and open **Groove audio (from transients)**.
2. Set **Strength** to choose how far the transients move toward the groove, and **Humanize** to add a small random shift.
3. Choose a groove.

The original file does not change, and one Undo restores the earlier timing.

### Splitting stereo to mono

Select a stereo audio clip and choose **Split stereo into two mono tracks** from its menu. Alien Studio places the left and right channels on two new mono tracks, panned hard left and hard right, and mutes the original clip. Effects and automation are not copied to the new tracks. Listen to the result before you delete the original.

### More audio tools

- **REX import** loads sliced REX loops.
- **Audio to MIDI** and **Detect chords** create notes, and chords on the chord track, from audio. Check and correct the generated notes.
- **Separate audio into stems...** (and **File › Add stems from a folder...**) ask where to put the four stem tracks. Choose **At the cursor** (offered when the cursor is past bar 1) or **At the start**. If a Song clip plays the separated file from its first sample, untrimmed, unwarped and untransposed, you can also choose **Under the original clip**, which puts the stems at that clip's start and mutes the clip, or **Replace the original clip**, which deletes the clip instead. Each choice is one undo step. **Separate audio into stems...** splits a mix into drums, bass, vocals and other parts. This feature needs a separate, user-supplied ONNX model and runtime.
- **Separate time selection into stems...** processes only a part of the song. `Shift`-drag across the ruler to select a time range, then right-click the ruler and choose the command. Choose **At the selected range** to place the stems exactly under that part.

## Chord suggestions

The chord track can suggest chords that fit your song. Right-click it to open its menu:

- **Suggest next chord** lists chords that can follow the earlier chords.
- **Suggest a replacement** lists chords that can take the place of the chord you clicked.

Each suggestion shows a short reason. The suggestions use the key of the project and are worked out on your computer.

### The chord assistant

**Tools › Chord assistant...** gives you three chord progressions as soon as it opens. They are worked out on your computer from built-in music rules, so you need no account and nothing is sent anywhere.

- **Safe** uses plain chords from the key of your song.
- **Colour** uses richer chords from the same key.
- **Bold** adds at least one chord from outside the key, for surprise.

To use them:

1. Pick a **Part**, a **Mood** and a **Length** if you like. The rows change to suit. A chorus tends to start on the home chord, and a verse tends to end on a chord that leads onward.
2. Choose where the chords go in **Start**: the Song loop, after the last chord, or a section.
3. Choose the track to hear them on in **Hear on**. The list leaves out drum tracks and frozen tracks.
4. Click a chord to hear it, or click **Play** to hear the whole row. The window makes no sound while the song is playing.
5. Click **Add to song** on the row you want. It goes on the chord track and replaces any chords in its way. One Undo removes it.

Your song does not change until you click **Add to song**.

To shape a row, click a chord and read the line below the rows. It says why the chord is there and how many of the melody's notes it holds. Then:

- Click **Lock** to keep the chord.
- Click **Swap** to choose another chord for that bar. A swapped chord is locked.
- Click **More ideas** to write new chords everywhere except the locked ones.

The rows use the project key. If you have not set one, the key is read from the chord track, or from the notes in your clips. The top of the window shows which key is used. Muted clips and drum tracks are ignored.

> **Note:** The window plays each chord close to the one before, as a keyboard player would. **Create MIDI clip** on a chord uses its plain form, so that clip can sound a little different.

#### Ask an online AI

An online AI service can add a fourth row. This is optional and off by default. Set it up once under **Settings**:

1. Turn on **Use an online assistant**.
2. Choose the **Service**. Make a key on that provider's website. A key is like a password for your account there, and the provider can charge you for each request.
3. Paste the key and click **Save key**. The key is stored in Windows Credential Manager, never in a project. For OpenAI, also type a **Model** name.

Then click **Ask online AI**. The answer appears as the **Online** row, and you can hear it, lock its chords, swap them and add it like the others. If you ask again, its locked chords stay.

> **Note:** Click **What gets shared** to see the details sent: your choices, your locked online chords, the song's tempo, time signature, key and chord track, and the names of the notes played in each bar you are asking about. Fixed instructions are also sent so the reply can be read as chords. No audio, file names or track names are sent, and nothing is sent until you click **Ask online AI**.

## Session players

**Tools › Session players...** opens a window with a drummer, a bassist and a keyboard player. Each one writes a MIDI part that follows your song: its bars and time signature, its sections and the chords on the chord track. The parts are made on your computer, and nothing is sent anywhere.

1. For bass or keys, put some chords on the chord track first. Drums need none.
2. Choose the **Player** and the **Style**: Pop, Rock, Hip-hop, House, Jazz or Ballad.
3. In **Play in**, choose the song loop, the whole song or one section.
4. In **Track**, choose **A new track**, or a track that is empty in that range. A new track gets a sound that suits the style. A new drum track gets a drum kit. An empty synth track you choose for the drummer also becomes a drum kit. A synth track that has other clips is refused for drums, because the drum hits would play as notes. The reverse is true for the bassist and the keys player: an empty drum kit track you choose for them switches to their synth sound (the pads keep their samples), so the part plays as notes. A drum kit track is refused for them if it has other clips, or if the switch would throw away a synth patch of your own.
5. To make the part strike where another track's notes start, choose that track in **Follow**. Leave it on **The chord track only** otherwise.
6. Click **Add to Song**. Change the settings if you like, then click **Another take** to replace that part with a different performance.

| Control | What it does |
| --- | --- |
| **Busyness** | Adds more of the optional notes, such as extra kicks, ghost notes and passing notes. |
| **Loudness** | Sets how hard the player plays. |
| **Swing** | Delays every second eighth note, or sixteenth note in Hip-hop and House. 100% is a full triplet swing. Each style starts at its usual value. |
| **Drum fills** | Plays a fill in the last beat of every 2, 4 or 8 bars, and before each new section. |

Bass and keys rest where there is no chord. The results are ordinary MIDI clips, so you can edit them in the Piano Roll. Each click is one Undo step.

A bass or keys part keeps up with your chords while **Keep following the chords** is on, as it is to begin with. When you edit a chord on the chord track, the part is rewritten to fit, in the same Undo step. This stops for a part once you edit its clips by hand, so your own changes are never overwritten. Then click **Another take** to follow new chords.

> **Note:** Only chord edits rewrite a part. Moving a section, changing the time signature or editing the track a player follows does not. A part that follows another track keeps that track's timing, so **Swing** does not apply to it.

> **Note:** On a track of your own, the drummer uses the General MIDI drum notes. In a drum kit these are pads 1 (kick), 3 (snare), 7 (closed hat) and 11 (open hat), and so on.

## Exporting the song

1. Enable **Song mode** and listen through the complete song.
2. Check mute, solo, levels and routing.
3. Choose **File › Export song...**, or **File › Export loop...** to export only the loop range.
4. In the export dialog, set the following options:

| Option | Choices |
| --- | --- |
| Range | **From bar** and **To bar (included)** |
| Lossless format | WAV, FLAC or AIFF |
| Deliverables | The lossless file only, or with Ogg Vorbis, MP3 and M4A (AAC) copies |
| Bit depth | 16-bit, 24-bit or, for WAV, 32-bit floating point |
| Sample rate | 44.1, 48, 88.2 or 96 kHz |
| Dither | On or off, for integer bit depths |
| Normalize | Off, a -1 dBTP true peak, or a loudness of -14, -16, -18 or -23 LUFS |
| Channels | **Stereo**, **Mono** or **Split mono (left and right files)** |
| MP3 bit rate | 320, 256, 192 or 128 kbps, or a variable rate: V0 (best), V2 or V4 |
| Tempo tag | None, or the project tempo in MP3 and M4A copies |
| Render | **Offline (faster than real time)** or **Real time (plays through the audio device)** |
| Tags | Optional **Title**, **Artist**, **Album** and **Copyright** |

5. Click **Choose destination...** and choose the file or the parent folder. The export starts.

A loudness target turns the whole song up or down by one amount. It never takes the true peak above -1 dBTP, and nothing is limited. If the peak limit stops the song short of the target, the export message says which loudness it reached. To get closer, use a limiter on the Master (see Chapter 12).

An audio clip or frozen track whose sample rate differs from the export rate is converted with a band-limited filter, so content that the export rate cannot hold is removed and does not fold back as false tones. The same conversion is used when you play the song on an audio device at another rate.

When you add compressed copies, Alien Studio renders the song once and writes all files together into a new export folder. M4A is encoded at 256 kbps stereo or 128 kbps mono. **Split mono** cannot be combined with tags or compressed copies. Ogg Vorbis copies do not carry the copyright tag.

> **Note:** MP3 and M4A export need a separate FFmpeg executable with MP3 and AAC encoding. Alien Studio looks for FFmpeg on the system path, or asks you to select the executable.

### Exporting stems

The export menu in Song exports each track and return as a separate file. Choose **Track and return stems** for the whole song, the loop range or a section. In the **Export stems** dialog, choose whether to add compressed copies, then choose a folder. Each stem is a 24-bit WAV file at the sample rate that the project last used in **Export song** (48 kHz if you have not chosen one). To change it, export the song once with the rate that you want. A frozen track keeps the rate that was chosen when you froze it. After you change the rate, unfreeze the track and freeze it again.

To change how exported files and folders are named, see Section 14.7.

### Render behaviour

A cancelled or failed export leaves existing files and folders unchanged. Stems, freezes and consolidation render offline. Realtime export records the song through the audio device, which is useful when the song uses external hardware.

## Timecode and video

You can write music to a picture. The ruler can show SMPTE timecode, markers can stay at a fixed time, and a video can play in step with the song. Right-click the ruler and open **Timecode and video** to find these commands.

### Scoring to a video

1. Choose **Load video...** and select an `.mp4`, `.mov` or `.m4v` file, or drag the file to the timeline. The **Video** window opens and stays in front of the other windows.
2. To move the start of the video, place the cursor and choose **Start the video at the cursor**.
3. Choose **Frame rate** and select the rate of the video: 23.976, 24, 25, 29.97, 29.97 drop, 30 or 60 fps.
4. If the picture does not start at zero, choose **Start timecode...** and enter the timecode of the start of the song, for example `01:00:00:00`.
5. Play the song. The window follows playback, or the cursor while playback is stopped.

**Show timecode on the ruler** switches between timecode and bar numbers. If you close the window, choose **Show video window** to open it again. **Remove video** removes the video from the project but does not delete the file.

The project stores the location of the video, not a copy of it. **Save portable copy...** includes the video file. If you move the file, choose **Relink missing video...**.

### Hit points

A hit point is a marker that keeps its time when the tempo changes. Use it for a moment in the picture that the music must meet.

- To add one, right-click the ruler at the right position and choose **Add hit point here**.
- To lock or unlock an existing marker, choose **Lock to timecode** in its menu. A locked marker has a white edge.

### Exporting the video with your mix

Choose **Export video with the mix...** and enter a file name. Alien Studio renders the song and writes a new MP4 file with the original picture and your mix as AAC audio. The picture is copied without a change in quality, so the video must be in H.264 or H.265 format. You cannot export over the original file.
