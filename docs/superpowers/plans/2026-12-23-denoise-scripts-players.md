# Plan: REQ-20 live denoise, EXT-01 JavaScript scripts, PLAYER-01 Session Players

Three independent items, one branch and pull request each, no project format change in any of them.
CLOUD-01, PARITY-38 and the note-colour work are also unfinished, but other sessions hold them.

## Limits for all three

- Nothing new allocates, locks or logs on the audio thread. Scripts and players run on the message thread and only
  through the Command Engine, so each is one Undo step.
- Compiles run one at a time at low load. Test programs that do not depend on each other run side by side.
- Listening and use in the running app stay owner checks.

## 1. REQ-20: Alien Denoise, a live stock effect

The offline denoiser (`src/DenoiseRender.h`) works on Session clips only. The plan's slice 2 also asks for a device.

- `src/LiveDenoise.h` (new, no JUCE): the same spectral subtraction, streamed. Frames of 2048 with a hop of 512, one FFT
  for both channels, every buffer made in `prepare`. Latency is one frame and is reported, so tracks stay aligned.
  - Learn: while it is on, the input passes and its average spectrum is measured; switching it off sets the profile.
    Too short a stretch keeps the old profile.
  - Gains open at once and close slowly, and neighbouring bins are averaged, to limit the "watery" sound.
  - With no profile the output is the input, delayed.
- `src/StockEffects.h`: catalogue entry 34 (append only). The profile is saved with the effect's state, with the sample rate
  it was learned at. A state saved while learning opens with Learn off.
- `src/StockEffectEditors.h`: Learn button, Amount, Reduction, Mix, Noise only, and a line that says what to do next.
- Tests: `StockDspTests` (exact delay, noise down and tone kept, silence, block-size independence, short learn, rate change),
  `StockEffectsTests` (state round trip, bad state, latency, editor), `StockEffectAllocationTests`.

Slice 3 (AI cleanup) stays open: it needs a model with a licence we can accept, or a paid service.

## 2. EXT-01: JavaScript in the Script Console

The console runs fixed JSON batches. A script should be able to read the project, loop and decide.

- `src/ScriptHost.h/.cpp` (new): runs JavaScript in JUCE's own engine, with no file, network or app access. The script gets
  a read-only copy of the project and can call `run(command, args)` and `log(text)`. A time limit stops an endless loop.
- The commands it asks for become the same JSON batch as today, so the allowlist, limits, preview, "project changed" check
  and single Undo step all still apply. A script cannot do anything a JSON batch cannot.
- `src/ScriptConsole.h`: the console tells the two apart; JavaScript examples; `.js` files open and save.
- Tests: `CommandEngineTests` (loop over tracks, project values, endless loop, syntax error, thrown error, too many commands,
  command outside the allowlist, no change before Apply, Undo).

A visual device builder (Max style) stays open.

## 3. PLAYER-01: Session Players

A player writes a part from the Song's chord track into ordinary MIDI clips the user can edit.

- `src/SessionPlayer.h` (new, pure): drummer, bass player and keyboard player. Settings: style, busyness, loudness, fills,
  swing and a take number. The same settings always give the same part; another take gives another one.
  Bass and keys follow the chord at each step and leave a rest where there is none. Drums need no chords.
- A Song command places the part on a new or an existing track as one Undo step.
- UI: a dialog from the Song view, with a preview of what will be written.
- Tests: chord following, ranges, determinism, limits, time signature, note count, placement and Undo.

## Most likely to bite a person

1. Learning on the sound instead of the noise: the effect then removes the sound. The editor says to play only the noise.
2. A script with an endless loop: it is stopped, and nothing has changed.
3. A player over a Song with no chords: a clear message, not a silent empty clip.

## Order and checks

One at a time: a failing test, code, Debug build of every suite that includes a changed header, app build, pull request,
green Debug CI, merge. The next item starts from the new `main` while the previous one is in CI.
