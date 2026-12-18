# Song arrangement
## Arrange patterns and clips
![Song timeline, markers, loop range, lanes and right-hand placement browser.](screenshots/song.png)
Pick a Rack pattern or Session clip and drag it to the intended lane, or use the placement workflow by double-clicking a lane. Set Snap, zoom or Fit, and track Height. Follow tracks playback; markers and sections help navigation. Drag a region to move it and use its edges to resize. Read the modifier hints for slip/stretch edits.

Song mode lets the arrangement play even when you switch editors. Preserve original audio when manipulating regions and use Undo to compare changes.

## Warp, quantize and groove
Establish source BPM before tempo matching a recorded loop. Use Audio lab for rendered matching, or supported Song warp tools and markers where audio must follow the project. #876 adds audio quantize, #838 additional stretch menu options, #885 REX import and #893 audio groove extraction. Verify transients and duration by listening; avoid relying only on the estimated grid.

Audio-to-MIDI and chord detection features are available in stages; audition and correct generated notes/chords. Stem separation uses an optional ONNX adapter, requires suitable user-supplied model/runtime and is not fully validated.

## Tempo curves, automation and takes
On the Song ruler, Ramp tempo from the cursor to here offers Straight, Ease in, Ease out and S-curve (#902). Each operation writes musical tempo steps as one undoable action.

Open Automation, choose a lane and draw points or select supported interpolation. Automation follows clips affects how edits move with placements. The automation tools add Flip upside down, Reverse and Tilt (#901) over a loop range or whole lane. Listen and undo if needed. Track playlists (#878) and take-lane tools preserve alternate performances for comping.

## Export the finished arrangement
Enable Song mode and listen through the full range. Review mute/solo, levels and routing. Set the desired Song/loop export extent and choose Export audio or File export commands. Render WAV or an available output format. For further mixing choose the track/return stem workflow and name each result clearly.

Realtime bounce (#840) extends hardware-routing workflows. Confirm the relevant I/O and latency before relying on a recording. A mastering assistant, spectrum, loudness and reference features are present in stages of verification; compare the final render by listening.
