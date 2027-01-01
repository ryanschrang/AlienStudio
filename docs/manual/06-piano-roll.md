# Piano Roll and MIDI editing

The Piano Roll edits the notes and controller data of a MIDI clip or a Channel Rack channel. Notes are shown as bars on a grid. The vertical position sets the pitch and the horizontal position sets the time.

## Opening the Piano Roll

![The Piano Roll with the note grid, Snap selector and velocity lane. The on-screen keyboard is shown below.](screenshots/piano-roll.png)

Open the Piano Roll in one of these ways:

- In **Session**, select a clip and click **Edit clip**.
- In the **Rack**, open a channel's menu and choose its piano roll.
- Click **Piano Roll** on the toolbar to edit the current clip.

To try notes with the mouse while you edit, click the piano button to the left of **Audio settings**. It shows the on-screen keyboard (see Section 4.6).

## Creating and editing notes

| Action | How to do it |
| --- | --- |
| Add a note | Click an empty part of the grid |
| Delete a note | Right-click the note, or select it and press `Delete` |
| Erase several notes | Right-drag across them |
| Select notes | Ctrl-click notes, Shift-drag across empty grid, or press `Ctrl+A` |
| Move notes | Drag the selected notes |
| Change length | Drag the right edge of a note |
| Copy and paste | `Ctrl+C`, then click the ruler or grid where you want to paste and press `Ctrl+V` |
| Duplicate | `Ctrl+D` |

Choose a **Snap** value to set the grid resolution for new and moved notes. Adjust **Velocity** and **Chance** in the lanes below the notes. The **Edit** menu contains further operations such as split and transpose.

> **Note:** The Piano Roll has its own note clipboard. Copy notes with `Ctrl+C` in the Piano Roll before you paste them there.

> **Caution:** A duplicated clip can be linked to its source. Editing a linked clip changes every linked placement. Create an independent copy if you want to change only one placement.

## Note names and note colours

Every note block shows its note name, such as C#4. When a block is too small for that at the current size, Alien Studio uses, in this order: smaller text, the name just to the right of the block, or the note letter without the octave number. If not even the letter fits, point at the block to read its name. The step grid (see Section 6.13) names its blocks in the same way.

To tell notes apart by colour, you can give each note name its own colour. All octaves of a note share it: every C is the same colour.

1. Open **Theme, shortcuts and scaling** from the **Options** menu.
2. Under **Note colours**, click a note and pick a colour. The colour is applied when you click outside the colour picker.
3. To remove all your note colours, click **Default note colours**.

The colours are saved on this computer and used by the Piano Roll, the step grid and the small note previews in **Song** and the **Rack**. A note with a chosen colour no longer takes the colour of its MIDI channel. When you edit several clips at once, the other clips keep their clip colour.

## Note tools

The note tools transform the selected notes. Select the notes or a range, apply a tool, then listen. Press `Ctrl+Z` to undo the change if you do not like the result.

- **Strum**, **Legato** and **Flam** change the timing and length of chords and repeated notes.
- **Stretch** makes the selection longer or shorter.
- **Pitch mirror** inverts the melody around a pitch.
- **Velocity ramps** create a gradual change in velocity.
- **Melody generators** create new notes. They can follow the project scale and chord tools.
- **Bass line** writes a bass part from the chords on the Song's chord track. Choose a style: **Quarter notes**, **Root and fifth**, **Eighth notes** or **Walking**, which moves between the root, the fifth and the octave and steps into the next chord. Turn on **Fill before chord changes** to play two eighth notes that lead into each new chord.
- **Suggest a pattern** lists the generators that fit the clip, each with a short reason. Choose one to open its settings, then apply it. The suggestions are worked out on your computer.

### Adding chords under a melody

**Edit › Add chords under the selected notes** writes a simple accompaniment for a melody.

1. Set the key of the project in the **Scale** menu.
2. Select the notes of the melody. `Ctrl+A` selects all of them.
3. Choose **Edit › Add chords under the selected notes**.

Each bar that has melody notes gets one plain chord of the key, placed below the lowest selected note. The melody does not change, and one Undo removes the chords. If a message says that the chords do not fit in this clip, move the melody up an octave and try again. For more choice, use the chord assistant (see Section 9.10).

## Controller lanes

Controller lanes show MIDI data other than notes, such as control change (CC) messages, channel pressure, key pressure and program changes.

1. Open the **Lane below the notes** menu and choose a controller.
2. To show more than one lane, choose **Add lane**. You can show up to four lanes at the same time.
3. Draw values in the lane, or record them from a controller. To set how you draw, choose **Draw controllers**: **Freehand**, **Steps on the grid** or **Line, click to click**.
4. Listen to the receiving instrument.

To remove a lane, choose **Remove this lane**. The choice of visible lanes is a view setting and is not saved in the project.

When you move, copy or delete notes, the controller points under them follow. This also applies when you edit several clips at once.

### Key pressure

Key pressure, also called polyphonic aftertouch, is a separate pressure value for each key. Choose **Key pressure** in the lane menu and select a key to draw its lane. Key pressure plays plugin instruments and the track's MIDI output. On the built-in synth, it raises the level of the note.

### Controllers and the built-in synth

The built-in synth follows CC 7 (volume), CC 11 (expression), CC 64 (sustain pedal) and key pressure.

> **Note:** An instrument or plugin ignores controllers that it does not support.

## Articulations

Orchestral and other sample libraries often use key switches to select articulations, such as legato, staccato or pizzicato. The **Articulation** menu stores a list of named key switches for each track.

1. Open the **Articulation** menu and add the key switches that your instrument uses.
2. Select a note and assign an articulation to it.

During plugin playback, MIDI output and MIDI export, Alien Studio sends the key switch before the first note that uses it. Built-in instruments ignore articulations.

## Grooves on clips and tracks

The **Groove Pool** in the Piano Roll menu holds grooves that you imported or extracted from audio. Apply one to a clip as a live groove with its amount, timing, velocity and randomize boxes. To play it on every MIDI clip of the Session track, choose **Play <groove> on the whole track...** and set the same boxes; choose **Remove the track's groove** to take it off. The notes stay as written. A clip's own live groove wins over the track's, and **Commit** bakes only the clip's own groove. The track groove is saved with the project, and one **Undo** reverses it.

> **Note:** MIDI clip export ignores the track groove. An older version of Alien Studio refuses a project that has one.

## Chord qualities

The **Chord stamp** tool adds a complete chord with one click. Set its root and quality, or switch on **Chord from scale** to stamp the triad that the project scale gives the root. In C major, for example, C becomes a major chord, D minor and B diminished. The switch is available when the project has a seven-note scale, and the root must be a note of that scale.

The chord stamp and the chord track of the Song offer 29 chord qualities:

| Group | Qualities |
| --- | --- |
| Triads | **Major**, **Minor**, **Diminished**, **Augmented**, **Sus2**, **Sus4** |
| 6ths and 7ths | **Major 6**, **Minor 6**, **Dominant 7**, **Major 7**, **Minor 7**, **Diminished 7**, **Half-diminished 7**, **Minor-major 7**, **7sus4** |
| 9ths | **Dominant 9**, **Major 9**, **Minor 9**, **Add 9**, **6/9** |
| 11ths and 13ths | **Dominant 11**, **Minor 11**, **Dominant 13**, **Major 13** |
| Altered | **7 flat 9**, **7 sharp 9**, **7 flat 5**, **7 sharp 5**, **Major 7 sharp 11** |

Chord detection recognises the triads, 6ths and 7ths. When you select three or more notes that spell a chord, the status line of the Piano Roll names it.

## MPE and alternative tunings

MIDI Polyphonic Expression (MPE) gives each note its own pitch bend, pressure and timbre. Alien Studio records, edits and plays back per-note expression with instruments that support MPE. Play two notes at the same time to confirm that the expression of one note does not affect the other.

Alternative tunings apply to the built-in synths and to Channel Rack samples. Drum pads, audio clips and third-party plugins can handle tuning differently.

## Recording MIDI

1. Select the destination track, clip or instrument.
2. Open **Recording options** and choose **Overdub** to add notes to existing notes, or **Replace** to start a new take.
3. Click **Record** and play.
4. Click **Record** or **Play** to stop.
5. Review and correct the notes in the Piano Roll.

### Recording MIDI takes in Song

To record several takes in a loop, arm one or more note tracks, set a loop range in **Song** and click **Record**. Each loop pass becomes a take lane on each note track. Choose the best parts of each take to build a comp (see Section 9.7).

An armed track records notes when it has a plugin instrument or a Drum Sampler, or when you give it a MIDI input or channel. It also records notes when its clips hold notes, even if it has a working audio input, or when there is no working audio input. (Earlier versions recorded audio on a track with note clips; to do that now, select an audio input other than the default.) A track with an audio input selected or with audio clips records audio. An empty synth track with a working audio input records audio too: give it a MIDI channel to record notes.

The computer keyboard plays the selected note track, or the first one. MIDI hardware reaches each track by its MIDI input and channel.

> **Note:** Controller data, pitch bend, MPE and punch recording are not part of note take recording.

## Step recording

Step recording enters notes one at a time without playing in real time.

1. Choose **Edit › Step recording**.
2. Play a note or chord. Alien Studio inserts it at the cursor, with the length of one **Snap** value, and moves the cursor forward.
3. Press `Right` to insert a rest, or `Left` to step back.
4. Choose **Edit › Step recording** again to return to normal playing.

## Exporting and importing MIDI

The **File** menu imports and exports MIDI data:

- **Import MIDI clip...** and **Export MIDI clip...** exchange a clip as a Standard MIDI File.
- **Export MIDI pattern...** exports a Channel Rack pattern.
- **Export MIDI...** exports the Song as a Standard MIDI File (.mid).
- **Import MusicXML clip...** and **Export MusicXML clip...** exchange a clip with notation software.

## Entering notes in steps

The Piano Roll can show the open clip as a step grid. Use it for short, regular patterns such as bass lines and arpeggios. Click **Steps** at the top of the Piano Roll to show the grid, and **Notes** to return. Both views show the same notes, so you can switch at any time.

![The step grid with the bass line from the example below. The keyboard is at the left and the velocity bars are at the bottom.](screenshots/step-grid.png)

The grid shows one bar as sixteen sixteenth notes. Each column is a step, each row is a note, and the bars below set how hard each note plays. In a longer clip, use **<** and **>** to change bars. Steps after the end of the clip are dimmed and cannot be edited.

| To | Do this |
| --- | --- |
| Draw notes | Click or drag across the grid. If a step holds one note, drawing on another row moves it. |
| Add to a chord | Click another row on a step that already holds two or more notes. Make the first two notes in the **Notes** view. |
| Erase | Click a note, or right-drag to clear whole steps |
| Change a note's pitch | `Shift`-drag it up or down |
| Change velocity | `Alt`-drag a note, or drag across the velocity bars. Right-click a bar to reset it. |
| Hear a note | Click a key on the left |
| See other notes | Scroll with the mouse wheel or the scroll bar |

With the keyboard, the arrows move the cursor, `Enter` adds or removes a note, `Delete` clears the step, `Shift` with up or down changes the pitch and Page Up or Page Down moves an octave. Each drag is one Undo step.

When the project has a key, its notes are shaded and **Snap to key** keeps new and moved notes inside it. New notes last one step. To make a note longer, return to the **Notes** view and drag its right edge.

> **Note:** An older project can contain a one-bar step loop for the built-in synth. The buttons **This clip** and **Step loop** then choose which one you edit. The step loop plays on its own, not with any clip.

### Example: a bass line in steps

1. Open an empty clip of a bass track and click **Steps**.
2. Click steps 1, 4, 7 and 11 on the row of the root note, for example C2.
3. `Shift`-drag the last note up to the fifth of the key.
4. Drag across the velocity bars so that step 1 is the loudest.
5. Play the clip, then click **Notes** to lengthen the notes that should ring.
