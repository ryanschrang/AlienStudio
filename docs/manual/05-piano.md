# Piano Roll and MIDI editing
## Create and edit notes
![Piano Roll with note grid, snap, velocity and chance.](screenshots/piano-roll.png)
Select a Session clip or the rack-channel piano roll. Click the grid for a note, right-click to erase and Shift-drag to select. Drag a note to move it and its edge to resize it. Choose Snap for the intended subdivision. Use Ctrl+C/V/D for clipboard/duplication. Adjust velocity and chance and inspect the edit cursor. Open Edit for operations like split, transpose and processing.

When duplicating content, check whether it is linked to its source. Editing a linked clip can affect multiple placements. Choose an independent variant when necessary.

## Transform and express
Supported processing tools include strum, legato, flam, stretch, pitch mirror, velocity ramps and melody generators. Select the affected notes/range, apply a tool, audition, and Undo if needed. Project scale and chord tools can guide supported generators and note editing.

The controller editor includes CC, pressure and program lanes where exposed; recent work includes #844 clip MIDI envelopes, #845 controller playback, #846 pressure/program lanes and #854 controller lanes. Draw or record control values and listen to the receiving destination. A plugin may ignore a controller it does not support.

MPE work covers note-level expression recording/editing/playback with supported destinations. Test two simultaneous notes to ensure one-note expression behaves correctly. Alternative tunings apply to compatible built-in synths/rack samples; drum pads, clips and plugins can have different tuning behavior. Hardware and listening checks remain pending.

## Record MIDI and step entry
Select the destination, configure recording options and play into the selected clip. Stop recording, review the notes in Piano Roll and refine timing or length. Overdub adds events; replace is useful for a new take. For Song MIDI take recording (#857), arm one track with a plugin instrument, then Record in Song. Loop passes become take lanes that can be comped. This initial workflow records notes only, one track at a time; controllers, pitch bend, MPE and punch are outside it. Armed built-in tracks still record audio.

Edit > Step recording (#852) inserts a played key/chord at the cursor, one snap long, and advances it. Right arrow adds a rest; Left steps back. Turn it off to return to normal playing. Use an on-screen key for a simple acceptance test.
