# Recording audio

This chapter explains how to connect microphones, instruments and electronic drums, and how to record them. Alien Studio records audio directly to disk, so long recordings do not fill the computer's memory.

## Connecting audio sources

Alien Studio records from any input that Windows exposes through the audio device selected in **Audio settings**. Your audio interface handles the physical connection, the microphone preamplifier and phantom power.

| Source | Connection | Records as |
| --- | --- | --- |
| XLR microphone | Microphone › audio interface or preamp › USB › Windows | Mono audio |
| USB microphone | USB › Windows | Mono audio |
| Guitar, bass or keyboard audio | Instrument or line input of an audio interface | Mono or stereo audio |
| Electronic drum module (sound) | Module audio outputs › interface line inputs | Mono or stereo audio |
| Electronic drum module (notes) | USB MIDI, or a MIDI interface | MIDI notes |

FLOW: XLR microphone | Audio interface | USB / Windows audio | Alien Studio audio track
FLOW: Electronic drum module | USB MIDI or MIDI interface | Windows MIDI input | Drum Sampler or MIDI clip
FLOW: Electronic drum module | Module audio outputs | Interface line inputs | Alien Studio audio track

Follow the manufacturer's instructions for gain, phantom power and the input type of your interface. MIDI records the notes that you play. Audio records the actual sound.

> **Caution:** Use headphones while you record with a microphone, or turn the monitors down, to prevent feedback.

## Recording a take in Audio lab

![Audio lab, with the input channel selector, Record take, tempo matching and Recover takes.](screenshots/audio-lab.png)

Audio lab is the quickest way to record a single take into a Session clip.

1. Connect the microphone or instrument. Confirm that the interface appears in **Audio settings** and that the input is enabled.
2. In **Session**, select an empty cell as the destination.
3. Choose **More › Audio lab**.
4. Select the input configuration that matches the physical input, for example **Mono / input 1**.
5. Click **Record take** and choose a WAV file name.
6. Perform, then click **Stop & save take**.
7. Play the new clip to check the recording.

A take over 128 MiB of audio in memory (about 11 minutes of mono or 6 minutes of stereo at 48 kHz) plays from disk, so keep its WAV file where you saved it. Tools that need the audio in memory, such as **Audio to MIDI** and denoising, are not available for such a take. Tempo-matched copies and recovered takes load the same way.

Audio lab records with input monitoring off. To hear yourself while you record, use the direct monitoring of your audio interface, or record on a track as described in the next section.

## Recording on a track

Each track header has a round arm button, which turns red when the track is armed, and shows the track's input under its name.

1. Right-click the track name and choose its **Input**: one channel, or a stereo pair, from the inputs enabled in **Audio settings**.
2. Click the arm button to arm the track for recording.
3. Right-click the track name again and choose how it monitors the input:

| Monitoring | Behaviour |
| --- | --- |
| **Auto (while armed)** | You hear the input while the track is armed |
| **In (always)** | You always hear the input |
| **Off** | You never hear the input through Alien Studio |

What you hear passes through the track's effects, volume, pan, mute and solo. A thin meter along the bottom of the track header shows the input level.

4. Make a short test recording and check the level on the meter. The loudest parts should stay clearly below 0 dB.
5. Open **Recording options** to set the count-in and latency compensation.
6. Click **Record**, perform, then stop.

> **Tip:** Record a short test against the metronome before a long session. If the recording is late or early, adjust the latency compensation in **Recording options**.

## Recording electronic drums

An electronic drum module can send MIDI notes, audio, or both.

- **MIDI** gives you editable notes. Connect the module by USB MIDI or with a MIDI interface. Map its notes to a Drum Sampler kit, play each pad to check the velocity, then record a MIDI clip.
- **Audio** records the module's own sounds. Connect its audio outputs to the line inputs of your interface. A stereo recording needs two inputs.

If both are available, record them at the same time on separate tracks. You can then choose later whether to use the module's sound or a sampler kit. Some modules send MIDI only over USB. See the module's manual.

## Recovering interrupted takes

If Alien Studio or the computer stops during a recording, the audio already written to disk is kept. Click **Recover takes** in Audio lab to restore interrupted recordings. Keep the original recording files until you have checked the recovered take.

## Troubleshooting recording

| Problem | What to check |
| --- | --- |
| The interface is not listed | The cable and power, the Windows device list and the enabled channels in **Audio settings** |
| The recording is silent | The selected input channel, the arm button and the interface gain |
| Clicks or dropouts | The sample rate and buffer size, the CPU load and the recording drive |
| The recording is out of time | Record a test with the metronome and adjust latency compensation |
| A take was interrupted | **Recover takes** |
