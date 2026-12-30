---
roadmap-id: T1-04
roadmap: An audio-rate LFO now processes only the devices it moves in 16-sample steps, and a Channel Rack synth note-on clears only what the last note wrote.
---

# T1-04 D41: fast modulation and rack note-on cost (audit item E)

- An audio-rate LFO (Fast on, not synced) no longer cuts the whole engine into 16-sample blocks. Only the plugins its
  macro moves are processed in 16-sample steps, with the playhead and MIDI placed in each step.
- The Channel Rack no longer calls `SynthEngine::prepare()` on every synth note-on. The reset it keeps
  (`allSoundOff()`) now clears only the voices, key pressures and chorus memory that were written.

Behaviour differences while an audio-rate LFO runs, all now the same as with it off:

- Slow and synced LFOs, envelope followers, note envelopes, the Shaper, formulas that no audio-rate LFO drives, and
  Song automation lanes move once a block (512 samples at most), not every 16 samples.
- A hardware insert or instrument is not stepped.
- A plugin's reported load for a stepped slot includes the cost of its steps.
