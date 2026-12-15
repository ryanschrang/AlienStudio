# PARITY-34 part 2: an envelope follower on a rack macro (project format 105).
roadmap-id: T2-02
roadmap: Rack macros: each macro can follow the level of a Session track (an envelope follower with attack, release, depth that can run the other way, and sensitivity) so every parameter the macro moves follows how loud that track is; it adds to the knob and to the macro's LFO (PARITY-34 part 2, format 105); no Windows listening yet
checklist-id: RACK-01
checklist: Macro envelope follower (PARITY-34 part 2): SetMacroFollower command with Preview/Undo, Envelope follower submenu on the macro's name menu, saved with the rack (format 105), the track's peak from the block before smoothed on the audio thread without allocation; at most 64 followers per project; tests only, no Windows listening yet
