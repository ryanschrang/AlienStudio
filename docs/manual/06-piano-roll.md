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

Every note block shows its note name, such as C#4. When a block is too small for that at the current size, Alien Studio uses, in this order: smaller text, the name just to the right of the block, or the note letter without the octave number. If not even the letter fits, point at the block to read its name. The **Steps** note grid names its blocks in the same way.

To tell notes apart by colour, you can give each note name its own colour. All octaves of a note share it: every C is the same colour.

1. Open **Theme, shortcuts and scaling** from the **Options** menu.
2. Under **Note colours**, click a note and pick a colour. The colour is applied when you click outside the colour picker.
3. To remove all your note colours, click **Default note colours**.

The colours are saved on this computer and used by the Piano Roll, the **Steps** grid and the small note previews in **Song** and the **Rack**. A note with a chosen colour no longer takes the colour of its MIDI channel. When you edit several clips at once, the other clips keep their clip colour.

## Note tools

The note tools transform the selected notes. Select the notes or a range, apply a tool, then listen. Press `Ctrl+Z` to undo the change if you do not like the result.

- **Strum**, **Legato** and **Flam** change the timing and length of chords and repeated notes.
- **Stretch** makes the selection longer or shorter.
- **Pitch mirror** inverts the melody around a pitch.
- **Velocity ramps** create a gradual change in velocity.
- **Melody generators** create new notes. They can follow the project scale and chord tools.
- **Bass line** writes a bass part from the chords on the Song's chord track. Choose a style: **Quarter notes**, **Root and fifth**, **Eighth notes** or **Walking**, which moves between the root, the fifth and the octave and steps into the next chord. Turn on **Fill before chord changes** to play two eighth notes that lead into each new chord.
- **Suggest a pattern** lists the generators that fit the clip, each with a short reason. Choose one to open its settings, then apply it. The suggestions are worked out on your computer.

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

Chord detection, the Song chord track and the chord stamp in the Piano Roll know fifteen chord qualities. Beside the first nine, they include **Major 6**, **Minor 6**, **Diminished 7**, **Half-diminished 7**, **Minor-major 7** and **7sus4**.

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

To record several takes in a loop, arm one track that has a plugin instrument, set a loop range in **Song** and click **Record**. Each loop pass becomes a take lane. Choose the best parts of each take to build a comp (see Section 9.7).

> **Note:** MIDI take recording records notes on one track at a time. Controller data, pitch bend, MPE and punch recording are not part of take recording. Armed tracks that use a built-in instrument record audio.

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
