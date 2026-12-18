# Drum Sampler and Pad Bank
## Load samples and set the destination
![Drum Sampler: track/pad selectors, Load selected file, sample range, waveform and sixteen visible pads.](screenshots/drums.png)
Open More > Drums. The kit supports 128 MIDI-addressable pads per track, shown in groups of sixteen. Pads 1–16 correspond to notes 36–51; other groups use notes 52–127 and 0–35.
1. Choose Track and Pad, browse to a sound, and click Load selected file.
2. Confirm the pad name and source waveform. Choose MIDI input for the intended track.
3. Click or hold Play pad or the pad itself to audition. Use Clear pad to remove an assignment.
4. Save the project. Start with a known Starter Pack kick or snare if testing a new controller.

## Gate, sample range and slice behavior
The pad fixes in #851 address hold/release playback. A Gate pad plays until its slice ends or the input releases. Releasing early fades the sound with a small minimum release. One-shot plays the assigned slice through after a quick tap. Holding a Gate does not loop the sample.

1. Select a loaded pad and open Pad sound. Enable Gate when you want the press duration to determine playback.
2. Adjust release and hold the pad briefly, then release. Test again by holding until the sample boundary.
3. Enter Start frame and End (exclusive) and Apply range. End marks the first frame outside the played range. Whole sample restores the full source.
4. Use Slice to 8 pads to split into eight equal sections, or Auto slice for detected regions. Audition each new assignment.

Pads 3 and 4 start as a choke pair. A hit in the same configured choke group can cut another pad. Pad sound supports envelope, filters, tuning, volume/pan and available layer/processing controls. Recent per-pad additions include velocity layers, sends, inserts, VST3 and sample stretching. Confirm each layer with soft and hard strikes; compare processed samples against the source.

## Virtual MIDI Pad Bank
![Current-source Pad Bank component preview with sixteen pads and all three Connect shortcuts.](screenshots/current-pad-bank.png)
Open Devices > MIDI > Pad Bank. Select 4, 8, 12 or 16 pads and a mode:
- Drum samples — plays mapped sounds on the selected track. Select a pad and Browse to load audio.
- Session clips — maps consecutive scene slots on the selected track; choose a Bank or Use selected clip.
- Synth / instrument — consecutive notes beginning at C4.
- Mouse only (drums) — virtual audition without the hardware clip/pad mapping.

Select a virtual pad, click MIDI Learn and strike a physical pad to capture its MIDI note and channel. Unmap clears the binding. Pad count, colors and learned mappings are stored locally. The Pad Bank presents a small performance page; the Drum Sampler holds the full extended kit.

## Diagnose short or silent pads
| Symptom | Check |
| --- | --- |
| Stops while held | End frame, slice duration or a choke group |
| Continues after release | One-shot setting or long envelope release |
| Mouse works, hardware is silent | Performance port, MIDI input destination, controller note mode |
| Wrong sound | Hardware bank, note/channel, profile assignment and saved learned mapping |
| Processed sample silent | Bypass its insert FX and verify the source |
If a note hangs, release sustain, stop the transport and Refresh MIDI. A short sound ending at its sample boundary is expected. When reporting a problem, include sample range, gate setting, controller model and note/channel.
