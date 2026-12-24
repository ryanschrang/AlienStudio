# PARITY-38: the outgoing tail of a crossfade between ARA-rendered clips

**Gap:** the incoming clip of a crossfade fades in, but the outgoing clip is not played past its end.

**Constraint:** an ARA plug-in instance returns one mixed signal, and the worker applies clip gain and fades to that
signal. Two overlapping regions in one instance cannot be faded in opposite directions.

**Design**

1. `AraDocumentModel.h`: `buildDocument` adds a *tail* region for a clip whose follower crossfades into it: same
   modification (so plug-in edits are shared), source audio continuing past the clip's end, `tail = true`,
   id = clip id with the top bit set.
2. `AraHost.h`: a renderer instance is bound for clips or for tails; it takes only the matching regions.
3. `AraCoordinator.h` / `AraWire.h`: a second level list, `tailLevels`: the outgoing clip's gain and envelopes times
   the mirrored crossfade curve, as `ToneEngine::startTail` / the lane mix do it.
4. `SandboxPluginWorkerMain.cpp`: on the first document with a tail, load a second instance of the plug-in, bind it
   for tails, keep its own-state equal to the insert's, render it beside the main one, apply `tailLevels`, add.
   If the second instance cannot be made, the clips still render (without the tail, as before).

Export and freeze go through the same coordinator and worker.

**Tests:** `SandboxAraTests` (rendered samples through the SDK test plug-in, fails first), `AraDocumentModelTests`.

**Out of scope:** a crossfade between a clip the engine plays and one the plug-in renders, when the *outgoing* side
is the engine's.
