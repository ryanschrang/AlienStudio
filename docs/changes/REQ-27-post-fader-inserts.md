# REQ-27 (part 2): post-fader inserts on tracks

In a track's FX **Chains...** menu, **Run FX N and after post-fader** moves the selected FX and
those after it behind the track fader and pan; **Run every FX pre-fader** takes them back. It is
one Undo step, saved in the project (format 137), and also a command, `SetPostFaderInserts`.

Limits: tracks only (not buses, returns or the master), not with parallel chains, and a latent
post-fader plugin makes that track's pre-fader sends arrive early by its latency.

Still open under REQ-27: speaker-set switching.
