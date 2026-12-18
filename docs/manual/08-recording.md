# Recording and audio hardware
## Signal paths at a glance
| Source | Physical connection | Destination |
| --- | --- | --- |
| XLR microphone | Microphone → compatible interface/preamp → USB → Windows audio | Mono audio recording |
| USB microphone | USB → Windows audio input | Mono recording |
| Electric drum module, MIDI | USB MIDI or MIDI interface → PC | Drum Sampler / MIDI clip |
| Electric drum module, sound | Module audio out → compatible interface line input → PC | Mono/stereo audio |
| Keyboard or pad controller | USB MIDI → PC | MIDI instrument or mapped pad |

For a quick XLR setup, use a compatible microphone preamp/interface connected to the PC. Select the matching mono channel in Audio settings, make a five-second recording, then listen back. An XLR connector is handled by the hardware interface.
FLOW: XLR microphone | Compatible audio interface | USB / Windows audio | Alien Studio audio track
FLOW: Electronic drum module | USB MIDI or MIDI interface | Windows MIDI input | Alien Studio sampler / MIDI clip
FLOW: Electronic drum module | Module audio outputs | Interface line inputs | Alien Studio audio track

Alien Studio opens the audio device exposed to Windows. Follow the manufacturer's instructions for microphone power, gain and appropriate input type. MIDI captures events; audio captures the actual sound.

## Record a microphone take
![Audio lab with channel selection, Record take, tempo match and Recover takes.](screenshots/audio-lab.png)
1. Connect a USB microphone or an XLR microphone through its compatible audio interface. Confirm the interface appears in Audio settings.
2. Enable the desired input and output pair. Select an empty Session clip as the destination.
3. Open Audio lab. Choose Mono / input 1 or the configuration matching the physical channel.
4. Click Record take and choose a WAV file. Perform, stop and save.
5. Listen to the resulting clip. Recover takes is available for interrupted recordings.

This Audio lab path streams to disk with monitoring off. For track input workflows, use record-arm and the appropriate monitoring option, or the interface's own monitoring per its manual.

## Track recording and electronic drums
Select the input channel and record-arm the destination track. Monitor settings include Auto (armed track), Always and Off. Check the meters with a short test. Recording options includes count-in and latency compensation; use a stable buffer and verify a test against the metronome.

For editability, connect an electric drum module by MIDI and map its notes to a kit. Play each pad and inspect activity/velocity, then record the MIDI clip. For the module's built-in sound, connect its audio outputs to appropriate interface inputs and record the audio. Stereo requires two suitable channels. A module may expose MIDI only over USB; consult its manual.

If both streams are available, record them separately for flexibility. Test before a long session. Keep source audio and the project together.

## Diagnose recording issues
| Issue | Action |
| --- | --- |
| Device missing | Verify connection, Windows device availability and enabled channels |
| Silence | Check input channel and record-arm, then listen to the recorded clip |
| Crackles/dropouts | Stop, check sample rate, buffer, CPU and recording disk |
| Timing offset | Make a metronome-aligned test and inspect compensation |
| Interrupted take | Recover takes, preserve the original file |
Use headphones or a suitable monitor arrangement to avoid feedback. The [Windows audio checklist](https://github.com/ryanschrang/AlienStudio/blob/main/docs/WINDOWS_AUDIO_CHECKLIST.md) and long-recording guide describe physical acceptance.
