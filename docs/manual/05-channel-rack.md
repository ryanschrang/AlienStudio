# Channel Rack and step sequencing

The Channel Rack is a multichannel step sequencer. Each channel plays one sound, such as a kick drum, a sample or a synth, and each pattern stores the steps for all channels. Use the Channel Rack to program drum grooves and short repeating parts quickly.

## Channel Rack overview

![The Channel Rack with four channels, a 16-step pattern and the graph editor.](screenshots/rack.png)

Click **Rack** on the toolbar to open the Channel Rack. It contains:

- The **pattern selector**, which chooses the pattern to edit. Click **+** to add a new pattern or variation.
- The **step count**, which sets the length of the pattern, up to 128 steps.
- One row of **steps** per channel. A project can have up to 64 channels.
- The **graph editor** below the steps, which edits a parameter for each step.

Click a channel name to audition its sound. Ctrl-click channel names to select several, Shift-click to select a range, or press `Ctrl+A` to select all. Open the channel menu to change its settings or to edit its notes in the Piano Roll.

## Programming steps

1. Select a pattern with the pattern selector.
2. Set the step count. Sixteen steps make one bar of sixteenth notes in 4/4.
3. Click a step to turn it on. Drag across steps to paint several at once.
4. Right-drag across steps to erase them.
5. Use **Mute** and **Solo** on a channel to hear it alone or without it.

### Changing pitch and velocity on a step

- **Shift-drag** a step up or down to change its pitch, one semitone for every 8 pixels.
- **Alt-drag** a step up or down to change its velocity.

Each drag is one Undo step. With **Scale** on in the graph editor's **Pitch** tab, pitch changes land on notes of the project key.

### Selecting, copying and moving steps

- **Ctrl-drag** across steps to select a range. Drag onto other rows to select them too; the range applies to every selected channel.
- `Ctrl+C` copies the range and `Ctrl+V` pastes it at the step cursor. Without a range, they copy and paste the whole row.
- `Ctrl+Left` and `Ctrl+Right` move the range one step. The step it passes over swaps to the other side, so nothing is lost. This is not the **Nudge** tab, which changes when a step plays.

### Editing from the keyboard

Click in the rack, then use these keys. The outlined step is the cursor.

| Key | Action |
| --- | --- |
| `Left`, `Right` | Move the step cursor |
| `Up`, `Down` | Move to the channel above or below |
| `Shift+Left`, `Shift+Right` | Select a range |
| `Enter` | Turn the step on or off |
| `Shift+Up`, `Shift+Down` | Raise or lower the pitch of the step, or of the selected range |
| `Delete` or `Backspace` | Erase the step or the range |
| `Esc` | Drop the range |

### Example: a basic drum groove

At 120 BPM, program the following pattern on a sixteen-step grid:

| Channel | Steps |
| --- | --- |
| Kick | 1, 5, 9, 13 |
| Snare | 5, 13, and a soft hit on 16 |
| Hat | 3, 7, 11, 15 |

Alternate the hi-hat velocities between loud and soft, then raise **Swing** slightly for a looser feel.

## Step parameters and the graph editor

Select a parameter tab in the graph editor, then drag the bars to set a value for each step.

| Parameter | Effect |
| --- | --- |
| **Velocity** | How loud the step plays |
| **Pan** | The stereo position of the step |
| **Pitch** | The pitch offset of the step |
| **Chance** | The probability that the step plays on each pass |
| **Gate** | How long the step sounds |
| **Nudge** | Moves the step slightly earlier or later than the grid |
| **Ratchet** | Repeats the step in fast subdivisions |
| **Condition** | A rule that decides on which passes the step plays |

### The Pitch tab

The **Pitch** tab draws a line at every octave, and at every semitone when the editor is tall enough. The names beside the lines, and the value shown under the pointer, take the channel's own sound as C4: a step at +3 plays as D#4. For a sample or drum, these names are relative to the recorded pitch, whatever note that is.

Drag the handle above the graph editor to make it taller or shorter, and double-click the handle to fit it to the window again. The height is not saved with the project.

> **Tip:** When you use **Chance** or **Condition**, listen to at least four passes of the pattern. These parameters change the pattern from one pass to the next.

## Groove and swing

**Swing** delays every second subdivision to create a shuffled feel. For a more detailed feel, use the **Groove Pool**:

- Choose **Import drum groove...** to load a groove file.
- Extract a groove from a rhythmic audio recording, then apply it to a pattern or clip.

Compare the result with the straight grid. Apply a groove to individual channels when only some parts should shuffle.

## Note repeat

Note repeat plays repeated, tempo-synchronised notes while you hold a key or pad. Choose the repeat rate, then hold a note to play a roll. Note repeat is different from the **Gate** setting of a sampler pad, which controls how long one sample plays (see Section 7.3).

## Channel sounds

Open a channel's menu and choose **Sound** to select what the channel plays: a **Built-in synth**, a plugin instrument, a **Starter Pack** sound or a file of your own.

### SoundFonts

A channel can play a SoundFont (`.sf2`) file.

1. Open the channel's menu and choose **Sound › Load sample file...**.
2. Select an `.sf2` file.
3. Open the channel's menu again and choose a sound from **SoundFont preset**. Each preset shows its bank and program number.

### Macros on a plugin channel

A channel that plays a plugin instrument has eight macro knobs of its own. Choose **Macros...** from the channel's menu to show them, then click a macro's name to map plugin parameters or add movement. The options are the same as for the rack macros in Section 12.6. Copying a channel copies its macros. The macros of a channel cannot be automated in the Song.
