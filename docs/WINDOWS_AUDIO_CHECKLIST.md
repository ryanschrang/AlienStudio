# Windows audio verification

Status: NOT RUN on physical Windows hardware for this change.
Automated offline rendering verifies generated samples, not an audible output,
USB driver behavior, latency, dropout rate, or GUI appearance on Windows.

Record: commit/build, Windows version, audio interface, driver type/version,
sample rate, buffer size, MIDI controller, display scale, and pass/fail notes.

1. Launch with a working default output. Confirm audible sound and correct device.
   Separately test PR #22 with an unavailable output: a useful warning appears;
   close during startup and verify no crash. Never call it verified before merge
   and hardware testing.
2. Create equal-pitch clips on two Session tracks. Choose Lead and Bass, pan them
   left/right, launch together, and confirm distinct sounds in the two speakers.
   Add chords exceeding 16 notes to one track; the other must keep sounding.
3. Change volume/balance during playback. Listen for clicks and dropouts. Mute,
   unmute, solo one track, solo two, and mute a soloed track. Confirm meters follow
   track output. Live keyboard input intentionally bypasses Session mute/solo.
4. Change a track preset: held notes finish with their old patch; new notes use
   the new sound. Stop, switch mode, Alt-Tab while holding keys, disconnect MIDI,
   and restart the audio device. Check for stuck notes and recoverable playback.
5. Import stereo WAV/MP3; confirm balance/mute/solo also affect audio clips. Clips
   are one-shots; they must not be presented as tempo-warped loops.
6. Save/open a v3 project with different settings on all tracks. Open an older
   v1/v2 project; each track inherits its saved global preset. Confirm note data.
7. Save portable into a new project folder. Close the app, move that whole folder,
   temporarily rename the original source-audio directory, and reopen the copy.
   Confirm every clip plays. Save normally and reopen again. Restore original
   directory names afterwards. Do not delete the user's source recordings.
8. Test missing source media and a non-writable destination. Collection failure
   must leave any existing project usable. Test names with spaces/Unicode and
   different source files with identical filenames.
9. Check Mixer and top-bar controls at 960x650 and 100%, 150%, 200% display scales.
   Tab/text entry must work without accidental notes; controls must remain usable.
10. Listen for at least 15 minutes across representative sample rates/buffers,
    noting underruns, CPU use and audible defects. Log failures with exact steps.
11. Missing audio: import a WAV into a Session clip and load a drum-pad sample,
    Save, close, then rename the folder holding those files and reopen. The project
    must open; the clip tile must be dark red with the file name, the status line must
    say audio is offline, and the clip/pad must be silent (no crash, no noise).
    Press Relink audio, choose the renamed folder, and confirm the clip and pad play
    again. Undo once: both return to offline. Save while offline and reopen: the
    original paths are still remembered. Try a folder with two same-named files in
    different sub-folders and confirm the one in the matching folder layout wins.
    Save portable while audio is offline: it must refuse and name the file.
12. Master volume and gain staging: play a busy project and a project saved with
    an earlier build; built-in sounds and audio clips should be about 6 dB louder
    than before and not distorted at unity. Sweep the Master fader 0-400% while
    playing (listen for clicks), double-click it to return to 0 dB, and confirm the
    master meter's red clip light comes on when the mix is pushed hot and that
    the output then sounds soft-clipped rather than harshly chopped. Save, reopen
    and confirm the fader position is restored; Undo/Redo it; export a WAV and
    confirm the file level matches what you heard with the fader at that position.
13. Count-in and metronome: with playback stopped, press Record on an empty clip
    with the default one-bar count-in. Four clicks should sound, the first one
    higher; playback of a clip with a note on beat 1 must then start exactly on the
    beat after the fourth click (no gap, no early start). Repeat with Off and 2
    bars, at 60 and 200 BPM, and cancel with Play/Stop during the count-in. Switch
    the metronome on while a clip plays: clicks follow the tempo, accent every bar,
    ignore the Master fader, and are absent from an exported WAV and from an Audio
    lab take. Try Low/Medium/High.
14. Latency compensation (the one check that needs your ears): on an empty clip
    with the metronome on, record about eight bars of steady quarter notes on the
    click with a USB MIDI keyboard, once with the typing piano. Open the Piano Roll
    and zoom in: notes should sit on the beat lines within roughly one audio block
    (about 11 ms at 48 kHz). If every note is consistently early or late, use
    Record options > Latency compensation (positive = earlier) and repeat; write
    down the device, driver (WASAPI / ASIO), sample rate, buffer size and the
    offset that was needed. A different device or buffer size needs a new value.
15. Monitoring: while recording, the notes you play should sound through the
    selected track's own instrument (try a synth preset, a drum-sampler track and a
    VST3 instrument track), follow that track's volume/mute, and stop cleanly when
    the take ends, even with a key still held. Outside a take the Device rack synth
    should be used again.
16. Overdub, replace and undo: record a second layer over a clip that has notes
    (existing notes keep playing and stay in the clip), then record in Replace mode
    (old notes silent during the take, gone afterwards) and Undo each: the clip
    returns to exactly how it was in one step. Also: stop playback mid-take, start a
    New project and Open another project mid-take, change tabs mid-take, unplug the
    MIDI keyboard with a key held, record into a clip that is not playing (it should
    launch on the next bar), and record more than 1024 notes (status bar should say
    the clip is full). Nothing should hang, stick, or change the wrong clip.

17. Stock effects, listening: add each stock effect from Plugins > stock FX to a track
    and to Master FX. EQ: sweep each band's gain and frequency with the mouse while
    playing; no clicks or zipper noise; the curve matches what you hear (boost
    a band at a known frequency on a tone). Compressor: with a drum loop, lower the
    threshold until the meter moves; attack/release should change the punch audibly;
    Mix at 50% should keep the transients. Reverb: tail should fade smoothly, Size and
    pre-delay audible, and an exported WAV must include the whole tail. Delay: free time
    and Tempo sync at several BPMs (change tempo while playing); ping-pong alternates
    ears; feedback at maximum stays stable. Limiter: push Gain up on a loud mix; the
    output meter must never pass the ceiling, including in the exported WAV.
    Transient Shaper: on a drum loop, compare positive/negative Attack for punch and
    positive/negative Sustain for decay length. Defaults and 0% Mix should sound dry;
    keep headroom for boosts. Check stereo image, automation sweeps, bypass, saved
    controls and WAV export. Listening and hardware acceptance are still pending.
18. Stock effects, project and rack behavior: put several effects on a track, Move FX
    up/down, Bypass, Remove and Undo each; Save, close, reopen and confirm every
    knob position returned. Save portable and reopen. A track with a limiter must stay
    in sync with the other tracks (play two identical clicks, one with the limiter);
    exported WAV length and alignment must match what you heard. Open the editor of
    two effects at once and move knobs while playing.
19. Stock effects, load: add eight effects to each of several tracks (reverbs and delays
    are the heaviest) and watch CPU and dropouts at 44.1/48/96 kHz and small buffers.
    Change the audio device's sample rate with effects loaded and confirm the delay
    times, reverb size and limiter latency still sound and line up correctly.
20. Channel Rack, feel: open the Rack view. Paint a four-on-the-floor kick, a clap on 2 and 4
    and eight hats while it plays (Play button). Painting, erasing and dragging across rows must
    feel immediate, the playhead must stay on the beat at 60/120/200 BPM, and clicking a name
    must sound at once even while stopped. Try 16/32/64 steps at 100%/150%/200% display scaling
    and the minimum window size; 16 channels must scroll and nothing may overlap.
21. Channel Rack, sound: compare each built-in sound (kick, snare, clap, closed/open hat, tom, rim,
    cowbell) at velocities 20/64/127; draw velocity, pan, pitch and chance with the graph and
    listen for the right result; chance should vary hit to hit. Set swing to 0/33/66% and
    confirm every second sixteenth moves later. Closed and open hat in the same choke group
    must cut each other; mute, solo and volume 0 must be silent without clicks.
22. Channel Rack, routing: send a channel to Track 1 and confirm that track's fader, pan,
    mute, solo, meter and FX affect it (and the master does not double it); route to the master
    again. Delete or reorder that track and confirm the channel moves with it or falls back
    to the master. Use a VST3 instrument track as the destination and confirm both the
    instrument and the rack are heard.
23. Channel Rack, samples and files: load a WAV and an MP3 into channels (long, mono and
    stereo, 44.1 and 48 kHz) and confirm they play at the right speed. Save, close and reopen
    (also Save portable). Rename or move the sample file, reopen: the channel should be silent
    and labelled Missing; Relink audio should repair it. Undo/redo through steps, knobs,
    patterns, channel moves and sample loads.
24. Channel Rack, transport and safety: switch tabs, stop and start while hits are ringing,
    change patterns and lengths while playing, edit steps while playing, and change the audio
    device and its sample rate. Nothing may stick, click badly, hang or play on after Stop;
    note any one-block glitch when moving channels or changing sounds during playback.
    Confirm that the rack is silent in Song mode and in Export WAV unless patterns have been
    placed on the Arrangement timeline's pattern lanes (items 25 to 34).
25. Arrangement timeline, placing: on the Song tab, double-click empty spots in several track
    lanes and in a pattern lane; right-click an empty spot and pick a clip or pattern; use
    Place... Confirm each lands where clicked, on the grid, with the right colour, name and
    contents (notes, waveform or steps). Place past the end of the song: the song must grow.
    Open the clip by double-click (Piano Roll, Session, Rack) and edit it: every placed copy
    must change with it.
26. Arrangement timeline, mouse editing: move, resize, trim the left edge, Ctrl-drag copy and
    drag a pattern clip between lanes; Alt must ignore the grid. Draw selection boxes in empty
    space (also with Shift held), Shift/Ctrl-click and Ctrl+A. Everything under the pointer must
    follow it without lag at 100%/150%/200% scaling and the minimum window size, and every
    drag must undo and redo as one step.
27. Arrangement timeline, keyboard: Delete, Ctrl+X/C/V/D/A/G, Ctrl+Shift+G, S or Ctrl+E,
    M, L, K, arrows (with and without Shift and Ctrl), Home/End, Space, +/-, Ctrl+0.
    Confirm the typing piano does not sound while the timeline has focus for these keys, that
    typing in a text box (e.g. renaming a marker) is not hijacked, and that Ctrl+Z/Y/S/O/N
    still work.
28. Arrangement timeline, zoom and scrolling: wheel, Shift+wheel, Ctrl+wheel (zoom keeps the
    point under the pointer), +/-, Fit song, scroll bars and trackpad gestures with a 4-bar,
    64-bar and 512-bar song (and one of several thousand bars) and 1 to 16+ tracks. The ruler, clips, markers, loop strip and
    playhead must stay aligned and legible, with no flicker or runaway scrolling. Follow
    must keep the playhead in view during playback and let go when you scroll yourself.
29. Arrangement timeline, playback from anywhere: click the ruler at different positions while
    stopped and while playing; press Play and Stop and Play again. Playback must begin at the
    cursor (stopped) or jump there at once (playing) with no stuck notes, hung hats or
    dropouts. Start in the middle of a held MIDI note, a long audio clip and a pattern clip
    that begins before the cursor: audio and notes must be right (notes already started are
    not expected to sound), and the rack must stay on the beat.
30. Arrangement timeline, loop range: set the loop by dragging, move it, resize each end,
    double-click for one bar, turn it on and off with L and the Loop button while playing.
    The wrap point must be gapless and in time with the metronome at 60/120/200 BPM, with
    notes, audio and rack patterns restarting correctly and nothing hanging over the wrap.
31. Arrangement timeline, markers: add (K, double-click, menu), rename, move, recolour,
    delete, jump with Ctrl+Left/Right and click-to-start. Names must be clipped, never
    overlap the ruler, and survive save and reopen. Add well over 30 markers.
32. Arrangement timeline, rack on the timeline: layer patterns on two and four pattern
    lanes, change a pattern's steps while the song plays, send channels to Tracks, mute/solo
    tracks, and compare live playback to Export WAV (whole song and loop range) at 60/120/200
    BPM. Level, timing, swing, choke groups and tails after the last clip must agree.
33. Arrangement timeline, edits while playing: move, delete, split, paste, nudge, mute, change
    the song length, undo and redo during playback. Playback must continue without a restart
    or a stuck note; note any one-block glitch.
34. Arrangement timeline, projects: save and reopen (also Save portable) a song with every
    kind of clip, a loop and markers. Open a project made with the earlier bar-based
    arrangement (v5 to v7): each old region must appear as a clip at the same bar and sound
    the same. Delete a track or scene that has clips on the timeline, then undo.
35. Arrangement timeline, long streamed audio: place a clip too long to decode (over
    128 MiB, e.g. a one-hour WAV) on the timeline, split it, trim its front and place it more than
    once. Press Play at the start, from the middle of a region and just before one begins, and
    jump around with the ruler. Audio must start on time and in sync with other tracks, with no
    dropouts or stuck audio; stop and restart often. Then Export WAV (whole song and a loop range)
    and compare it with live playback; cancel an export; rename the source file and export again
    (it must stop with a message before writing anything).
36. Song tab and Song mode: check the top bar at 960x650 and at 100/150/200% scaling: six view
    buttons (Steps, Piano Roll, Session, Song, Mixer, Rack), Song mode and More... all readable,
    the clock still shows bar, beat and tempo. Place a drum pattern, a MIDI clip and an audio
    clip in the Song. Turn Song mode on and press Play from Steps, Piano Roll, Session, Rack and
    Song: the same song must play from each, in time, and the clock must follow the song. Switch
    views and toggle Song mode while playing: no stuck notes or hung hats. Turn Song mode off:
    each view plays its own pattern or clips again. With an empty Song, press Play in Song mode
    and confirm the status bar explains why it is silent. Press Record with Song mode on: it must
    turn off and the take must record as before.
37. Song clip list and new clips: open the Song. Drag a Channel Rack pattern from the list to a
    pattern lane, and a Session clip onto the lanes (it must land on its own track whichever lane
    the pointer is over), at several zoom levels and with Snap on and off; watch the ghost and the
    help line. Drop outside the lanes and press Esc during a drag: nothing is placed. Double-click
    a row: it goes to the play position. Double-click a lane of a track with no clips: a new empty
    four-bar clip appears; double-click it, write notes in the Piano Roll, return to the Song and
    play it. Make clips until the Session grows a scene (look at the Session view), then undo: the
    clip and the scene must go together. Hide and show the list with Clips at 960 x 650.

## Results

No physical-device results supplied yet. Fill in the environment and actual
observations above before marking this milestone hardware-verified.

## Drum sampler addition (hardware results still NOT RUN)

Load samples into two tracks, audition all eight pads, and sequence pitches 36–43
at different velocities. Confirm pads 3/4 choke one another, repeated hits overlap,
and empty pads remain silent. Route a USB controller to each kit, release notes,
change route, disconnect, Stop and panic; no old sample should remain playing.
Save portable, move its folder, reopen, and verify kit samples and instrument
selection. Check the browser and pad buttons at the minimum window size.

## Arrangement and Audio lab (hardware/UI results still NOT RUN)

- Check track-colored regions and Audio lab cards at 960x650 and 100/150/200%
  scaling. Check focus, text readability, selected pad/region states and meter.
- Arrange (on the Song tab) MIDI, drums and stereo audio with gaps. Compare live playback to exported
  WAV at 60, 120 and 200 BPM. Verify region boundaries, exact ending, Stop/restart,
  mute/solo/pan, cancelled export and unwritable output paths.
- Enable one input, record voice/instrument, Stop & save, launch the captured clip.
  Repeat with stereo inputs carrying distinct signals. Check input meter, source
  channels, saved WAV sample rate and no unrequested monitoring/feedback.
- Song view: enable several inputs in Audio settings (an interface with 4+ inputs if available). Arm tracks on
  different mono inputs and a stereo pair; confirm each header meter follows only its own input and that
  Auto/In/Off monitoring behave as labelled. Measure round-trip monitoring latency at 64, 256 and 1024-sample
  buffers. Monitor a microphone through speakers at low volume only: check that Off and disarming stop it at once.
  Disable an input a track uses and confirm the header warns and the track stays silent.
- Song view takes: arm two tracks (one mono, one stereo) and press Record from stop with a one-bar count-in;
  play along with a click-heavy part, stop, and confirm both takes appear on their lanes in time with the song
  (play them back against the original). Measure the offset of a loopback cable (output to input) take at 64,
  256 and 1024-sample buffers; it should be within a millisecond or two, otherwise note the reported device
  latency and the Audio input latency offset that fixes it. One Undo removes both takes; Redo brings them back.
  Turn on punch, set the loop markers, start two bars earlier and confirm only the loop range is recorded and
  the take stops at the punch-out while the song plays on. Change the audio device during a take and close
  the app during a take: the captured audio must be kept (placed, or left on disk for Recover takes).
- Record past 60 seconds and manually stop; disconnect/reconfigure the input during capture; close
  the main window during capture. Each must stop safely and save captured frames.
  Test an unwritable destination: preparation fails before capture. A mid-take write failure retains the partial WAV for Recover takes.
- Warp a known-BPM drum loop, vocal and stereo mix to slower/faster project tempi.
  Compare pitch, stereo image, transients and exact duration against the original.
  Exercise cancellation, invalid ratios, long source files, silence and near-full
  session memory. Reimport the original before comparing another ratio.
- Save portable with recorded/warped clips, move folder, reopen and export.
  Changing project tempo must not claim to live-warp already rendered audio.


## Integrated VST3 hosting (manual checks still required)
- Scan one installed x64 instrument and one stereo FX; verify the cached list on restart.
- Scan an invalid/crashing bundle; verify the main application survives and logs the failure.
- Sequence the instrument from Session and Arrangement; route external MIDI from Drums.
- Open/close native editors, move/bypass/remove FX, test master FX and transport stop.
- Save/reopen including native parameter changes; test missing-plugin placeholders and undo.
- Compare live playback with exported WAV, including latency-reporting FX and reverb tails.
- Test 44.1/48/96 kHz, varying device buffer sizes, and input/output device changes.
- Save portable, remove original source audio, undo/redo, save/reopen; verify collected media.
- Start an autosave then New/discard/quit; verify discarded recovery does not reappear.
- Repeat recording/warp/listening checks. Recording has no one-minute cap; tempo warping also streams long source files from disk.


## Long disk recording
- Record mono/stereo for at least 5 and 30 minutes at 44.1/48/96 kHz; check duration and beginning/end audio in another editor.
- Monitor process memory: capture storage should stay constant while the WAV grows.
- Test disk full, permission failure, a slow/removable drive and input-device stop; inspect the saved prefix or retained partial file and error message.
- Interrupt the app during a test take, restart, choose Audio lab > Recover takes; inspect recovered duration and channels. Test an existing destination collision without replacing it.
- Record beyond the 128 MiB decoded-clip budget (about 6 minutes of stereo at 48 kHz); verify the take appears in its Session cell and plays, and again after reopening the project. Do the same with a recovered take and a tempo-matched copy that long.
- Test a take beyond 4 GiB on a suitable filesystem and verify RF64 compatibility. This physical long-duration case has not been verified locally.

## Long tempo warping
- Choose a recording longer than one minute directly in Audio lab > Render tempo match; render at 0.5x, 1x and 2x duration ratios. Check duration, pitch, stereo image and grain-boundary clicks.
- Render a source/result beyond Session decoded-memory budgets. Confirm the WAV saves with a clear disk-only message and capture/render working memory stays bounded.
- Cancel midway; confirm no final WAV or abandoned partial/journal remains. Try an existing target, a missing source, and a full/slow drive; preserve all source and existing destination audio.
- Confirm RF64 long sources/results work in Windows and an external editor. Physical multi-hour rendering and listening remain manual checks.

## Piano-roll ghost notes (T1-06)
- Put MIDI clips on three tracks in one scene (one a one-bar loop, one four bars) plus an audio clip, and a clip on the first track in another scene. Open the first clip and choose Edit > Ghost notes > Other clips in this scene: the other MIDI clips show as dim grey notes, the one-bar clip repeating across the loop; the audio clip shows nothing. The footer counts the ghost notes.
- Switch to This track's clips in other scenes, then Off; confirm the ghosts change at once, and that the menu shows a tick on the current choice. Select another clip and confirm the ghosts follow it.
- Click, drag, right-click and Shift-drag over ghost notes and press Ctrl+A: only the open clip's notes are created, moved, erased or selected. Toggling only ghosts adds no Undo step and does not mark the project as changed.
- Edit another clip (Session paste/clear, record a take into it, undo) while a clip is open; confirm the ghosts update. Link a cell to the open clip and confirm its notes are not ghosted twice.
- Save and reopen: ghost notes start Off (the setting is not saved). Open a Channel Rack note row; it shows no ghosts. Listen during playback to confirm ghosts are silent and nothing else changes. These real-menu and listening checks remain manual.

## Piano-roll multi-clip editing (T1-06)
- Put one-bar MIDI clips on three tracks in one scene, and a two-bar clip on a fourth. Open the first, choose Edit > Ghost notes > Other clips in this scene, then Edit them with this clip: the three one-bar clips' notes are all editable, each other clip's notes in its track's colour; the two-bar clip stays a dim ghost. The footer says "editing 3 clips".
- Move, resize, delete and change the velocity of notes from each clip while the scene plays: each change is heard in its own track at once, with no stuck or doubled notes. Draw and paste notes: they go to the open clip. Undo once: the whole gesture is undone in every clip it touched; redo brings it back.
- Switch to This track's clips in other scenes: this track's one-bar clips are edited together, coloured by scene. Freeze one track, or record into a clip: that clip is left as a ghost. Link two cells in the scene: their notes appear once.
- Session > Clear clip clears only the open clip. Turn Edit them with this clip off: only the open clip is editable again. Save and reopen: the setting starts off and every clip has the notes you left it with.

## Piano-roll note split (T1-06)
- In Session and a Channel Rack note row, select a chord with different note lengths, click its middle on the ruler and choose Edit > Split selected notes at cursor. Both halves stay selected, adjoining at the cursor with pitch, velocity and probability preserved. Unselected notes stay unchanged.
- Undo/redo once restores the whole chord and selection. Repeat at a note start/end, at loop boundaries, with no selection and near the note-capacity limit; confirm no partial split or extra undo step on refusal.
- During playback and note audition, split and undo; listen for retrigger at the cut and confirm Stop releases every note. Probabilistic halves are separate notes. These hardware/listening and real-menu checks remain manual.

## Piano-roll transpose (T1-06)
- Select a chord in Session and a Channel Rack note row. Use the piano-roll Edit menu's semitone and octave actions; confirm only selected pitches change and one Undo/Redo restores the whole chord.
- Focus the note grid and press Shift+Up/Down; confirm octave movement. Shift+Left/Right must still resize. Focus a text field and confirm these keys do not transpose notes.
- Include pitch 0 or 127 in a selection and transpose past the boundary; confirm the entire selection stays unchanged and no undo step is added.
- During playback and note audition, transpose and undo; listen for the updated notes and confirm stopping releases all held notes. These listening checks remain manual.

## Song view fades and crossfades
- Alt-drag the body of a decoded and a long streamed audio clip: right reveals later source audio, left reveals earlier audio and stops at source start. Check the waveform follows while clip position, length, fades and gain stay fixed. Repeat with several selected audio clips plus MIDI/pattern clips; only audio sources slip.
- Undo/redo each slip as one step, cancel with Esc, and release Alt before the mouse button. Check normal audio movement still works, adding Alt after beginning a move bypasses snap, and Alt-dragging edges/top-corner handles still trims/edits fades.
- During playback, slip a clip across a tempo change, then stop and export; compare the heard source position with the waveform and exported WAV. These listening checks remain unverified until recorded with device/driver, rate and buffer size.
- Drag the fade handles of an audio clip with a real mouse at 100% and 150% display scaling; check the handles are easy to grab and do not get in the way of trimming.
- Listen to fade ins/outs and to a one-beat and a one-bar crossfade between two different recordings: no click, dip or level jump at the join. Repeat with a long (streamed) recording as the first clip.
- Start playback inside a crossfade, loop over one, and export a WAV containing one; compare the export with what was heard.
- Fade shapes: right-click an audio clip and try each Fade-in shape and Fade-out shape on a sustained sound (Linear, Equal power, Slow, Fast, S-curve): each drawn curve matches what you hear, Slow stays quiet longer and Fast comes up at once. Set a Crossfade shape between two recordings: Equal power keeps the level steady, Linear dips slightly in the middle, S-curve hands over smoothly. Apply a shape to several selected clips at once and undo it in one step. Save, reopen and export: the shapes are kept and the export matches playback; an older build refuses the file.

## Song tempo changes
- In the Song view, double-click the ruler at bar 5 and enter 90; add another change at bar 9 (140). Play from bar 1 with the metronome on: the click and every MIDI, drum and Channel Rack part change speed exactly on those bars, with no stuck or doubled notes.
- Place a recorded vocal or long audio clip across a change: it plays at its own speed with no jump, click or pitch change; a clip placed after the change starts on its bar.
- Loop a range that contains a change and listen to several passes; seek and start playback inside the faster and slower sections.
- Record a take across a change with a count-in; check it lines up with what was played.
- Export a WAV and stems of a song with tempo changes and compare them with playback; freeze a track, then add a tempo change and check it is unfrozen.
- Load a VST3 tempo-synced effect (a synced delay or LFO) and check it follows the new tempo after each change.

## Loop recording
- Loop two bars, arm a track and record four or five passes while singing or playing something different each pass; stop part-way through a pass.
- Check the song plays the last full pass, the Takes panel lists every pass (including the short last one), and comping a range from an earlier pass plays that pass's audio in time.
- Repeat with a count-in, with punch on, at 44.1 and 96 kHz, and with a large audio buffer: each pass lines up with the beat (latency compensation), with no click or gap at the loop start.
- Undo removes every pass in one step; redo brings them back. Record a long session of short loops until recording stops by itself after 64 passes.

## Take lanes
- After a loop recording, click the small take-count button in the track's header (or right-click the header and choose "Show take lanes"): one lane per pass opens under the track, in recording order, each with its waveform at the loop's position; the last pass is drawn bright and labelled "(playing)".
- Drag across part of an earlier pass with a real mouse: the dragged range is outlined while dragging, and on release that part plays from the earlier pass, in time, with no click at either edge. The pass's lane now shows that part bright and the last pass shows the rest. One Undo returns to the previous comp; the passes are unchanged.
- Right-click a lane: "Play this take" puts the whole pass back; "Play this take in the loop range" comps only the loop; "Forget take" removes the lane (Undo brings it back); "Hide take lanes" closes them. Check the Takes panel stays in step.
- With lanes open, scroll, zoom, drag clips on the rows below, place clips by double-click, and add tempo and time-signature changes: the rows, rulers and lanes stay lined up. Reopen the project: lanes start closed (they are not saved).

## Song time signatures
- In the Song view, right-click the ruler at bar 5 and choose "Time signature from bar 5...", enter 3/4; add 6/8 at bar 9 and 7/8 at bar 13. The ruler numbers, beat lines and the transport clock follow each bar's meter.
- Turn the metronome on and play through the changes: the accent falls on each bar's first beat, 3/4 clicks three quarters, 6/8 clicks six eighths, with no doubled or missing click at a change or a loop wrap.
- Record with a two-bar count-in starting in a 3/4 or 6/8 section: the count-in has that meter's beats and recording starts on the next downbeat.
- Load a tempo-synced VST3 that shows bars or uses the time signature (an arpeggiator, a step LFO): it follows the meter changes.
- Change a meter under existing clips: they keep their positions; snapping to bars and beats, Shift+arrow nudging and looping a bar use the new bar lengths. Save, reopen and undo restore everything.

## Sidechain
- Put a kick pattern on one track and a sustained bass or pad on another. On the bass track add the stock Compressor, then Plugins > Sidechain... > Key from the kick track. Play: the bass ducks on every kick and recovers between them; lower the threshold or raise the ratio to hear it more.
- Move tracks and check the key follows the kick; delete the kick track and check the compressor is unkeyed (its slot no longer shows "keyed by").
- Save, reopen and undo; export a WAV and compare it with playback.
- Load a VST3 compressor or gate that has a sidechain input and key it from a track the same way; check it reacts (untested so far).
- Gate: put a sustained pad through the stock Alien Gate on its own track, key it from a hi-hat track and play: the pad chops in time with the hats. Change Hold, Release and Range and listen; a level hovering near the threshold must not chatter.
- Post-fader key: route a bass and a pad to a bus, put a compressor on the bus keyed by the kick track "after its fader", then pull the kick's fader down: the ducking stops. Keyed by the kick "before its FX", pulling the fader down keeps the ducking.
- Bus and return keys: on return A (a reverb) put a compressor keyed by the drum bus: the reverb ducks under the drums. On the master put a compressor keyed by a return: the mix ducks while that return plays. Check the Sidechain menu offers only what each rack can hear (a track's FX: other tracks; a bus's: tracks before and after their faders; a return's: also buses; the master's: also returns).
- Remove the bus or return that keys an effect: the effect's slot no longer shows "keyed by". Undo brings the key back. Save, reopen, and export a WAV: it matches playback. Open the project in an older build: it refuses the file.

## Linked clips
- In the Session view, select a MIDI clip, choose Copy / link > Copy clip, select another cell and choose Paste linked here. Both cells show "linked x2". Edit the notes of either in the Piano Roll while both play on different tracks: both change at once.
- Paste a copy into a third cell and edit it: only it changes. Use Make unique on one linked cell and edit it: the other keeps its notes.
- Link an audio clip into two cells and clear one: the other keeps its audio. Place a linked clip twice on the Song, use Make this placement unique on one, edit it and listen: the other placement is unchanged.
- Save, reopen, undo and redo after each step; open the project in an older build and confirm it refuses the file instead of losing the links.

## Song placement clips
- Place one MIDI Session clip twice on the Song. Right-click the second placement and choose Make this placement unique: no scene is added in the Session view, and the region is labelled "Song clip".
- Double-click it: the piano roll opens with its notes and the title says "Song clip". Edit the notes while the song plays: the change is heard at once, and the first placement and the Session cell keep theirs.
- Duplicate (or copy and paste) the unique placement and edit either copy: both change. Cut the only copy, paste it elsewhere and play: it has the notes it was cut with.
- Delete the scene it came from: the unique placements stay and still play. Undo and redo each step.
- Save, close and reopen: the placements still share their notes. Open the project in a build without this change and confirm it refuses the file.

## Flexible returns (MIX-05)
- In the mixer, click Add return until there are eight (E to H appear beside A-D; Add return then greys out). Every track strip shows a send knob per return, in two rows past four; check the strips stay readable at 960x650 and at 150/200% scaling.
- Put a reverb on return F and a delay on return H (Plugins > "Return F FX"), send two tracks to each, and listen: each return is heard at its own level, with no click when a send knob moves; pre-fader sends ignore the track fader; muting or soloing a track gates its sends; a soloed track is still heard through F and H.
- Rename return F (click its name), and check the new name appears in Plugins, in the send knob's tooltip and in the Song view's automation parameter list.
- Remove return B while sends to C, D and F are up and playing: B's strip and knobs disappear without a click or a stuck tail, and every other send keeps its level and its return. Undo brings B back with its sends and FX; redo removes it again. Add a return: it takes slot B again, with every send to it off.
- Put a latent VST3 (a look-ahead limiter or linear-phase EQ) on return G and check dry and G stay aligned (no flamming), then remove G and check the other returns still line up.
- Save, reopen and Save portable with returns removed, added past D and renamed; open a project saved by an older build and check it has returns A-D exactly as before.
- Export a WAV and stems: one stem per return that exists ("Return A.wav", "Return F - <name>.wav"), none for removed ones, and the stems sum back to the mix. Freeze a track that sends to return F: the frozen audio has the track alone.

## Channel Rack patterns in the clip library
Nothing should sound or look different: this moves where the rack's patterns are kept.
- Open a project saved before this change with several rack patterns (steps with drawn velocity, pan, pitch, gate, nudge and ratchets, and a channel with piano-roll notes). Play each pattern and the Song: it sounds as it did, and the graph editor shows the same values, including on steps that are off.
- Edit steps and notes, copy a pattern and edit the copy (the original keeps its steps), move, duplicate and remove channels, delete a pattern, and undo and redo each step. Play the Channel Rack while editing: no stuck notes or clicks.
- Save, reopen and export a WAV and stems of a Song with rack lanes: the files match an export made before the edits that were undone.

## Explicit rack-clip launch (T1-03 D1)
- In Pattern playback, open Session > Rack clips > Launch rack clip. Launch a rack pattern while a Session track plays; both should sound through their existing routing. Beat/Bar applies to rack launch and Stop rack.
- While it plays, choose another pattern in Create. Confirm the playing pattern stays the same and the playhead is hidden on the other source. Open the playing source with Session > Rack clips > Edit rack clip; edit its steps or notes and listen for the change on its next occurrence without relaunching. Undo/redo the edit.
- Queue another clip, then Stop rack before the boundary: only the latest request should apply. Stop rack leaves Session tracks playing; Stop all stops both. Stop the transport with a launch queued and restart: the queued clip must not start on its own.
- Delete a bank slot preceding the active one: it keeps playing. Delete the active source: notes release without a stuck voice. Delete a queued source: it does not launch whichever source takes that slot.
- Save/reopen: the rack's musical content and independent copies remain intact; live launch requests are not saved. Use Song placements and export as before; compare against playback. Check the menu and caption at 960x650 and 150/200% display scale.

## Saved rack assignments (T1-03 D2, format 26)
- In Session, select an empty cell and use Copy / link > Assign rack clip (linked). Assign the same source in another scene. Launch each tile and its scene; Beat/Bar timing applies, the source's existing channel routing stays intact, and a scene without a rack assignment stops the launched rack.
- Open the assigned source for editing and change steps, notes and expression: linked assignments and Song placements follow. Paste a copy into another scene and edit it: the original stays unchanged. Duplicate a scene containing both ordinary MIDI/audio and a rack assignment; neither type loses content. Undo/redo these operations.
- Use Place rack clip at Song playhead, move/trim the placement in Song, then Make this placement unique and edit that bank source: the original placement/Session source stays unchanged. Delete an unused preceding bank slot: every remaining placement still plays the same source. Deleting a used source is disabled until its Session/Song uses are cleared.
- Save, close and reopen; repeat the launch/edit checks. Save portable with external rack samples, move the folder and reopen; verify missing samples remain relinkable. Open older projects (including format 25 sidechains, takes and frozen tracks), save a copy, and compare playback/export. Test malformed references without losing the currently open project.
- Verify rack tile labels, playing/queued state and the menus at 960x650 and 150/200% scaling. D2 originally limited scenes to one distinct rack source and playback to one composite rack clip; the D3 checks below cover the new overlapping instances.

## Launching Session clips
- With the transport stopped and Song mode off, click a MIDI clip in the Session view: the transport starts and the clip is heard at once; the top bar's Play button lights. Click a scene's launch button while stopped: the whole scene plays.
- While playing, clicking another clip keeps the transport running and switches at the next Beat/Bar boundary.
- Turn Song mode on, stop, and click a clip: the transport stays stopped and the status bar says Song mode is on. Turn Song mode off and click again: it plays.

## Piano-roll keyboard (PROD-06 part 1)
- Edit > Keyboard labels > All notes: every key shows its name with its octave (C4 is middle C); C notes only shows just the Cs. Check the names stay readable at 100% and 150% display scaling.
- Select notes: their keys light in the note colour. With multi-clip editing on, another clip's notes light their keys in that clip's colour. Play the clip: each key lights while its note sounds and goes out after it.
- Give two tracks different instruments (a plugin, a drum kit, the built-in synth). Open a clip on each and click-and-hold piano keys: you hear that track's instrument, with the transport stopped and while playing. Open a Channel Rack row and do the same: you hear that channel.
- Hold a key, then switch the piano roll to another clip, track or rack channel (or Alt-Tab away) before letting go: nothing is left sounding. Record into a clip while clicking keys in another: the clicks are not recorded.

## Piano-roll pitch rows (PROD-06 part 2)
- Open a clip with a chord and a melody. Rows button above the keyboard > Used: only the pitches in use are shown, every key is named, and a line marks each fold. Draw, drag, Shift-drag select, arrow up/down and click-and-hold keys: each lands on and plays the pitch of the row under the mouse. Back to All: every note is where it was.
- Scale tool (Alt L): choose A minor, then Rows > Scale. Only A minor's notes are rows; A keys carry the wide root mark. Add a note outside the scale (switch to All, draw a C#, switch back): its row stays, tinted red. Change the key to D dorian: rows and marks follow; no note moves.
- In Used rows, clear the clip: every row returns. Undo: the notes and their rows come back. Scroll Scale rows with the wheel and the scroll bar from the lowest to the highest note.
- Turn on ghost notes and multi-clip editing: Used rows include the other clips' pitches. Check the rows button and key names at 100%, 150% and 200% display scaling.


## Overlapping rack instances (T1-03 D3, format 28)

Not yet run on hardware. Record commit, device/driver, sample rate and buffer size.

- In a new project, assign two different rack sources to two rows of one scene and
  launch it on Beat and Bar. Both tiles should show their own queued/playing state.
- Assign the same source to two rows, sustain the same synth pitch on both, then stop
  one row or launch an ordinary MIDI/audio cell on that row. Only its occurrence stops.
- Repeat with nudges, ratchets, fractional notes, choke groups and sample channels.
  Replacement/stop cancels only that occurrence's future hits; no stuck notes remain.
- Open the playing source from Create, Perform and Song, edit notes and undo/redo.
  Linked uses update together; Paste a copy and Make unique isolate subsequent edits.
  Changing editor selection must not switch the sound being played.
- Overlap the same source on two Song rack lanes. Trim, move, mute, remove and replace
  one region while the other sounds. Seek and loop through their ends; export the same
  range and compare its timing with live playback.
- Save/reopen and confirm identities and independent copies. Open a format 26/27 project
  with duplicate assignments in one scene, then re-save/reopen: its scene still launches
  one occurrence of that source. New projects launch one occurrence per assigned row.
- Test stop/panic, transport restart, document replacement and device changes with held
  notes. Check row indicators at 960x650 and 150/200% scaling.

## Plugin blocklist and startup scan (T1-09 part 1)
- Install a new VST3 plugin, then start Alien Studio: without choosing a scan, the plugin appears in the Plugins list shortly after startup, and the panel says what was found. Start again with nothing new: the panel says the list is up to date, and startup is not slowed. Turn off Scan VST3 > Look for new plugins when Alien Studio starts and restart: no scan runs.
- With a plugin known to crash while playing (or a test build that crashes in processBlock): play until it is switched off. The message says it is blocked. Save, reopen the project: the plugin is not loaded, its slot and settings remain, and Scan VST3 > Blocked plugins lists it. Allow it again: it loads in place. Update or reinstall the plugin: it loads without being allowed by hand.
- A plugin whose output turns invalid (NaN) is switched off but is not listed as blocked.

## VST3 instruments on Channel Rack channels (T1-09 part 2)
- Scan a VST3 instrument (a synth or a sampler). Right-click a rack channel > Sound > VST3 instrument and choose it: the channel is renamed after it. Click the channel name: you hear a short note. Open instrument editor: its window opens; change a sound and hear it.
- Draw steps (with velocity, pitch, gate, ratchets, nudge and swing) and piano-roll notes for the channel and play the pattern, then the Song: notes start and end on time at 48 kHz with 128, 512 and 1024-sample buffers. Turn the channel's volume and pan: no clicks. Mute and solo: it stops at once. Route it to a track: it plays through the track's strip and FX.
- Stop the transport while long notes play, switch patterns, delete or move the channel, change the audio device: nothing is left sounding.
- Save, close and reopen: the instrument comes back with the sound you set in its editor. Duplicate the channel and change the copy's sound: the original is unchanged. Undo the instrument choice: the channel's old sound returns.
- Export WAV and stems: the instrument is in the result. Try to freeze a track the channel plays on: Alien Studio refuses and says to reroute the channel first. With a plugin that crashes, it is switched off with a message naming the channel, and the rest keeps playing.

## Live MIDI into rack instruments (T1-09 part 6)
NOT RUN. Needs a USB MIDI keyboard with a sustain pedal, pitch wheel and mod wheel, and a VST3 instrument on a Channel Rack channel.
- Plugins > Live MIDI destination: choose "Live MIDI: Channel Rack N: <instrument>". Play soft and hard: the instrument follows velocity. Hold the sustain pedal, play and release keys: notes ring until the pedal comes up. Move the pitch wheel and mod wheel: the instrument follows, and the instrument's editor shows it.
- Play with the typing keyboard and the on-screen piano: the same instrument sounds.
- While holding keys (and with the pedal down): choose another destination, stop the transport, unplug the keyboard, change the audio device. Nothing is left sounding, and pitch bend is back at the centre afterwards.
- Move the channel up or down the rack: the destination follows the instrument. Change the channel's sound to a sample or remove the channel: the destination falls back to the standalone synth.
- Arm a track and record: the armed track hears the keyboard, not the rack instrument; disarm: the rack instrument plays again.

## Latency compensation for rack instruments (T1-09 part 4)
NOT RUN. Needs a VST3 instrument that reports latency (many samplers and some synths do when a lookahead or oversampling option is on; the instrument's manual or the `Latency and tail` line of `AlienPluginCheck check` says what it reports).
- Put the latent instrument on a rack channel and a short click or rimshot sample on another channel, both on step 1 of every beat. Pan them apart and play: the two hits sound as one (no flam), at 48 kHz with 128, 512 and 1024-sample buffers. Route the instrument's channel to a track and the sample to the master, then swap: still no flam.
- Add a latent instrument on a second channel with a different latency setting (or a non-latent one): all hits still sound together.
- Export WAV with the latent instrument on step 1: in the file, the first hit starts at the song start (no silence added at the front) and lines up with the sample channel.
- Turn the instrument's lookahead or oversampling off while stopped, play again: still in time. Remove the instrument: the rest of the mix stays in time.

## Plugin parameter automation (T1-09 part 3)
- NOT RUN (T1-09 part 5): put a VST3 instrument on a Channel Rack channel. Song > Automation: choose "Channel Rack", then "Channel N: <instrument>" and a parameter (a filter cutoff), draw a ramp, place the rack pattern in the Song and play: the sound and the instrument's editor follow the lane. Do the same with Valhalla Supermassive (or another VST3 effect) on the master, on a return and on a group bus, choosing "Master", the return's name or the bus's name. A place with no plugins says "No plugin parameters". Remove the return: the editor falls back to track 1.
- Put a VST3 effect (a filter or EQ) and a stock effect on a track. Song > Automation: choose the track, then the effect's submenu and a parameter. Draw a ramp over a bar and play: the parameter moves in the plugin's editor and you hear it, smoothly at 48 kHz with 128, 512 and 1024-sample buffers. Read off: the parameter stays where you set it by hand.
- Move the effect up or down the rack, undo, save and reopen: the lane still drives the same effect. Remove the effect: playback carries on and the lane does nothing; undo brings both back.
- Export the song to WAV and stems, and freeze the track: the automation is in the result. Loop playback over the ramp: the parameter jumps back at the loop start.
- NOT RUN (T1-09 part 7, export/freeze against live): on one track put a VST3 instrument and Valhalla Supermassive (or another VST3 effect), automate a Supermassive parameter, put a latent plugin (a look-ahead limiter or linear-phase EQ) on the master and a VST3 instrument on a Channel Rack channel. Export WAV, then record the live output (or play both in another DAW): the file lines up with what you hear live, starts on the first note with no added silence, and has the same automation moves and tails. Freeze the track, play: no change in timing or sound; unfreeze: the same. Repeat at 44.1 and 96 kHz device rates (export is always 48 kHz).

## Real-plugin sign-off for T1-09 (part 8)
Step 1 RUN (28 Nov 2026, commit c7062fa, development laptop): every installed VST3 through the check tool, results in
docs/PLUGIN_COMPATIBILITY.md. It found Supermassive's undeclared 6.9 s tail, which exports cut off (fixed for export). Steps 2 to 10 are
NOT RUN: they need a person listening. This is the one list to run on Windows 11 before T1-09 can be called verified with real plugins. It gathers the
manual checks from parts 2 to 7 above into one session; record each result in docs/PLUGIN_COMPATIBILITY.md
("Valhalla Supermassive placements" and "Coverage") with the plugin versions, the Alien Studio commit and the audio device.
Needs: Valhalla Supermassive, one VST3 instrument (ideally one that reports latency, see part 4), one latent VST3 effect
(a look-ahead limiter or linear-phase EQ), a USB MIDI keyboard with a sustain pedal, and headphones or monitors.
1. **Check tool first.** Run `AlienPluginCheck.exe check --name Supermassive` and the same for the instrument and the latent
   effect (docs/PLUGIN_COMPATIBILITY.md, "Running the check on Windows"). A crash, hang or latency mismatch there is a
   finding; stop and report it before going on.
2. **Supermassive on a track.** Plugins > destination: a track playing a short, dry sound (a rimshot clip). Add Supermassive
   as FX, open its editor, choose a long preset and play: you hear it, the meters move, closing and reopening the editor works.
   Stop: nothing keeps sounding once the tail has faded; note whether stop cuts the tail or lets it ring.
3. **Supermassive on a return.** Bypass it on the track, add a second one to "Return A FX", turn the track's send A up: the dry hit
   and the reverb start together (the return is delay-compensated), with pre and post-fader sends. Mute the return: the
   reverb stops; solo the track: the return still plays.
4. **Supermassive on a group bus.** Route two tracks to a group bus, add Supermassive to "<bus> FX (bus)": both tracks are
   processed, and a third track not in the group is not. Add the latent effect to the bus as well: the group's tracks stay
   in time with the third track (no flam).
5. **Supermassive on the master.** Add it to "Master FX", then the latent effect after it: the whole mix is processed, and
   playback stays in time with what you saw before adding them.
6. **Rack instrument.** Put the VST3 instrument on a Channel Rack channel next to a sample channel (part 2 and part 4):
   steps and piano-roll notes play on time with no flam at 128, 512 and 1024-sample buffers; stop, pattern change and device
   change leave nothing sounding.
7. **Automation.** Song > Automation: draw a ramp for a Supermassive parameter (Mix or Feedback) once on the track, once on
   "Master", once on the return and once on the bus, and one for the rack instrument under "Channel Rack" (part 3 and
   part 5). Play: you hear each move and the plugin's editor follows it; loop playback jumps back at the loop start.
8. **Live MIDI.** Plugins > Live MIDI destination: the rack instrument. Play the keyboard with velocity, sustain pedal and
   pitch bend; change the destination, stop and unplug the keyboard while holding notes: nothing sticks (part 6).
9. **Export and freeze against live.** With the session from steps 2 to 7, export WAV and record the live output (part 7):
   the file starts on the first note with no added silence, lines up with live playback, and has the same automation moves
   and tails. Freeze the Supermassive track (not one the rack plays on, which Alien Studio refuses), play, unfreeze: no
   change. Repeat the export at 44.1 and 96 kHz device rates.
10. **Save and reopen** the project: every plugin, its editor settings, and the automation lanes
    come back. Look at `%APPDATA%\Alien Studio\Logs\plugin-host.log`: anything unexpected is a finding.

## Starter Pack
- Build and start Alien Studio: a `Starter Pack` folder sits next to `Alien Studio.exe`. Open the sample browser: it lists the pack's 38 drum sounds without choosing a folder. Preview a kick, a hat and a crash: each starts at once, sounds clean (no clicks at the start or end) and is about as loud as the others.
- Right-click a Channel Rack channel > Sound > Starter Pack > Snares > Snare: the channel plays it and is renamed. Undo restores the old sound. Save, reopen: the sample is still loaded. Load sample file... opens in the pack's Drums folder.
- Rename or delete the `Starter Pack` folder and restart: the browser starts empty, its Starter Pack button is disabled, and the channel menu says the pack is missing. Nothing else changes.
- Open a few files in `Starter Pack/MIDI` in another DAW or MIDI player: the chord progressions play in C major and A minor, and the drum grooves are four bars of General MIDI drums.

## MIDI clip import (BROWSE-01)
- Select an empty Session MIDI clip on a synth track and open the piano roll. Edit > Import from Starter Pack > Chord Progressions > Major > C - I V vi IV: four bars of chords appear at the amber cursor, selected, and the status line names the file and says its 80 BPM is not applied. Play at 120 BPM: the chords change every bar, in time, and every chord stops when its bar ends. Stop mid-chord: nothing keeps sounding.
- Ctrl Z once: the whole clip disappears. Ctrl Y brings it back. Click the ruler at bar 3 and import again: the notes start at bar 3, the clip lengthens from 4 to 8 bars to hold them (the status line says so, and the Session cell shows the longer loop), and playback loops over all 8 bars. Ctrl Z once: the clip is 4 bars again with only the first import.
- In a new Session clip, import Chord Progressions > Minor > A - i VII VI III iv VI VII i (the eight-bar one): all 8 bars arrive and the clip is 8 bars long. Import the same file into a Song placement's notes, or a Channel Rack channel opened in the piano roll: the length stays, notes past the end are left out, and the status line says how many.
- Import a .mid in 3/4 (a waltz exported from another DAW): the notes keep their beats, and when the clip grows it grows to whole 3/4 bars (the status line says "bars of 3/4").
- Edit > Import MIDI clip... opens in `Starter Pack/MIDI`; pick a .mid exported from another DAW (any PPQ, a few overlapping same-key notes if you have one): the notes land on the same beats as there, and stopping playback never leaves a note hanging.
- Channel Rack: the pattern menu (...) > Import groove from Starter Pack > Funk 80 BPM: a new pattern called "Funk 80 BPM", 64 steps long, with kicks on Kick, snares on Snare and hats on Hat; any missing sounds (open hat, rim shot) are added as built-in channels and the hint line names them. Play it: the groove's feel survives (late hits sound late), and pattern 1 is unchanged. Undo once: the pattern and the added channels go.
- Load a Starter Pack sample onto a channel (Sound > Starter Pack > Cymbals > Ride) and import Latin 118 BPM: the rides play on that channel instead of a new "Cymbal" channel.
- Import a chord progression from the Channel Rack's Import drum groove...: it is refused, and the hint says it has no drum notes on channel 10.
- Files from Explorer: drag a WAV and an MP3 onto an empty Session cell and a free Song lane; the target is marked, the clip plays, and one Undo removes it. Drop onto an occupied cell: nothing changes and the status says why. Drag a .mid onto the piano roll and a drum groove onto the Channel Rack. From the Mixer, hold a WAV over the window: the Session opens; hold a .mid: the piano roll or Channel Rack opens. Drag two files: nothing imports and the status says one at a time. Repeat a drop into a detached Session window. A non-audio file shows the no-drop cursor. An app run as administrator refuses Explorer drags (a Windows rule).
- Sample browser > Starter Pack: the list shows the samples and the MIDI clips, and the status line counts both. Select a .mid: Preview and both Import buttons grey out and the status line says to drag it. Drag a chord progression: the piano roll opens; an amber line follows the pointer across the grid; drop at bar 2 and the chords start at bar 2 as one undo step. Drag a drum groove: the Channel Rack opens with an amber border; drop it and a new pattern named after the groove appears (one undo step). Dragging a .mid over Session or Song shows no drop target, and dropping there does nothing.
- Sample browser key matching: pick a sustained, pitched sample (not a drum), set the source key to its root and the target key a few semitones away, turn on Match key and press Preview. It sounds at the target key, lasts as long as the unshifted preview, and has no clicks or obvious warble. With Match project tempo also on, it follows both the tempo and the key. A combination that would stretch too far (for example half tempo shifted down) greys out Preview, and its tooltip says why.

## Bit crusher (T2-02 / FX-02)

- Add Alien Bit Crusher from the stock effect browser. Defaults and settled 0% Mix
  should sound dry. At 100% Mix, lower Bits to hear quantisation and increase
  Reduction to hear intentional sample-hold aliasing. Reduction counts host samples,
  so its effective rate follows the audio device sample rate.
- Check stereo channels, automated Mix sweeps, bypass, reset/device restart, saved
  settings, Undo/Redo and Song export. Bit depth and hold-period changes are discrete
  and intentionally gritty. Listening and physical-device acceptance remain pending.

## Equal sample slices (T2-01 / INST-07, format 33)

- In Drums, load a rhythmic WAV/MP3 into a pad, select that pad and press Slice to 8 pads.
  All eight pads are replaced. Audition each and sequence MIDI 36-43: each pad must play
  only its own eighth of the sample. Pads 3/4 keep the existing hat choke behavior.
- Undo once restores the previous kit; Redo restores slices. Save, reopen and save
  portable: source media is collected once, with each pad's boundaries retained.
- Rename the source folder, reopen offline and relink it. The same slices must return.
  A replacement file too short for a saved slice must leave that pad offline.
- Compare live playback with Song WAV export at 44.1/48/96 kHz; check slice boundaries,
  stereo balance, retriggers and device restart. Equal slices may cut across a waveform;
  listen for boundary clicks. This equal-slice action does not adjust to zero crossings.

Listening and physical-device acceptance remain pending; automated checks are recorded in the PR.

## Stereo imager (T2-02 / FX-02)

- Add Alien Stereo Imager to a stereo track or Master FX. Width 100%, Mix 100%
  and Output 0 dB should sound unchanged. Width 0% collapses to the average of
  left and right; 200% doubles the side signal while preserving the mono sum.
  A mono source stays mono. Wider settings can raise peaks; use Output for headroom.
- Sweep Width, Mix and Output during playback and automation; controls should move
  smoothly. Settled 0% Mix bypasses width and output trim. Check bypass, device
  restart, Undo/Redo, save/reopen and live versus Song WAV export.
- Physical-device listening, mono compatibility and perceived width remain manual
  acceptance checks; automated signal/state tests do not substitute for listening.

## Editable sampler boundaries (T2-01 / INST-07)

- In Drums, select a loaded pad and edit Start frame and End (exclusive), then press
  Apply range. Only that pad should change. Start is zero-based, End is the first
  source frame not played. The original source length is shown; a slice can expand
  back into that source. Whole sample restores the full source.
- Undo once restores the previous range; Redo reapplies it. Check a one-frame range,
  invalid/empty/out-of-source values, changing pads, frozen/offline samples and busy
  operations. Typing or a refresh alone must not commit an edit. A changed sample or
  replaced project must not receive an old pending edit.
- Save/reopen and portable collection must retain manual boundaries. Audition and
  compare Song export; listen for boundary clicks on different sample rates/devices.
  These are exact frame boundaries, not automatic transient/zero-crossing snapping.

Manual listening and physical-device checks remain pending.

## Flanger (T2-02 / FX-02)

- Add Alien Flanger to a track and Master FX. Sweep Rate and Depth on a drum loop,
  sustained synth and stereo material. At 50% Mix the short modulated delay should
  create a moving comb-filter effect; 100% Mix is the delayed signal. Settled 0%
  Mix must sound dry. Positive and negative Feedback should give different colours.
- Check maximum signed Feedback for stability, smooth automation, bypass, device
  restart, Undo/Redo, save/reopen and live versus Song WAV export. The declared tail
  must cover feedback decay. No through-zero/negative delay or tempo sync is included.
- Listening quality and physical-device acceptance remain pending; automated DSP,
  state and allocation checks do not substitute for listening.

## De-esser (T2-02 / FX-02)

- Add Alien De-Esser to a vocal or bright drum track. Lower Threshold to reduce
  sibilants; Frequency selects the high-band split (capped below Nyquist at low
  device rates), Reduction caps attenuation in dB, and Mix blends with dry audio.
  This attenuates the high band only, not the entire signal. The detector uses both
  stereo channels with a shared gain; attack/release are fixed at 0.5/60 ms.
- Check that low content stays largely unchanged while sibilants reduce, and that
  the stereo image remains stable. Settled 0% Mix or 0 dB Reduction should sound dry.
- Sweep and automate controls; check bypass, device restart, Undo/Redo, save/reopen
  and live versus Song WAV export. Listen for pumping, harshness, and lisping at
  extreme settings. Listening and physical-device acceptance remain pending.

## Project key and scale (T2-04 / MIDI-06, format 34)

- In Piano Roll > Scale, choose Root/Scale and press Use as project scale. Follow
  project scale should turn on; the root/type controls show that context. Highlight,
  Scale rows and note snapping should use it without transposing existing notes.
- Turn following off, select a local override, then follow again. Toggle highlight
  and snap independently. Existing out-of-scale notes must remain visible when folded.
- Undo/Redo the project key, save/reopen, and open a version 33 project. A legacy file
  has no defined global key and uses local settings. Verify typing/menu focus and
  100/150/200% DPI, including the detached Piano Roll.
- Play an existing song while changing the project context: notes/audio must not be
  retuned, the transport must continue and plugins must not be recreated by the edit.
  Channel Rack/generator following and a chord track are outside this increment.

Physical-device listening and display checks remain pending.

## Automatic attack slices (T2-01 / INST-07, claim #245)

Not yet verified on native audio hardware.

- Load a drum loop, select its pad and press Auto slice. Check that up to eight
  chronological pads begin at useful attacks, the first includes the lead-in and
  the last includes the tail. Unused pads should clear; Undo restores the whole
  prior kit and Redo restores the slices. Pads 3/4 still choke each other.
- Try quiet hits, rolls, a noisy loop and opposite-polarity stereo. Inspect and
  adjust Start/End frames if detection misses a hit; listen for boundary clicks.
- Select an edited subrange and repeat: no slice should escape that range. Save,
  reopen and audition the same pads; compare live playback with Song WAV export.
- Silence or one isolated hit should leave the kit unchanged. A range over one
  minute should be refused. Equal slicing must remain available.
- Check the Auto slice button, pad/track selection and status at 100/150/200% DPI.
  Busy and frozen targets should disable it; count-in/recording should refuse.

## Channel Rack project-scale pitch drawing (T2-04 / MIDI-06)

- Define a project key in Piano Roll > Scale. In Channel Rack's graph, choose Pitch
  and turn on Scale. Draw across active bars: pitches should land on the nearest
  project-scale note, including at the +/-24 limits. Turning the toggle on must not
  change existing steps. Turn it off for chromatic editing; an undefined key also
  leaves drawing chromatic. The rack's unity pitch reference is MIDI 60; this does
  not detect the actual key of an imported sample.
- Right-click resets pitch to zero; other lanes remain unaffected. Check Undo/Redo,
  off steps, sample/synth/plugin channels, save/reopen and live versus Song export.
  Stored pitches play as drawn; a later key change must not retune them.
- During a drag, change the project key, pattern, channel order or project and then
  continue dragging. The old stroke must stop editing; a fresh stroke uses the new
  context. Check the Scale toggle at minimum name-column width and display DPI.

Listening, physical controller/device and display acceptance remain pending.

## Song chord track (T2-04 / CHORD-01, format 36)

Native acceptance is pending. Follow the [chord editing, navigation and display checks](SONG_CHORD_TRACK.md#manual-acceptance-not-yet-run) in the feature document.

## Song arrangement sections (T2-04 / CHORD-01, format 35)

Native acceptance is pending. Follow the [section editing, navigation and display checks](SONG_SECTIONS.md#manual-acceptance-not-yet-run) in the feature document.

## Alien Convolution Reverb (T2-02 / FX-02, claim #256)

Native acceptance is pending. Follow the [listening, latency, export and display checks](CONVOLUTION_REVERB.md#manual-acceptance-not-yet-run) in the feature document.

## Alien Multiband Compressor (T2-02 / FX-02, claim #254)

Native hardware listening and display checks remain pending.

- Add Alien Multiband Compressor to a track, return, bus and Master FX. Play a
  full-range mix and lower each band threshold separately: bass, midrange and
  high-frequency gain reduction should be distinguishable, with gentle overlap
  around the fixed 250/2500 Hz splits. Check left/right balance on stereo material.
- Try fast/slow attack and release on drums and sustained notes. Check for clicks,
  pumping and distorted transients; the effect is not a peak limiter.
- At ratio 1:1, output 0 and settled gains compare against bypass. Mix 0 should
  be dry even with raised wet Output. Check reset, stop/restart and device changes.
- Automate thresholds, ratio, timing, Output and Mix; save/reopen and Undo/Redo
  parameter edits. Compare live playback with Song WAV export and freeze.
- Check all eight knobs and typed dB/ms/seconds/percent values at 100/150/200% DPI.

## Euclidean rhythm generator (T2-04 / MIDI-05, claim #249)

Native UI and listening checks remain pending.

- Open an empty Piano Roll, choose Euclidean rhythm, open Settings and Apply the
  defaults. Expect five short notes across 16 sixteenth-note cells. Undo once
  removes them all; Redo restores them. Repeat in a populated clip: existing
  notes must remain. Compare live playback and Song export; stop mid-note and
  check that no note is left sounding.
- Set Steps 8, Hits 3, rotation 0: cells 0/3/6 should sound. Rotation 1 should
  move them to 1/4/7. Place the cursor later and check the same offsets.
- Define C major, set Pitch 61 and enable Project scale: generated pitch should
  be 60. Change the project key and generate again; old notes must stay unchanged.
  Turn following off for exact chromatic/drum note mapping. Local Scale settings
  must not override the generator's explicit Project scale option.
- Try zero hits, Hits greater than Steps, rotation >= Steps and a cycle extending
  beyond the loop. Refusal must leave all notes and redo unchanged, with settings
  open for correction. Cancel and tool switching must hide generator controls.
- Check controls and messages at minimum window width and 100/150/200% DPI.

## Mastering chain preset (T2-03, #298)

Native listening and display checks remain pending.

- More... > Plugins, destination Master FX: press **Add mastering chain** on an empty master.
  Alien EQ, Alien Compressor and Alien Limiter appear as FX 1 to 3 and their editors show the
  settings in the README. Compare against bypassing all three on a finished mix: the change
  should be subtle, with no pumping, and the master meter should not pass -1 dBFS.
- One Undo removes all three and Redo restores them; playback continues after the rack rebuild.
- With effects already on Master FX they keep their order and sound; with six or more the
  button reports the missing slots. While recording or counting in it refuses.
- Save, reopen, Save portable and Song WAV export keep the chain and its settings.
- The button shows only for Master FX and fits at minimum window width and 100/150/200% DPI.
- Limiter true peak: open the mastering chain's Alien Limiter (it should have **True peak** on). On a loud,
  bright mix, export the Song to WAV and read the true peak in the export report: it should be at or under
  -1.0 dBTP. Turn **True peak** off, export again: the true peak may read above -1.0 while the sample peak
  still does not. Turn it on and off during playback: no click, and the reported latency does not change.

## Mastering assistant, reference, meters and loudness export (T2-03)

Native listening and display checks remain pending.

- Master FX: the Loudness and Stereo readouts and the spectrum move with playback; Reset restarts the integrated value.
- Analyse and master with each Strength and Compressor choice: listen for pumping or harshness. Run it twice: there
  is still one Mastering EQ, compressor and limiter. One Undo restores the previous chain.
- Load a reference; switch Hear reference during playback: no click, and the level matching sounds even. Try each
  Reference level choice, and Compare without FX.
- Save, close and reopen: target, choosers and reference return. Rename the reference file and reopen: a message
  names it, and Remove reference clears it.
- Export with each Normalize choice and compare the export message with another loudness meter.
