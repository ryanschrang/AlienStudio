# PARITY-38: the outgoing tail of a crossfade between ARA-rendered clips

Where two clips on an ARA track crossfade, the outgoing clip now plays on past its end and fades out with the mirrored
crossfade curve, as ordinary clips do. Its gain, volume and pan envelopes apply. Playback, export and freeze use the
same path.

How: the document gains a tail region for that clip (same audio modification, so the plug-in's edits apply to it). The
worker loads a second instance of the plug-in the first time a track crossfades, binds it to the tail regions, renders
it beside the first and fades it separately, because one instance returns one mixed signal.

Limits:
- The second instance costs what another copy of the plug-in costs. If the plug-in will not load twice, the clips still
  play and only the tails are missing (the worker logs it).
- It copies the insert's own settings when the song is published or the audio is prepared, not while a knob is turned.
- A plug-in that draws every playback region may show the tail as a short overlapping region.
- A crossfade from an engine-played clip (warped, reversed, streamed...) into an ARA-rendered one still has no tail.

Tested: `SandboxAraTests` (rendered samples, SDK test plug-in; failed before the change). Not listened to, not tried
with a commercial ARA plug-in.
