# The Alien Studio interface

This chapter introduces the main window, the workspaces, the transport and the general ways to work in Alien Studio. All workspaces edit the same project and share one transport.

## The main window

![The main window, showing the toolbar, transport and the Song workspace.](screenshots/song.png)

The main window has four areas:

- The **toolbar** at the top selects workspaces and opens settings.
- The **transport** controls playback, recording and tempo.
- The **editor area** in the centre shows the selected workspace.
- The **status bar** at the bottom shows the audio device and a hint for the control under the pointer.

## Workspaces

Click a workspace button on the toolbar to show it in the editor area.

| Workspace | Use it to |
| --- | --- |
| **Steps** | Program a single-instrument step sequence |
| **Rack** | Program multichannel drum and instrument patterns (Chapter 5) |
| **Piano Roll** | Edit notes, velocities and controller data (Chapter 6) |
| **Session** | Launch clips and scenes in a live performance grid (Chapter 8) |
| **Song** | Arrange patterns, clips and audio on a timeline (Chapter 9) |
| **Mixer** | Set levels, routing, sends and effects (Chapter 12) |

The **More** selector opens additional workspaces:

| Workspace | Use it to |
| --- | --- |
| **Drums** | Load and edit samples on the Drum Sampler pads (Chapter 7) |
| **Audio lab** | Record takes and match the tempo of audio files (Chapter 10) |
| **Plugins** | Scan, manage and test plugins, and build effect chains (Chapter 13) |

## The Steps workspace

![The Steps workspace: a note grid with a keyboard at the left and velocity bars below.](screenshots/steps.png)

Steps programs one bar of sixteenth notes for the built-in synth. Each column is a step, each row is a note, and the bars below set how hard each note plays.

| To | Do this |
| --- | --- |
| Draw notes | Click or drag across the grid. A step holds one note, so drawing on another row moves it |
| Erase | Click a note and drag, or right-drag |
| Change a note's pitch | `Shift`-drag it up or down |
| Change velocity | `Alt`-drag a note, or drag across the velocity bars. Right-click a bar to reset it |
| Hear a note | Click a key on the left |
| See other notes | Scroll with the mouse wheel or the scroll bar |

With the keyboard: arrows move the cursor, `Enter` adds or removes a note, `Delete` removes it, `Shift` with up or down changes its pitch and Page Up or Page Down moves an octave.

When the project has a key (set it in Piano Roll > Scale), its notes are shaded and **Snap to key** keeps new and moved notes inside it.

## Transport and tempo

- **Play** starts and stops playback. When **Song mode** is off, Play uses the pattern or clip of the current workspace. When **Song mode** is on, Play always plays the full arrangement.
- **Record** starts recording in the current workspace. **Recording options** sets the count-in, overdub or replace behaviour and latency compensation.
- **BPM** sets the project tempo. Drag or scroll the value, click minus or plus, or click **Tap** repeatedly in time with the music.
- The position display shows the current bar, beat and time signature.
- **Undo** and **Redo** show the name of the edit that they will reverse or repeat. Press `Ctrl+Z` to undo and `Ctrl+Shift+Z` or `Ctrl+Y` to redo.

### The undo history

**Edit › Undo history...** lists every state of the project since you opened it, newest first. If you undo a few steps and then make a different edit, the steps you undid are kept as a branch instead of being lost.

- Double-click a state, or select it and press `Enter`, to go to it.
- Type in **Search the history** to find an edit by name.
- Type a name in **Snapshot name** and click **Name this state** to keep the current state as a snapshot.

The history holds up to 200 states. When it is full, the oldest states that have no name and are not on the current branch are dropped first.

> **Note:** The undo history lasts until you close the project. It is not saved in the project file. To keep a version permanently, use **Save as...** or version history (see Section 14.2).

## The Devices panel

Press `Shift+Tab`, or click the devices button, to switch between the editor and the **Devices** panel. The Devices panel contains:

- The live and step **synth browser**, for factory instrument sounds.
- The **sample browser**, with the **Local** file browser, the **Starter Pack** and the offline **Discover** catalogue.
- The **MIDI** input settings and the **Pad Bank**.

Press `Shift+Tab` again to return to the editor.

## The on-screen and computer keyboard

The on-screen keyboard is a piano along the bottom of the window. It is hidden when you first start Alien Studio. To show or hide it, click the piano button at the top right of the window, to the left of **Audio settings**. The button is green while the keyboard is shown. You can also choose **View › Show on-screen keyboard**.

![The piano button at the top right of the window, to the left of Audio settings.](screenshots/piano-toggle.png)

![The on-screen keyboard, with its octave buttons at the left.](screenshots/keyboard.png)

Click a key to play a note. Click minus or plus to move the keyboard by an octave. The keyboard works in every workspace. Show it when you want to try or record notes, for example in the Piano Roll. Hide it to give the editor more room.

> **Note:** The piano button shows the keyboard. It does not open the **Piano Roll** workspace, which has its own button at the left of the toolbar.

You can also play notes with the computer keyboard:

| Keys | Function |
| --- | --- |
| `A` `W` `S` `E` `D` `F` `T` `G` `Y` `H` `U` `J` | Play the notes of one octave, from C to B |
| `Z` / `X` | Move the keyboard down or up one octave |

The computer keyboard plays notes only when the focus is not in a text field. Hiding the on-screen keyboard does not turn off hardware MIDI input.

## Detached editors and window layouts

You can move any editor into a separate window, for example to place the Mixer on a second monitor.

1. Select the workspace that you want to move.
2. Click the detach button on the toolbar, or choose **View › Detach current view**.

All windows share the same project and transport. To return an editor to the main window, click **Dock into main window** in that window, or choose **View › Dock all views** to return every editor. **Save window layout** stores the current arrangement of windows on this computer. **Reset window layout** restores the default.

## Navigating with the keyboard

- Press `F10` to move the focus to the menu bar. Use the arrow keys to move through menus and `Esc` to close them.
- Press `Ctrl+K` to open the **command palette**. Type part of a command name and press `Enter` to run it.
- Press `Tab` to move the focus between controls.

## Appearance and preferences

The **Appearance** settings change how Alien Studio looks and responds. The settings apply to this computer and are not saved in the project.

- **Theme** sets the colours of the interface. **Graphite (dark)** is the standard theme. The others include **Midnight (dark)**, which is almost black with neon green and magenta, **Light** and **High contrast**.
- **Shortcuts** lists the keyboard shortcuts for the main commands. Select a command and press a new key combination to change it. `Esc` and `Enter` are reserved for dialogs.
- **Mouse wheel moves faders and knobs** controls whether faders and knobs respond to the mouse wheel. Turn it off to scroll lists, the Piano Roll, the Song timeline and waveforms without accidentally changing a value.
- **Open plugin editors in one tabbed window** groups plugin editors as tabs in one window (see Section 13.6).
- **Field Station look for stock effects and synth sounds that have one** opens them with illustrated hardware-style windows in the colours of the theme. It is off to begin with. The controls and the sound are the same. The **High contrast** theme always keeps the standard windows. These have one so far:
  - **Alien Compressor: The Silencers.** The sunglasses show the level going in and out, and the tie lights one stripe for each dB held back.
  - **Alien EQ: 6EQUJ5.** The curve runs over a sheet of faint figures like the printout of the 1977 Wow! signal, which read 6EQUJ5. Here 6EQUJ5 is written, and circled in pen, under the band with the biggest boost, and glows brighter the bigger the boost is. If two bands boost equally, the lower one is marked. When nothing is boosted, nothing is circled. **Top gain** shows that band's gain, and the line at the bottom shows its frequency. The curve is the combined response of the four bands; the **Output** level is not part of it. You can drag the numbered handles, turn the mouse wheel over handle 2 or 3 to change its Q, and double-click a handle to flatten its band, as in the standard window. The faint figures behind the curve are decoration.
  - **Alien Echo: Missing Time.** Each repeat has a hand on the clock. Where the hand points is when the repeat comes (one hour is 0.2 seconds, and repeats later than one turn are not drawn), and a fainter hand is a quieter repeat. Each hand lights as its repeat sounds. **Repeats** counts them until they are 60 dB down, and **Lost time** is how long that takes. The **HP** and **LP** filters can make them fade sooner.
  - **Alien Reverb: Hollow Moon.** The moon is cut open, and the hollow inside is as big as **Size**. Drag the hollow's wall to change Size, or double-click the wall to put it back. Each ring round the light is a tenth of a second later than the one inside it, and is as bright as the reverb still is by then. The rings are as wide as **Width**, and **Mix** sets how many of the city's windows are lit. The trace along the bottom shows how the reverb of one short click dies away: the orange line is the click, and a bar half as tall is 30 dB quieter. It ends when the reverb is 60 dB below its loudest, which is also the time beside **Rings for**. **Damping** makes that time shorter. With **Damping** up, deep bass can ring for up to about half as long again as a click does. The line at the bottom shows how long after a sound the reverb starts, with **Pre-delay** included. The trace is worked out from the settings, so it does not move with the music. The stars, the Earth and the craters are decoration.
  - **Alien Bit Crusher: Blurry Evidence.** A clear night photo is crushed in the same way as the sound. **Bits** sets how many shades the photo can have, and **Reduction** sets how big its blocks are: at 12 samples, each block is 12 dots wide and takes the shade of its first dot, as the effect holds the first of every 12 samples. **Mix** blends the crushed photo with the clear one, so the photo of a new Bit Crusher, which starts with Mix at 0 %, is clear. Above about 8 bits the eye can no longer see the steps between the shades, although the sound still changes a little. **Levels** therefore shows how many levels the crushed sound can have (M stands for million), and the line at the bottom shows how many samples it keeps each second. These two figures describe the crushed sound alone, whatever Mix is. The Bits and Reduction knobs can stop between two whole numbers; the effect and the picture then use the nearest one, so 6.56 bits counts as 7. The small screen shows two turns of a test tone, 128 samples each: the dots are the tone going in, and the line is what comes out with the current settings, Mix included. It is worked out from the settings, so it does not move with the music. The scene, the brackets, the exhibit number and the witness are decoration.
  - **Alien Auto Pan: Erratic Flight.** You look down on a saucer that flies to the side that is louder. At the **LEFT** line only the left side sounds, at the **RIGHT** line only the right, and on the dashed line in the middle both are as loud as each other. The trail under the saucer is where it has been, and is wider where the sound was louder. The dashes above it show where it goes next. The saucer moves whenever the effect is on, playback running or not, and waits where it is while the effect is bypassed. **Depth** and **Mix** set how far it goes to each side, which the line at the bottom shows: 100 % means all the way. **Phase** sets how far apart the two sides are in their sweep. At 180 deg one side is loudest when the other is quietest, so the saucer swings widest. At 0 deg both sides rise and fall together, so the saucer stays in the middle and only the trail gets wider and thinner. The **Sine** and **Triangle** keys choose the **Shape**: a sine turns smoothly, and a triangle flies straight and turns sharply. **Sweep** shows how long one sweep takes, which **Rate** sets. The small screen shows how loud each side is over one sweep, the left as a line and the right as dashes, with a marker where the effect is now. The lines across the big screen and the lights on the saucer are decoration.
  - **Alien Vinyl: Golden Record.** Vinyl plays a worn copy of your sound along with the clean one, and the record shows both. The white ring is the clean sound, which keeps its pitch. The gold groove is the worn copy: it runs further out where the pitch is higher and further in where it is lower. Once round is 1.8 seconds, as on a record at 33⅓ turns a minute. **Mix** sets how much of each you hear, and each is drawn more faintly the less of it there is, so at 0 % only the white ring is left. The two circles show the same thing in per cent. **Wow** is a slow bend in the pitch, a little more than one wave each turn, and **Flutter** a fast one, 12 waves each second. Their small screens show the bend over the same 1.8 seconds, both on one scale in cents (100 cents are one semitone), so you can compare them: at 100 %, Flutter bends the pitch by up to 60 cents and Wow by up to 21. **Bend** is the most they reach together. **Noise** adds a steady hiss. Its small screen shows the shape of the hiss and its average level on the left side; the right side is 1.4 dB quieter. The dust on the record is as thick as the hiss you hear, Mix included. The figures for Wow, Flutter, Noise and Bend describe the worn copy alone, however much of it Mix lets through; at Mix 0 % there is none to describe, and the window says so. The line at the bottom shows how late the worn copy is, which changes as it wavers. Everything is worked out from the settings, so the record does not turn or move with the music. The tonearm, the shine, the stars and the map on the label are decoration.
  - **Alien Vocoder: First Contact.** The lights under the ship are the bands in which the effect listens to the voice (the sidechain input, or the track itself when no sidechain is set). The lights on the ground are the bands of the track's own sound that it lets through. A line joins each pair: when the voice is loud at a top light, the band at the other end of its line opens. Both rows are placed by pitch on the scale along the bottom, which runs from 10 Hz to 25 kHz. The ground lights lie between **Range Lo** and **Range Hi**, and **Bands** sets how many pairs there are. The Bands knob can stop between two whole numbers; the effect and the picture then use the lower one, so 11.6 counts as 11. If Range Hi is below Range Lo, the effect uses the octave above Range Lo, and the picture shows that. **Formant** leans the lines: each step moves the top lights by half a band, and the line at the bottom of the window says how far. A top light stops at the end of the scale, or where the effect can no longer listen. The ground lights are as bright as the share of vocoded sound in what comes out. That share is **Mix** times **Depth**, and **Reply** shows it. The small screen is 0.4 seconds wide. The block is a note one tenth of a second long, and the line is the level that the effect gives a band during and after the note, with the current **Attack** and **Release**. Both pictures are worked out from the settings, so they do not move with the music. **Output** is not in the picture. The ship, the stars and the hills are decoration.
  - **Alien Filter: Saucer Bay.** A radar scope shows what the filter does. Pitch runs from 20 Hz at the left of the scale to 20 kHz at the right, and the lit line is the filter's curve: how much louder or quieter each pitch comes out, from 18 dB louder at the top of the scale to 42 dB quieter at the bottom. Where the filter cuts by more than 42 dB, the curve runs on below the scale to the rim of the scope. The brighter line across the scope is 0 dB, where nothing changes. The saucer is the contact. It sits over the **Cutoff**, as high as the curve is there, and the cutoff is written above it. Drag the saucer sideways to change Cutoff, and up or down to change **Resonance**. The mouse wheel over the scope also changes Resonance, and a double-click puts both back, as in the standard window. The dots on the scope are echoes. Each is as bright as the share of its pitch that the filter lets through, so they go dark where the filter cuts. The beam from the middle of the scope points at the saucer and is decoration. **Mode** and **Slope** are lists beside the scope. The small shape in the top left corner of the glass is the curve of the mode and slope in use, and the slope is written in the top right corner. **Peak** is the highest point of the curve. **Rings on** is how long a short click rings before it is 60 dB quieter: more Resonance makes that longer, and a higher Cutoff makes it shorter. The curve is the filtered sound alone; **Mix** and **Level** are not part of it. The read-out at the top and the line at the bottom both show the cutoff.
  - **Alien Chorus: Saucer Bay.** The Chorus plays your sound again through two voices, one on the left and one on the right, each a little late. The planet is your sound as it came in, and each voice is a craft in orbit round it. The further out a craft is, the later its voice sounds: the three dotted rings are 12, 20 and 28 ms. **Depth** pulls the orbit out of the round, so each craft swings closer and further away as it goes. **Swing** is how far it goes each way from the 20 ms ring. At no Depth the orbit is the 20 ms ring itself. **Rate** sets how fast the craft go round, and the line at the bottom shows how long one trip takes. The right craft is always a quarter of a trip ahead of the left, which is what makes the chorus sound wide. The names in the corner of the glass show which colour is which. The craft move whenever the effect is on, playback running or not, and wait where they are while it is bypassed. The trail behind a craft is where it has just been. **Mix** fades from your sound to the voices: the two bars beside it show how much of each you hear, and the craft glow brighter the more of the voices there is. On the **Reading** screen, **Closest pass** and **Farthest pass** are the shortest and the longest delay of a voice on its trip. **Pitch bends up to** is the furthest a voice's pitch is pulled away from your sound's: a voice plays a little flat while it moves away and a little sharp while it comes back, and more so with a faster Rate or more Depth. The small screen shows both voices at once. The dot is further right the later the left voice is, and higher the later the right voice is, on the same scale from 12 to 28 ms. Over one trip it goes round the circle, which grows with Depth. On the dashed line both voices are as late as each other. The stars, the planet's belt and the glow are decoration.
  - **Alien Limiter: Roswell Bench.** The ceiling is a red hangar door with a striped bumper, and the number on it is **Ceiling** in dB. Under it the bars are the level leaving the Limiter over the last four seconds, the newest on the right, on a scale from 0 dB down to -48 dB. A bar with a red cap is one where the Limiter held the sound back. The **Held back** screen on the right shows by how much, hanging down from 0 to 12 dB, and the read-out at the top is the newest of those. **Ceiling**, **Gain** and **Release** are knobs, and **True peak** is the switch under them; the note below it says whether only sample peaks are held or the level between samples too. The bars empty when no sound runs. The drawing has no other controls, because the Limiter has none (no look-ahead, link, colour or mix settings).
  - **Alien Utility: Roswell Bench.** A patch bay cabled to a parked craft. **Gain**, **Balance** and **Width** are knobs, and **Flip L**, **Flip R** and **Mono** are the switches under the jacks, lit while they are on. The two meters on the right show the level leaving the Utility on the left and on the right, from -48 dB to 0 dB, and the read-out at the top is the louder of the two. The meters fall when no sound runs. The drawing's Bass Mono, left and right trim, Delay and Swap are not there, because the Utility has no such settings; the drawing's Pan is **Balance**.
  - **Built-in synth, sine, saw and square sounds: Mothership.** **Edit synth** (see Section 13) opens these sounds as the underside of a saucer, with **Cutoff** as its core. The volume envelope is on the left, and the filter envelope is on the right. The corner panels hold the second layer, the two LFOs, the four modulation slots and the synth's own effects (**Atmosphere**). The saucer has every control of the standard window, and each value has its unit. Click a value to type a new one, with or without the unit: `2.4 kHz`, `2400` and `2.4k` all work. The lights round the rim are one note, drawn from its start at the top to its end at the bottom. On the left, a brighter light is a louder part of the note. On the right, a brighter light is a filter envelope that is further open. The lights share out the length of the note, so a very short attack can fall between two of them, and the time a key is held is always drawn as 30 % of the note. The thin line round Cutoff shows how far **Filter env** moves the filter when its envelope is fully open. Each LFO screen shows one turn of the LFO, from the start of a note. All of this is worked out from the settings, so nothing moves with the music. A part that changes nothing at the moment is grey, but you can still set it: the second layer while its wave is **Off**, the filter envelope while **Filter env** is 0 and no modulation slot uses it, an LFO that no slot uses, **Rate** while **Chorus** is 0, and a modulation slot without a source, a target or an amount. **Wave / FM** and **Pulse width** do nothing to these three sounds, so a slot with one of those targets is grey too. The stars, the glow under the saucer, and the seams and screws in its metal are decoration.
  - **Built-in synth, struck sounds: Debris Field.** **Edit synth** opens a struck sound as four pieces of wreckage adrift in space. Click a piece to choose what is struck: **Wooden bar**, **Metal bar**, **Glass** or **Membrane** (a drum skin). The **Material** list above the screen does the same. It has the keyboard focus after a click on a piece, so the arrow keys step through the materials. The screen shows the tones of the chosen material, as **Audition C4** plays them. The number under each peak is its pitch, as a multiple of the note (`×1` is the note itself). Pitch runs from left to right, with the same distance for every octave. The height of a peak is how loud its tone is when the mallet leaves the material, in decibels below the loudest tone. The filter is included, so **Cutoff** and **Resonance** change the peaks too. A tone more than 60 dB below the loudest is grey and has no peak. The three fills inside a peak show what is left of the tone 0.1, 0.3 and 1 second later, and the time under its pitch is how long it takes to fall to about a third (37 %). Higher tones die sooner, most of all in wood. **Hardness** is the mallet: a harder one brings out the higher tones, and so does a harder hit on the key. **Ring time** is how long the lowest tone rings, and the others follow it. While you hold a key, the material rings until it dies away by itself. When you let go, **Release** fades out what is left. A long **Attack** hides the strike. The screen does not show the volume envelope, the second layer or modulation. **Voice**, at the top of the window, turns to the controls that every sound has (the envelopes, the second layer, the LFOs, modulation and the effects), laid out as in Mothership. **Sound** turns back. On very high notes, tones above the range of the audio device are left out. The figures are for a sample rate of 48 kHz; at another rate only tones more than 45 dB below the loudest differ noticeably. The shape and width of the peaks, the stars and splinters, and the look of the wreckage are decoration. Values can be typed as in Mothership.
  - **Built-in synth, wavetable sounds: Tractor Beam.** **Edit synth** (see Section 13) opens these sounds as a saucer that lifts a cow. The beam holds one line for each frame of the wavetable, with frame 1 at the bottom: five in the built-in table, and one to eight in a table of your own. Each line is two cycles of the wave that the synth plays for middle C, before the filter. The cow floats at the **Position**, and the bright line under it is the wave you hear there. Drag the cow up or down to change Position. The cow can stop between two frames, and the bright line is then a blend of both. The upper screen names the two frames and shows how much of each is in the blend, and the lights on the saucer show the same: there is one light for each frame. The arrow beside the scale shows where **Sweep** takes the position, and it stops at the ends of the table, as the sweep does. A sweep slows down as it goes, so the lower screen shows when it is 95 % of the way there, which is three times **Sweep time**. This page also has the filter's **Cutoff** and **Resonance** and the volume's **Attack** and **Release**. The controls that every sound has (the whole volume and filter envelopes, the second layer, the LFOs, the modulation slots and the effects) are on Mothership's page: use the **Sound / Voice** switch at the top to turn to it and back. Modulation slots, pressure and slide can also move the position while a note plays, but the picture does not show that. The panel at the bottom right is for drawing a table, and everything about drawing is amber. Drag across the bars to set the 64 harmonics of one frame, and use the slider to choose the frame. The line of that frame in the beam is amber too, with **Drawing** and its number beside it. The frame you draw and the position you hear are separate settings. While the built-in table plays, the bars are grey, because they are not what you hear: draw on them to start a table of your own. A part that changes nothing at the moment is grey, but you can still set it: **Position**, **Sweep** and the cow while the table has one frame or all its frames are the same, **Sweep** when the position is already at the end it sweeps towards, and **Sweep time** while there is no sweep. The stars, the planet, the hills, the light of the beam and the saucer itself are decoration.
  - **Built-in synth, operator FM sounds: Crop Circle.** You look down on a field with one crop circle for each operator of the **Routing**, and stalks that run from an operator to each one it bends (modulates). The figure under a circle is its exact ratio, and beside it stands whether you hear the operator or which ones it bends. Operators that you hear have one colour and operators that bend another have a second one. The size of a circle follows **Level**, which means two things. For an operator that you hear, Level is its loudness: at half the Level, half the area above the smallest size is left. For an operator that bends another, Level is how far it bends it. The synth squares that Level, and the circle does too, so at half the Level a quarter is left. The size is for a note played at full velocity; a softer note is bent less. The rings in a circle show its ratio: none at 0.25, and one more each time the ratio doubles, so 1 has two rings, 2 has three and 32 has seven. **Feedback** sends the highest operator back into itself, and the loop at its shoulder grows with it. Click a circle to choose its operator, or choose it in the **Operator** list. Its knobs then take the colour of what it does, and the screen above **Attack** draws its own envelope through one note; at the dashed line the key is let go. The time a key is held is always drawn as 30 % of the note. An operator that changes nothing at the moment is grey, but you can still set it: one with Level at 0, and one that only bends operators that you cannot hear. Like Mothership, the picture is worked out from the settings, so nothing moves with the music. The rows of crop, the swirl and the dots round the chosen circle are decoration. This page has the controls that only operator FM has, with **Cutoff** and **Resonance**. The others (the volume and filter envelopes, the second layer, the LFOs, the modulation slots and the effects) are on Mothership's page: use the **Sound / Voice** switch at the top to turn to it and back. The volume envelope there still shapes the whole note.
- **Language** sets the language of the user interface, English or Español.
- An option to colour tracks automatically when you rename them (see Section 8.7).
- **Note colours** gives each note name its own colour on MIDI note blocks; **Default note colours** puts them back (see Section 6.3).
