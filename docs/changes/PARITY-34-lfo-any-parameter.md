# PARITY-34 part 6: move one parameter with the LFO

The macro menu in the Plugins page has a new "Move one parameter with the LFO" list of every automatable parameter in the rack. Choosing one retargets the macro: its other parameters stop moving, the chosen one follows the macro across its whole range, the knob is set to where the parameter was, and the macro's LFO is turned on, all as one Undo step.

It is built from the existing commands (UnmapRackMacro, MapRackMacro, SetRackMacro, SetMacroLfo) by `macro_modulate::lfoOnParameter` (src/MacroModulate.h), so there is no new command, format or audio code. Checked by RackMacroCommandTests.

Not done: the formula remapper, a modulator with no macro, and a follower that listens to anything but a Session track, return or the master. The menu was not tried in the running app.
