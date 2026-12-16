# PARITY-34 part 3: a response curve and threshold on the macro envelope follower (project format 107).
roadmap-id: T2-02
roadmap: Rack macros: the envelope follower's level can be bent by a response curve and cut by a threshold before it moves the macro, so quiet signals open a macro early (or late) and noise below the threshold is ignored (PARITY-34 part 3, format 107); command and script only, no listening yet
checklist-id: RACK-01
checklist: Macro follower shaper (PARITY-34 part 3): SetMacroFollower takes an optional curve (-1 to 1) and threshold (0 to 0.9); a straight response is the default and old scripts and projects behave as before; saved with the rack (format 107); tests only, no Windows listening, no on-screen control yet
