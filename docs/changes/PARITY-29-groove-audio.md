# PARITY-29: a Groove Pool groove on an audio clip

A warped Song audio clip's right-click menu has "Groove audio (from transients)", listing the Groove Pool. Choosing one finds the clip's transients and moves each warp marker onto the groove's place for its sixteenth (the nearest sixteenth, shifted by that cell's timing), so the warp stretches the audio to put every hit where the groove puts it. One Undo step through SetSongClipWarp; the audio file and its source times are untouched, and Disable warp or Undo brings the original timing back.

`groove::applyToWarp` (src/AudioGrooveWarp.h) is the pure part, checked in SongWarpCommandTests. It applies the groove's timing only (full strength); velocity accents do not apply to audio, and the groove's Amount, Timing and Random settings are not exposed here.

Not done: a strength control, humanize on audio, grooves on clips with no warp (turn warp on first), meters other than 4/4. The menu was not tried in the running app.
