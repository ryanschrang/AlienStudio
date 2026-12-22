# FX-GAP: Alien Looper

A new stock effect (catalog index 31) for looping live on a track: four lanes on one cycle, overdub with
feedback, undo, mute, stop all and bar snap. Buttons are ordinary parameters, so plug-in MIDI learn covers a
momentary CC footswitch (a note footswitch cannot be learned: notes do not move plug-in parameters).

Loops are saved in the project as 24-bit FLAC after the effect's usual state. The Looper alone may save up to
64 Mi characters of state (other plug-ins stay at 24 Mi); a lane that does not fit is marked "not saved" in its
editor. The 128 MiB project limit still applies.

Not included: half speed, reverse, locking to the transport position, sending loops to Session clips.

format-bump: none
