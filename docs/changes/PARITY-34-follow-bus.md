# PARITY-34 part 5: an envelope follower can listen to a return or the master

A rack macro's envelope follower used to listen to a Session track only. Its "Follow track" menu now has a second submenu,
**Follow return or master**: Return 1 to Return 8 and Master. The macro then moves with how loud that return or the master is
(for example, a filter that opens with the reverb return, or a ducker keyed from the master). Attack, release, depth, sensitivity,
curve and threshold work as before.

- `src/MacroFollower.h`: `returnFollowBase` (1000) and `masterFollow` (2000). The command's `track` number is a Session track
  (0 and up), `returnFollowBase + slot`, or `masterFollow`; -1 still keeps the current source.
- `src/MacroCommands.h`: validates and applies the new numbers; `src/CommandEngine.cpp`: undo label says "follow return N" or "follow the master".
- `src/AutomationCommands.h`: `followedSlot` maps the stored source to the engine's level list (tracks, then returns, then master).
- `src/ToneEngine.*`: the level list also holds each return's and the master's peak from the block before.
- `src/MainComponent.h`: the menu entries.
- No project format change: the source was already a universal track identity. A build from before this part reads such a
  follower as having lost its track (it does nothing), as it does for a deleted track.

## Tests
`RackMacroCommandTests.h`: a follower set to a return and to the master stores the right identity and plays from the right slot
(after the Session tracks, master last); -1 keeps it; it can go back to a track; numbers that name nothing are refused.

## Not verified
The new menu entries and the audio were not tried in the app. No listening or CPU check.
Not in this part: modulators that drive any parameter directly, and the formula remapper.
