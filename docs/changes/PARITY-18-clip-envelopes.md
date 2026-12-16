# PARITY-18 part 2: volume and pan envelopes on audio clips.
roadmap-id: T1-07
roadmap: clip envelopes (PARITY-18 part 2): an audio clip holds a volume envelope (0 to 2 times its gain) and a pan envelope of up to 64 points, in its content ticks so trim, split and stretch keep them in place (project format 111); edited on the clip itself (click adds, drag moves, right-click deletes), one Undo step each, with a script form (SetSongClipEnvelope); heard in playback and export; TimelineTests, TimelinePlaybackTests, SessionProjectTests, CommandEngineTests and TimelineViewTests cover it; MIDI clip envelopes and independent envelope loop lengths are not built
checklist-id: FINISH-02
checklist: Clip envelopes (PARITY-18 part 2): right-click a Song audio clip, "Edit volume envelope" or "Edit pan envelope"; click to add points, drag, right-click a point to delete, Escape to leave; "Remove envelopes" clears both. Not seen or heard in the app.
