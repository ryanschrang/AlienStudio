# Troubleshooting

This appendix lists solutions to common problems. Start with the first check in each row. Most problems are caused by a device setting or by routing.

## Audio and playback

| Problem | What to check |
| --- | --- |
| No sound at all | The audio device and the enabled output pair in **Audio settings**, the system volume, and a known built-in sound |
| A pattern plays but the song is silent | The Song contains placements, and **Song mode** is on |
| One track is silent | **Mute** and **Solo**, the fader, the track output and the instrument or audio assigned to the track |
| Clicks, crackles or dropouts | A larger buffer size, the audio driver, the CPU load, and the speed of the drive that holds your audio |
| The interface is slow to respond to playing | A smaller buffer size |

## MIDI and controllers

| Problem | What to check |
| --- | --- |
| The controller is silent | The USB connection, the enabled performance port, the destination track and the controller's note mode |
| Some pads play the wrong sound | The controller's bank, note and channel, the profile and any learned mappings |
| A note hangs | Release the sustain pedal, stop the transport and click **Refresh** in the MIDI settings |
| The control surface does not respond | The surface's separate DAW input and output port |

## Drum Sampler pads

| Problem | What to check |
| --- | --- |
| A pad stops while held | The end frame, the slice length and choke groups |
| A pad continues after release | The pad uses **One-shot**, or a long release time |

## Recording, plugins and files

| Problem | What to check |
| --- | --- |
| An input is not available | The interface, the driver, the enabled input channel and the arm button |
| A plugin is blocked or not loaded | The scan log, the plugin format (64-bit VST3 or CLAP), and **Scan plugins... › Blocked plugins (crashed while playing)** |
| A project does not open because of a plugin | **File › Open project with plugins off...** |
| Media is missing | The original location of the files, or the media folder of a portable copy |
| The window layout is confusing | **View › Dock all views**, `Shift+Tab`, or **Reset window layout** |

## Reporting a problem

If you cannot solve a problem, report it in the [Alien Studio repository](https://github.com/ryanschrang/AlienStudio/issues). Include:

- The version of Alien Studio. Choose **Help › About Alien Studio...** to see it, for example 1.0.3450.
- Your audio device, driver, sample rate and buffer size.
- The model of your MIDI controller, if one is involved.
- The steps that cause the problem.
- The scan log or plugin host log, if a plugin is involved.
- If possible, a small project that shows the problem.
