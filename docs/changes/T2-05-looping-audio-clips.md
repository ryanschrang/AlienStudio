roadmap-id: T2-05
roadmap: Live looping part 1: a Session audio clip can loop (Loop audio in its menu, SetClipAudioLoop, one Undo step) instead of playing once; saved with the clip (format 49, Windows listening pending)
checklist-id: LIVE-05
checklist: Loop audio in a Session audio clip's menu makes it play over and over instead of once (SetClipAudioLoop, one Undo step; linked cells share it; a playing clip restarts with the change at the next launch boundary). Saved with the clip in format 49, refused in older formats. CommandEngineTests (command, Undo, saving) and ToneEngineTests (a looping clip plays past its end without allocating; one that plays once stops). Recording input into a looping clip is part 2. Windows listening pending.
