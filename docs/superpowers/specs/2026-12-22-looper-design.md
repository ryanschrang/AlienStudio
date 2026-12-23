# Alien Looper design

A stock effect for performing loops live on a track, driven by the mouse or a MIDI footswitch.

## Choices
- Four-lane looper, chosen over a single loop pedal and over a pedal that writes Session clips.
- Loops are saved in the project, with a higher plug-in state cap for the Looper only.

## Behaviour
- The first lane recorded sets the base cycle. Later lanes start recording at once at the current cycle
  position; their length is a whole number of cycles. A press within a short grace (an eighth of the cycle,
  at most 0.25 s) of a boundary counts as on it, at both ends.
- Record: empty, record, play, overdub, play. Undo takes back the last overdub; again redoes it.
- Mute and Stop all are press-to-toggle. Releasing Stop all (a second press) restarts from the top.
- Snap "Bar" rounds the first loop to whole bars at project tempo.
- Lanes hold at most 30 s. 3 ms fades at punch in/out and loop wrap.
- Not in this version: half speed, reverse, transport lock, sending loops to Session clips.

Rulings from the review:
- Footswitch and controller presses are counted, so a tap shorter than an audio block still presses.
- A save during an overdub keeps the lane as it was before that overdub.
- Each lane saves its place on the shared clock, so multi-cycle lanes reload aligned. Stop all then restart still starts every lane from its top.
