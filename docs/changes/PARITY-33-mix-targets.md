# PARITY-33 part 5: master, return and bus automation lanes

The Song automation editor can now automate the master's volume and each return's and group bus's volume and pan.

- Model: `automation::MixLane` (`src/ParameterAutomation.h`), kept in `Timeline::mixLanes`, one per strip and parameter. Master volume runs 0 to 4 (the master fader's limit), return and bus volume 0 to 2, pan -1 to 1. The master has no pan lane.
- Commands: the existing automation commands (add, move, remove point, set mode, write lane) take a `LaneRef` with `mixStage`/`mixIndex`. No new command. Script form: `stage` (`master`, `return`, `bus`), `rack` (the slot) and `parameter` (`volume`, `pan`). A lane may only be made for a return or bus that exists.
- Playback: `ToneEngine` reads the lanes once per block, replacing the strip's fader or pan for that block (the mixers' own smoothing glides between blocks), only while the Song plays.
- Format 133 writes `timeline.mixAutomation` only when a Song has such a lane.
- Editor: choosing Master, a return or a bus in the target box now lists Volume (and Pan, but for the master) next to the rack's macros and plugin parameters.

Not done: recording these faders into a lane (AutomationWriter), and the bypass, tempo and channel-rack targets.
