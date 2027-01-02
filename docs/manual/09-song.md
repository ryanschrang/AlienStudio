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

### Muting and soloing tracks

Each track header has an **M** (mute) and an **S** (solo) button, the same two controls as the track's strip in the [Mixer](12-mixer.md). For example, click **M** on the **Vocals** track to hear the other stems without it. The header and the Mixer always show the same state, also after a change from a MIDI controller or OSC, and **Undo** reverses a click.

On the row of a closed track folder, **M** and **S** act on every track in the folder. Pattern lanes have no buttons; mute a clip or use the Channel Rack.

## Placing patterns and clips

1. Select a Channel Rack pattern or a Session clip in the placement browser.
2. Drag it to a lane, or double-click a lane to place the selected item at that position.
3. Place it again to repeat it, or drag the right edge of a placed pattern to extend it.

You can also drag a MIDI file from Explorer onto a track lane. Its notes become a clip that starts where you drop it (a file longer than 16 bars becomes several clips). The drop needs free room on the lane, and the file's tempo is not used.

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
- To keep a marker at the same moment when you change the tempo, open its menu and choose **Lock to timecode** (see Section 9.15).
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

### Live warp modes

In the menu of an audio clip, open **Warp mode** to choose how the clip follows the tempo:

- **Live Re-Pitch** speeds the clip up or slows it down by resampling, so its pitch changes with the tempo.
- **Live Stretch: Tones** stretches the clip in real time and keeps its pitch. It suits melodies and single instruments.
- **Live Stretch: Beats** does the same but keeps attacks sharp. Use it for drums and percussion.
- **Live Stretch: Texture** gives a smoother result for pads and ambience.
- **Live Stretch: Complex** is for full mixes and voices. It takes more processing power than the others. When you transpose the clip, voices keep their natural colour.
- **Live Slices** cuts the clip into sixteenth notes. Each plays at the clip's own speed from its start, so every attack stays as it was recorded. Slower than the original, the second half of a slice plays back and forth until the next one starts. Use it for drums whose hits fall on sixteenth notes.
- **Live Cycles** rebuilds the sound from overlapping grains of about 40 milliseconds, like the time stretch of a hardware sampler. The further the tempo is from the original, the more you hear its grain. Use it as an effect.
- **Pitch-preserving** renders the stretched audio in advance.

The live modes follow tempo changes and marker edits as you make them, and there is no cache to prepare. They work on reversed clips and on long files that stream from disk. The Live Stretch, Slices and Cycles modes also apply a clip's transpose and detune. A track plays one Live Stretch region at a time. Listen to the result on your own material, and watch the CPU meter in a full arrangement.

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

### Separating a song into stems

Stem separation splits a mix into four parts: drums, bass, vocals and everything else. Right-click a Song audio clip and choose **Separate stems into tracks**. Alien Studio adds four tracks, named after the clip's track, each with one stem lined up with the clip, and mutes the original. One Undo removes all four and unmutes it. The new clips keep the original clip's trim, warp, transpose, fades and envelopes. The stem files are written to the project's takes folder.

The first time, Alien Studio asks before it downloads the separation model (about 890 MB, from huggingface.co). A stopped download carries on where it left off. The download is checked before it is used, and it is needed only once. Your audio is processed on your computer and is not sent anywhere. Separating needs several gigabytes of free memory. A graphics card is used when it can be; otherwise the processor does the work, which can take far longer than the song. As a guide, a three-minute song took about five minutes on a recent laptop graphics chip, and can take well over an hour on the processor alone. **Cancel export** stops the download or the separation. Up to 30 minutes of audio can be separated at a time.

Separation is an estimate. Expect some bleed between the parts. The four stems played together are close to the original but not exactly equal to it. This feature is in the 64-bit Windows version.

A clip with pitch edits in the audio editor must be bounced first.

### More audio tools

- **REX import** loads sliced REX loops.
- **Audio to MIDI** and **Detect chords** create notes, and chords on the chord track, from audio. Check and correct the generated notes.
- **Separate audio into stems...** (and **File › Add stems from a folder...**) ask where to put the four stem tracks. Choose **At the cursor** (offered when the cursor is past bar 1) or **At the start**. If a Song clip plays the separated file from its first sample, untrimmed, unwarped and untransposed, you can also choose **Under the original clip**, which puts the stems at that clip's start and mutes the clip, or **Replace the original clip**, which deletes the clip instead. Each choice is one undo step. **Separate audio into stems...** asks for an audio file and a folder, and writes four WAV files into it (see *Separating a song into stems* below).
- **Separate time selection into stems...** processes only a part of the song. `Shift`-drag across the ruler to select a time range, then right-click the ruler and choose the command. Choose **At the selected range** to place the stems exactly under that part.

## The chord track

The chord track is the row marked **CHORDS** above the track lanes. It holds the harmony of the song: one block for each chord, with its name. The blocks make no sound of their own. They tell other parts of Alien Studio which chord is meant at each moment: the chord assistant, the session players, the bass line tool in the Piano Roll (see Section 6.4) and tracks that follow the chords (see Section 9.13).

![A verse and a chorus in the Song. The CHORDS row at the top names each chord, and the drums, bass and keys below follow it.](screenshots/chord-track.png)

There are several ways to fill it:

- Let the chord assistant write a progression (see Section 9.10).
- Set a loop range, right-click an empty part of the chord track and choose **Create C Major chord from loop**. The name shows the root of the project key. The new chord is always major, so set the right chord next with **Root** and **Quality**.
- Right-click a MIDI clip and choose **Detect chords into the chord track**, or an audio clip and choose **Detect chords from the audio into the chord track**.
- Make a whole backing from an audio loop (see Section 9.13).

> **Note:** Detection names the fifteen simpler chords, up to 7ths. It is an estimate: a bar that names no chord clearly is left empty. Compare the result with what you hear.

### The menu of a chord

Right-click a chord to open its menu:

| Command | Function |
| --- | --- |
| **Suggest next chord** | Lists up to six chords that can follow, each with a short reason |
| **Suggest a replacement** | Lists up to eight chords that can take this chord's place |
| **Root**, **Quality** | Change the chord. There are 29 qualities, from major and minor to 13ths and altered 7ths (see Section 6.8). |
| **Voicing and bass note...** | Sets how the chord is played |
| **Create MIDI clip on** | Writes the chord as held notes on the track that you choose |
| **Create arpeggio MIDI on** | Writes the notes one after another. There are also descending and up-down versions. |
| **Create bass line MIDI on**, **Create octave bass MIDI on** | Write a bass part for the chord |
| **Create chord pulses MIDI on** | Writes the chord as repeated short notes |
| **Copy chord to playhead**, **Move chord to playhead** | Place the chord at the playback position, if there is room |
| **Swap with previous chord**, **Swap with next chord** | Exchange two chords |
| **Split chord at play position**, **Join with next matching chord** | Divide a chord, or join two that are the same |
| **Use current loop as chord range**, **Fit chord to selected clips** | Change where the chord starts and ends |
| **Loop this chord**, **Zoom to chord**, **Go to chord start** | Move around the song |
| **Delete chord** | Removes the chord |
| **Save all chords as a progression** | Keeps the chord track for any project (see below) |
| **Save this section's chords as a progression** | The same, for the chords that start in this chord's section |

The suggestions use the key of the project and are worked out on your computer.

### Voicing, inversion and bass note

The same chord can be played in many ways. **Voicing and bass note...** opens a small editor with a keyboard that shows the notes.

![The voicing editor with C major over E.](screenshots/chord-voicing.png)

| Control | Function |
| --- | --- |
| **Voicing** | **Close** keeps the notes together, **Open** spreads them, and **Drop 2** and **Drop 3** move the second or third note from the top down an octave |
| **Inversion** | Chooses which chord note is lowest, from **Root position** upwards |
| **Bass note** | Adds a note under the chord. C major with E in the bass is shown as C Major/E, also called a slash chord. |
| **Hear** | Plays the chord briefly |
| **Apply** | Keeps the choice. Nothing changes until you click it. |

The commands that create MIDI from a chord use its voicing, and so do the session players: the keys play the shape that you chose, and the bass plays the bass note. If you change the root later, the bass note is removed. If you accept a suggested replacement, the chord returns to its plain shape.

> **Tip:** To make a bass line walk down, give the chords in the middle their own bass notes. C, then G with B in the bass, then A minor moves the bass C, B, A.

## The chord assistant

The chord assistant writes chord progressions for your song and lets you hear them before you use one. Use it to start a song, to find chords under a melody that you already have, or to write a section that differs from the last one. The ideas are worked out on your computer from built-in music rules, so you need no account and nothing is sent anywhere.

To open it, choose **Tools › Chord assistant...**. It does not open while you record. Your song does not change until you click **Add to song** or **Add backing track**.

![The chord assistant. The top rows choose what to write, each row below is one idea, and the line under the rows explains the chord that you clicked.](screenshots/chord-assistant.png)

### Your first progression

1. Choose **Tools › Chord assistant...**. Three rows of chords are ready.
2. In **Hear on**, choose the track whose sound should play the chords.
3. Click **Play** on a row to hear all of it. Click **Stop** to end it early.
4. When you like a row, click **Add to song**. Its chords appear on the chord track.
5. To hear the chords in the song, give them a part: use a session player (see Section 9.12), or right-click a chord and choose **Create MIDI clip on**.

The rows differ in how far they go:

- **Safe** uses plain chords that belong to the key.
- **Colour** uses richer chords of the key, such as 7ths.
- **Bold** has at least one chord borrowed from outside the key.

A row has one chord for each bar. Each button shows the bar number and the chord symbol, for example Am for A minor or Cmaj7 for C major 7.

### Which key it uses

The top of the window shows the key. The assistant uses the project key if you have set one. If not, it reads the key from the chord track, or else from the notes in your clips, and says so. It also looks at the melody: chords that hold the melody's notes are preferred. Muted clips, drum tracks, Channel Rack patterns and audio are ignored.

### Choosing what to write

| Control | Function |
| --- | --- |
| **Part** | **Any**, **Intro**, **Verse**, **Chorus** or **Bridge**. A chorus tends to start on the home chord, a verse tends to end on a chord that leads onward, and a bridge tends to stay away from home. |
| **Mood** | **Any**, **Happy**, **Sad**, **Dreamy**, **Tense**, **Hopeful**, **Dark** or **Uplifting** |
| **Style** | **Any**, **Pop**, **Rock**, **House**, **Hip-hop** or **Jazz** |
| **Length** | **4 bars**, **8 bars** or **16 bars** |
| **Start** | The bar where the chords go: the Song loop, after the last chord, or the start of a section |
| **Hear on** | The track that plays the preview. Drum kit tracks and frozen tracks are not listed. |
| **Key** | **Project key**, or any major or minor key. This changes only the ideas. The project keeps its own key. |
| **Passing chords** | Adds a short chord in the second half of a bar that leads into the next one. The button then shows both, for example C > G7. |
| **Same key**, **Key up a half step**, **Key up a whole step** | Lifts the second half of the row into a higher key. The bar before the change prepares the new key. |

The rows are written again when you change one of these, except **Hear on**. Locked chords stay.

### Shaping a row

Click a chord to hear it. The line below the rows says why it is there and how many of the melody's notes it holds. Then use:

| Control | Function |
| --- | --- |
| **Lock** / **Unlock** | Keeps the chord when new ideas are written. A small lock marks it. |
| **Swap** | Offers up to eight other chords for the bar, each with a reason. The chord you choose is locked. |
| **More ideas** | Writes new chords everywhere except the locked ones |
| **Circle** | Shows the circle of fifths, with major chords outside and their relative minors inside. The chords of the key are lit, and the home chord is brightest. Click one to hear it. |

![The circle of fifths in C major. The home chord is brightest, and the other chords of the key are lit around it.](screenshots/circle-of-fifths.png)

### Using a row

| Control | Function |
| --- | --- |
| **Add to song** | Puts the row on the chord track at **Start**. It replaces any chords in its way, and the message says how many. |
| **Add backing track** | Puts the row on the chord track and adds three new tracks with drums, bass and keys in the Pop style |
| **Drag MIDI** | Drag this button onto the Piano Roll, or into another program, to copy the row as notes. It always writes bars of 4/4. |
| **My progressions** | Saves rows on this computer and brings them back |

**Add to song** and **Add backing track** are each one Undo step. The last three controls use the row that you last clicked a chord in, or the first row if you have not clicked one.

### Saving your own progressions

1. Click a chord in the row that you want to keep.
2. Click **My progressions** and choose **Save this row**.
3. In any project, open **My progressions** again and choose the saved name. The row returns as **Mine**, moved to the key in use.

**Open the folder (to share files)** shows the saved files, so you can copy them to another computer or give them to a friend.

You can also save straight from the chord track: right-click the chord track and choose **Save all chords as a progression**. The file appears under **My progressions** with the others. A progression holds whole bars, each with one chord and at most a second one in its later half. It keeps no inversion, voicing or slash bass, and holds up to 64 bars. A message says when something could not be kept as it was.

### Example: chords under a melody

1. Record or draw a melody of eight bars on a synth track, and place its clip in the Song.
2. Set a loop range over those eight bars.
3. Open the chord assistant. Set **Length** to **8 bars** and leave **Start** on the Song loop.
4. Play the **Safe** row, then the **Colour** row. The window is silent while the song plays, so stop the song first.
5. Click each chord that does not suit the melody and read the line below the rows. Click **Swap** and choose one that holds more of its notes.
6. Click **Add to song**.

### The offline assistant

Choose **Tools › Ask the assistant...**, or click **More help...** at the top of the chord assistant. The window works these out on your computer from built-in rules; nothing is sent anywhere. Pick what you want under **Help with**, say it in your own words (in English), and click **Suggest**. The window says what would change. Nothing changes until you click **Apply**, and one Undo removes it. **Another idea** offers a different one.

**Hear it** plays a suggestion before you apply it. The Song plays its loop with the change in it; if the Song is already playing, you hear the change in place. The project is not changed and stays as saved. Click **Stop**, or change anything in the window, to go back. A synth sound on an empty Song plays one note. Hear it is not available while you record, or when the Song holds warped or stretched audio that has to be rendered first.

| Help with | What it does | Words it understands |
| --- | --- | --- |
| **Melody** | Writes a tune over the chord track on a new track, in the project key if one is set | busy or simple; high or low |
| **Bass line** | Writes a bass part that follows the chord track on a new track | rock, hip-hop, house, jazz or ballad; busy or simple; high |
| **Synth sound** | Changes the sound of the track under **Track**, or picks a built-in sound for it | brighter, darker, warmer, pluckier, softer, punchier, longer, shorter, wider, dirtier, cleaner, resonant; or a description such as a dark slow pad |
| **Song layout** | Builds sections from the Song loop: intro, verse, chorus and so on, with some parts left out in each | dance, or short |

Melody and bass need chords on the chord track. A synth sound cannot be changed on a drum kit, a frozen track or a track with an instrument plug-in. A song layout starts from a loop of whole bars with nothing arranged after it. It tells the parts apart by their instrument and notes, so check the list before you apply. The parts that the first section leaves out are muted there, not deleted. Audio clips play as another part, and automation is not copied to the new sections.

### Asking for something in your own words

Choose **Ask or do something** under **Help with** (in English).

| You can say | Examples |
| --- | --- |
| A question about the project | what is the tempo; what key is this in; how many tracks are there; how long is the song; which tracks are muted |
| A tempo, key or loop | set the tempo to 96; set the key to D minor; loop bars 5 to 12; turn the loop off |
| A track or the master | mute the drums; solo track 2; turn the bass up; set the pad volume to -6 dB; pan the keys 40 left; rename track 3 to Warm; add a track called Strings; delete the drums track |
| A menu command | export the song; open the mixer; how do I freeze a track |

A track is found by its name, its number, **this track** for the selected one, or by **drums** and **bass**. A change is described first and made when you click **Apply**. For a menu command the window says which menu holds it, and **Apply** runs it, the same as choosing it from the menu; **Another idea** shows the next match. The assistant knows these forms and the names in the menus. It is not a chat program and answers nothing else.

### Mixing help

Choose **Mixing help** under **Help with** and click **Suggest**. It reads the mixer, not the sound: it suggests lifting a solo that was left on, turning down a master or faders set above 0 dB, putting drums and bass in the middle, and spreading parts that are all panned to the centre. **Apply** makes all the listed changes as one Undo step. Your ears decide; use **Hear it** first.

### Example: a verse and a chorus that belong together

1. Create two sections of eight bars, *Verse* and *Chorus*.
2. In the chord assistant, set **Part** to **Verse** and **Start** to the verse. Choose a row and click **Add to song**.
3. Set **Part** to **Chorus**, **Mood** to **Uplifting** and **Start** to the chorus. Click **More ideas** until a row stands out from the verse, then add it.
4. For a last chorus that lifts, add another section, choose **Key up a whole step** and add the row there.

### Example: a sketch in one click

1. In a new project, set the tempo and a loop of eight bars.
2. Open the chord assistant and choose a **Mood** and a **Style**.
3. Click a chord in the row you like, then click **Add backing track**.
4. Play the song. Turn the new parts up or down in the Mixer, and sing or play on top.

### Ask an online AI

An online AI service can add a fourth row. This is optional and off by default. Set it up once under **Settings**:

1. Turn on **Use an online assistant**.
2. Choose the **Service**. Make a key on that provider's website. A key is like a password for your account there, and the provider can charge you for each request.
3. Paste the key and click **Save key**. The key is stored in Windows Credential Manager, never in a project. For OpenAI, also type a **Model** name. To remove a saved key, empty the box and click **Save key**.
4. Click **Done**.

Then click **Ask online AI**. You can first type a wish of up to 600 characters in the box beside it, such as "start on the IV chord". The answer appears as the **Online** row, and you can hear it, lock its chords, swap them and add it like the others. If you ask again, its locked chords stay. While you wait, **Stop asking** cancels the request.

> **Note:** Click **What gets shared** to see the details sent: your choices, what you typed, your locked online chords, the song's tempo, time signature, key and chord track, and the names of the notes played in each bar you are asking about. Fixed instructions are also sent so the reply can be read as chords. No audio, file names or track names are sent, and nothing is sent until you click **Ask online AI**.

### Limits

- The window makes no sound while the song plays, records or exports.
- The chords must fit inside the Song. If a message says that they run past the end, lengthen the Song or choose an earlier start.
- The unlocked chords are written again when you choose another start or key, or change the project key. Lock the chords that you want to keep, or add the row first.
- Opening another project clears the rows. Rows that you saved with **My progressions** remain.
- The reasons and suggestions are rules of thumb. If a chord sounds right to you, keep it.

## Chord pads

The chord pads play whole chords with one click or one key. Use them to try harmony quickly, or to record a chord part if you do not play the keyboard. Every pad belongs to the key, so the chords fit each other.

To open them, choose **Tools › Chord pads...**. You can leave the window open while you work in another workspace.

Each of the seven pads shows a chord symbol, its Roman numeral and its number key. The Roman numeral is the chord's place in the key: I is the home chord, and small letters mark minor and diminished chords. In C major the pads are C, Dm, Em, F, G, Am and Bdim.

![The chord pads in C major. Each pad shows its chord, its Roman numeral and its number key.](screenshots/chord-pads.png)

### Playing the pads

1. Select the track whose instrument you want to hear, as you do for the on-screen keyboard.
2. Choose **Tools › Chord pads...**.
3. Click a pad, or press `1` to `7` while the window is in front. The chord sounds for as long as you hold the pad or key.
4. Hold two number keys to sound two chords together.

The pads sound on the same instrument as the on-screen keyboard. If you hear nothing, check that the on-screen keyboard plays (see Section 4.6).

### The controls

| Control | Function |
| --- | --- |
| **Key** | **Project key** follows the key of the project. You can also choose any of the 24 major and minor keys for the pads alone. |
| **7th chords** | Adds the 7th to each chord, for a softer or jazzier sound. Off at first. |
| **Smooth voicing** | Plays each chord close to the one before it, as a keyboard player would. When it is off, every chord starts from its root. |
| **One key plays a chord** | Lets one note from a MIDI controller or the computer keyboard play a whole chord |
| **Strum** | The time between one note of the chord and the next, from 0 to 80 ms, lowest note first. At 0 all notes start together. |
| **Humanize** | Varies the loudness and timing of the notes a little, so that repeated chords do not sound identical |

### Your own chords: banks

The pads can play seven chords of your choice, including chords from outside the key.

1. Right-click a pad and choose a root, then a chord type. The other pads keep what they showed.
2. Change more pads in the same way.
3. Click **Save bank** to keep the seven chords. The bank is named after its chords.
4. Pick a saved bank in the **Bank** list in any project. It moves into the key in use. **Chords of the key** brings the usual pads back.

**Open the folder (to share files)** shows the saved banks, so you can copy them to another computer. **7th chords** does not apply to a bank, which names its own chords. **One key plays a chord** always plays the chords of the key.

### The Chord effect on a track

In the **Devices** panel, under **MIDI effects**, add **Chord** to a track to make each note of a clip or a controller play a chord. The effect is saved in the project. Its **Mode** chooses the notes:

| Mode | Each note plays |
| --- | --- |
| **Shape** | The one chord type set in **Chord**, whatever the note |
| **In key** | The triad of that note's place in the project key: in C major, D plays D minor |
| **In key 7th** | The same, with the 7th |
| **Custom** | The note itself, plus up to three notes that you set with **Note 2**, **Note 3** and **Note 4**, in semitones above it |

**Inversion** raises the lowest notes an octave. In the two key modes, a note outside the key plays the chord of the nearest note in it, and a project with no key counts as C major.

### One key plays a chord

With **One key plays a chord** on, each note that you play becomes the chord of the key on that note. It sounds in the octave that you play and as hard as you play it. If the note is not in the key, the nearest one is used. This works only while the window is open, and it turns off when you close it.

### Example: record a chord part

1. Set the project key in the **Scale** menu of the Piano Roll.
2. Select a synth track and prepare a clip to record into (see Section 6.10).
3. Open the chord pads. Set **Strum** to about 15 ms for a piano, or 40 ms for a guitar-like sound.
4. Click **Record** in the main window, return to the chord pads and play the chords with `1` to `7`. Pads 1, 5, 6 and 4 are a common start.
5. Stop recording and open the clip in the Piano Roll. The chords are ordinary notes, so you can move, lengthen or delete each one.

### Example: play chords from a controller

1. Turn on your controller in the **Devices** panel (see Chapter 11).
2. Open the chord pads and turn on **One key plays a chord** and **Smooth voicing**.
3. Play a slow bass line of single notes. Each note sounds as a full chord.
4. Turn on **7th chords** and play the same line again to compare.

### Example: find chords for another key

1. Set **Key** to a key that suits your singer.
2. Play a few pads and note the Roman numerals that you like, for example vi, IV, I, V.
3. Choose another key. The same pads now play the same progression in that key.

### Limits

- The pads write no chords on the chord track. To name the chords of a recorded clip there, right-click the clip in the Song and choose **Detect chords into the chord track**.
- If the project has no key, the pads use C major. A pentatonic or blues scale has too few notes for seven chords, so the pads use the matching major or minor scale.
- The pads always play equally hard. For control over loudness, use **One key plays a chord** with a velocity-sensitive controller.
- The number keys work only while the chord pads window is in front. When you move to another window, held pads stop.
- The settings last until you close Alien Studio. They are not saved in the project.

## Session players

The session players are a drummer, a bassist and a keyboard player. Each writes a MIDI part that follows your song: its bars and time signature, its sections and the chords on the chord track. Use them to hear an idea with a band, to practise over, or as a first version that you edit. The parts are made on your computer, and nothing is sent anywhere.

To open the window, choose **Tools › Session players...**.

![The session players window after a keyboard part has been added. The last line says where the part went.](screenshots/session-players.png)

### Adding a player

1. For bass or keys, put some chords on the chord track first (see Section 9.9). Drums need none.
2. Choose the **Player** and the **Style**.
3. In **Play in**, choose **The Song loop**, **The whole Song** or one section.
4. In **Track**, leave **A new track**, or choose a track that is empty in that range.
5. Click **Add to Song** and play the song.
6. Change the settings if you like, then click **Another take**. It replaces the part that you just added with a different performance.

Each click on **Add to Song** or **Another take** is one Undo step. The results are ordinary MIDI clips, so you can edit them in the Piano Roll. A long part is split into several clips.

### The controls

| Control | What it does |
| --- | --- |
| **Player** | **Drums**, **Bass** or **Keys** |
| **Style** | **Pop**, **Rock**, **Hip-hop**, **House**, **Jazz** or **Ballad**. Choosing a style also sets **Swing** to its usual value. |
| **Play in** | The part of the song to write for |
| **Track** | The track that receives the part. A new track gets a sound that suits the style. |
| **Follow** | Leave it on **The chord track only**, or choose a track. The part then strikes where that track's notes start. For drums, only the kick does so. |
| **Busyness** | Adds more of the optional notes, such as extra kicks, ghost notes and passing notes |
| **Loudness** | Sets how hard the player plays |
| **Swing** | Delays every second eighth note, or sixteenth note in Hip-hop and House. 0% is straight and 100% is a full triplet swing. |
| **Drum fills** | **None**, or a fill in the last beat of every 2, 4 or 8 bars. Fills also lead into each new section, and a crash follows. Drums only. |
| **Keep following the chords** | Rewrites the part when you change its chords. Bass and keys only. |
| **Add to Song** | Writes the part |
| **Another take** | Plays the part again differently, with the current settings. It is available while the last part is still in the Song. |

Double-click **Busyness**, **Loudness** or **Swing** to return it to its first value.

### What each style plays

| Style | Feel | Bass sound | Keys sound |
| --- | --- | --- | --- |
| **Pop** | A steady beat with the snare on beats 2 and 4 | Plucked Bass | Concert Piano |
| **Rock** | A louder snare, and bass in steady eighth notes | Bass (square) | Organ |
| **Hip-hop** | Swung sixteenth notes, with extra kicks off the beat | 808 Bass | Electric Keys |
| **House** | A kick on every beat, claps, and open hi-hats, bass and keys between the beats | Deep House Bass | Pop Keys |
| **Jazz** | A ride cymbal, a soft kick and a walking bass, all with swing | Plucked Bass | FM Electric Piano |
| **Ballad** | A quiet beat with a rim click, and long bass notes | Sub Bass | Concert Piano |

These are the sounds of new tracks. On a track of your own that already has a synth sound, the bass and keys use that sound.

### How bass and keys read the chords

- They rest where the chord track is empty.
- The bass plays the bass note that you set for a chord, or else its root.
- The keys play the voicing that you set for a chord. For a plain chord they choose the shape closest to the one before.

### Parts that keep up with the chords

A bass or keys part keeps up with your chords while **Keep following the chords** is on, as it is to begin with. When you edit a chord on the chord track, the part is rewritten to fit, in the same Undo step. This stops for a part once you edit its clips by hand, so your own changes are never overwritten. Then click **Another take** to follow new chords.

> **Note:** Only chord edits rewrite a part. Moving a section, changing the time signature or editing the track a player follows does not. A part that follows another track keeps that track's timing, so **Swing** does not apply to it.

### Choosing a track of your own

- An empty synth track that you choose for the drummer becomes a drum kit. A synth track with other clips is refused, because the drum hits would play as notes.
- An empty drum kit track that you choose for bass or keys switches to their synth sound, and its pads keep their samples. A drum kit track is refused if it has other clips, or if the switch would throw away a synth patch of your own.
- A frozen track is refused. Unfreeze it first.

The drummer uses the General MIDI drum notes, which are these pads of a drum kit:

| Drum | Pad | Drum | Pad |
| --- | --- | --- | --- |
| Kick | 1 | Open hi-hat | 11 |
| Rim | 2 | Mid tom | 12 |
| Snare | 3 | High tom | 13 |
| Clap | 4 | Crash | 14 |
| Closed hi-hat | 7 | Ride | 16 |
| Low tom | 10 | | |

### Example: a band for a verse

1. Create a section named *Verse* and add chords to it with the chord assistant.
2. Open the session players. Set **Play in** to that section and **Style** to **Rock**.
3. Set **Player** to **Drums** and click **Add to Song**.
4. Set **Player** to **Bass** and click **Add to Song**, then do the same for **Keys**.
5. Play the verse. If the keys are in the way of a singer, set **Busyness** to about 20 and click **Another take**.

### Example: lock the bass to the kick drum

1. Prepare a track whose clips in the Song contain only the kick pattern. The bass strikes with every note of the track that it follows, so a full drum part would be too busy.
2. In the session players, set **Player** to **Bass** and **Follow** to the track with the kick.
3. Click **Add to Song**. The bass strikes with every kick and takes its notes from the chords.

### Example: a different second chorus

1. Add drums to the first chorus with **Busyness** at 40 and **Drum fills** at **Every 8 bars**.
2. For the second chorus, choose the same track in **Track** and the second chorus in **Play in**.
3. Raise **Busyness** to 75 and **Loudness** to 85, set **Drum fills** to **Every 4 bars** and click **Add to Song**.

### If a player refuses

| Message | What to do |
| --- | --- |
| There are no chords there. | Add chords to that part of the chord track |
| That track already has clips there. | Choose a new track or an empty range |
| There is no free track. | Choose one of your own tracks, or remove a track that you no longer need |
| That track has no notes there to follow. | Choose another track in **Follow**, or place its clips in that range |
| Stop recording first. | Stop recording, then try again |

### Limits

- Bars of 6/8, 9/8 and 12/8 do not swing.
- The drum sounds of a new kit come from the Starter Pack. If it is missing, the part is written but the pads are empty, and the message says so.
- **Another take** replaces only the last part that you added in this window. To redo an older one, delete its clips and add it again.

## Following chords and building on a loop

### Follow the chord track

**Follow the chord track** makes a synth part that you wrote yourself move with the chords. Use it to try new chords under a finished riff.

1. Write the part in the Song with chords on the chord track above it.
2. In **Session**, right-click the track name and choose **Follow the chord track**. A tick shows that it is on.
3. Change a chord on the chord track and play the song.

Each note moves with the chord that it was written against. A note that was the third of the old chord plays the third of the new one, and a note outside the chord moves with its root. The notes in the Piano Roll stay as you wrote them. When you turn the command off, you hear the written part again. Freezing and exporting use the moved notes.

- The command is available for tracks that use the built-in synth and are not frozen, once the Song has chords.
- It works in the Song only. Clips that you launch in Session play as written, and drum kits do not follow.
- A note that is held across a chord change keeps its pitch until it ends.

> **Tip:** Session players have their own **Keep following the chords**, which writes the part again. Use **Follow the chord track** for parts that you played or drew.

### Make a backing from an audio loop

Alien Studio can listen to an audio loop, work out its chords and add a band under it.

1. Place the loop in the Song. It must play forwards and be unwarped.
2. Right-click the clip and choose **Make backing from this loop**.
3. Wait while the message says **Listening to the loop...**.
4. Play the song and check the result by ear.

The chords go on the chord track under the loop and replace any that were there. Four new tracks appear with drums, bass, keys and a soft pad in the Pop style. If the key of the loop is clear, it becomes the project key. One Undo removes everything.

To do this for every loop that you drop, right-click an empty part of a track lane and tick **Make a backing from dropped loops**. The tick lasts until you close Alien Studio.

> **Note:** This works best on loops with clear chords, such as a guitar or a piano. A drum loop or a single bass note names no chords, and the message then says that none were found.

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

### Making a CD image (DDP)

Choose **File > Export CD image (DDP)...** to make the folder that a CD replication plant presses discs from (DDP 2.00).

1. Put a marker in the Song at the start of each CD track (see the ruler's marker commands). Each marker inside the Song starts a track, and the Song's start is track 1. A Song without markers is a one-track disc.
2. Choose the command. In the dialog, set:

| Option | Meaning |
| --- | --- |
| Silence between tracks | **No pause** keeps the Song continuous; 1 to 4 seconds of silence can be put before every track after the first. The 2 seconds before track 1, which every CD has, are always added. |
| Normalize | Off, a -1 dBTP true peak, or a loudness target, as in **Export song** |
| UPC/EAN | Optional, 12 or 13 digits ending in the check digit |
| ISRC codes | Optional, one per track in order, separated by commas. Leave a place empty for a track without one. |
| Master ID | Optional text for the plant, up to 48 plain characters. It is not written to the disc. |

3. Click **Choose destination...** and choose a folder. Alien Studio renders the whole Song once, at 44.1 kHz, 16-bit, with dither and Master FX, and makes a new folder inside it with `DDPID`, `DDPMS`, `PQDESCR`, `IMAGE.DAT` and `CHECKSUM.MD5`. Send the whole folder to the plant.

A CD track lasts at least 4 seconds, and a disc holds at most 99 tracks and 80 minutes. A track starts on the CD frame (1/75 second) at or before its marker. CD-Text (titles on the disc) is not written, and digital copying is marked as not permitted. A Song that uses external hardware cannot be exported this way, because the image is rendered offline.

> **Important:** No replication plant or DDP checker has verified images made by Alien Studio. Ask the plant to check the folder, or check it with a DDP player, before you order discs.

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
