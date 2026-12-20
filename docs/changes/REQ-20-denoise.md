# REQ-20 slice 2: Denoise (profile denoise, offline)

Right-click an audio clip in Session view, choose **Denoise...**, name a stretch of the clip that holds only the noise (a pause
before the sound starts), and set the amount. The average spectrum of that stretch is the noise profile. The whole clip is rendered
with that profile subtracted, frame by frame (2048-sample Hann frames, 75 percent overlap), keeping each frame's phase. A bin is
turned down by at most 20 dB and never silenced. The result is a new clip of the same rate, channels and length in the next empty
cell of the track. The original stays. One Undo removes the copy.

- `src/DenoiseRender.h`: the offline render (`denoise::renderClip`, `noiseProfile`, a small radix-2 FFT). No library, no model, no network.
- `command::denoiseClip(controller, track, scene, folder, noiseFromSec, noiseToSec, amount)` saves a WAV and places it as one Undo step ("Denoise audio").
- Refused with a message: a streamed clip, a clip over two minutes, an amount outside 0 to 1, a stretch that ends before it starts, a stretch shorter than four frames (about 0.17 s at 48 kHz), a full track, a frozen track.
- RNNoise and other models are not used. If one is added later, its license is checked and recorded first.

Not in this slice: a denoise device on the rack (live), a learn-from-selection button in the clip view, AI cleanup (slice 3).

## Tests
`tests/DenoiseTests.h`: the noise-only stretch is at least 9 dB quieter; a 440 Hz tone keeps its level (0.85 to 1.1); silence stays silent; short or backwards stretches and empty clips are refused; mono stays mono; the command places the copy in the next empty cell, keeps the original, and one Undo removes it.

## Not verified
Listening on real recordings. The menu and dialog were compiled, not seen by hand.
