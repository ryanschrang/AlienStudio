# PARITY-38: ARA plug-ins hosted in the sandbox

An ARA 2 plug-in in the first effect slot of a Session track now renders that track's audio clips. It always runs in
the plug-in worker (even with the sandbox option off), reads the audio from a temporary shared file,
and its edits are saved with the slot's plug-in state (no project format change). Playback, offline export, real-time
export and freeze all use it.

- Each such track has its own ARA document; tracks share no analysis.
- Warped, reversed, pitched, looped and streamed clips are still played by Alien Studio, and pass through the insert.
- Clip gain, fades and envelopes are not applied to the clips the plug-in renders.
- Moved out of the first slot, the plug-in loads as an ordinary effect, and saving then drops its ARA edits.
- There is no plug-in editor window yet (part 6), and no commercial ARA plug-in has been tried.
