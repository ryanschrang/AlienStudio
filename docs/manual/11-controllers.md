# MIDI controllers and control surfaces

Alien Studio works with any class-compliant USB MIDI keyboard, pad controller or MIDI interface. Several controllers have dedicated profiles that set up their pads and controls automatically. Control surfaces such as Mackie Control and HUI devices control the mixer and transport.

## MIDI input settings

![The Devices panel with the MIDI selector, Refresh, the controller profile and the sample browser.](screenshots/midi-settings.png)

1. Click **MIDI** on the toolbar.
2. Enable the controller's ordinary performance input. Click **Ports** to use several devices at the same time.
3. Choose a controller profile. **Automatic** detects supported controllers by name. **Generic MIDI** works with all other devices.
4. Play a few notes and confirm that a known sound plays.
5. If you connect a device while Alien Studio is running, click **Refresh**.

> **Note:** Many controllers have two ports: a performance port for notes and a separate DAW port for transport and mixer control. On Windows, the DAW port is often named **MIDIIN2** and **MIDIOUT2**. Select the DAW port only in the control surface settings, not as a performance input.

MIDI input and destination are separate settings. After you enable a controller, route its notes to a synth, a Session track or a Drum Sampler kit. Release all notes before you change the destination or unplug a controller.

## Akai Professional MPK mini IV

1. Connect the MPK mini IV with USB.
2. In the **Pad Bank**, click **Connect Mini IV**. Alien Studio opens the controller's performance port.
3. Set the controller's pads to Note mode. The factory mapping sends notes 36–51 on MIDI channel 10 for both pad banks.
4. In the Pad Bank, choose 16 pads and the **Drum samples**, **Synth / instrument** or **Session clips** mode.
5. Strike each pad and confirm that the correct sound plays and stops.

If you use a different program or channel on the controller, map the pads with **MIDI Learn**. The MPK mini, MPK mini Plus and MPK mini IV profiles provide their own assignments. See also the [Akai MPK mini IV support article](https://support.akaipro.com/en/support/solutions/articles/69000872348-mpk-mini-iv-frequently-asked-questions).

## Akai Professional MPD218

1. On the MPD218, select Program 1 (chroma10): hold **PROG SELECT** and tap Pad 1.
2. Connect the MPD218 with USB.
3. In the **Pad Bank**, click **Connect MPD218**. If several Akai controllers are connected, choose the **Automatic** profile.

The profile provides 48 pads and 18 knobs:

| Pad bank | MIDI notes (channel 10) | Drum Sampler pads |
| --- | --- | --- |
| A | 36–51 | 1–16 |
| B | 52–67 | 17–32 |
| C | 68–83 | 33–48 |

In Program 1, the knobs send CC 3, 9 and 12–15 (bank A), 16–21 (bank B) and 22–27 (bank C) on MIDI channel 1. Pad pressure is sent as polyphonic aftertouch. Full Level and Note Repeat are functions of the hardware. The sixteen-pad Pad Bank layout covers bank A. Banks B and C play Drum Sampler pads 17–48. For a custom program, use **MIDI Learn**. See also the [Akai MPD218 setup article](https://support.akaipro.com/en/support/solutions/articles/69000820284-akai-pro-mpd218-setup-and-midi-configuration-in-mpc-beats).

## Novation FLkey 2 Mini 25

1. Connect the FLkey with USB.
2. In the **Pad Bank**, click **Connect FLkey**. Windows can name the performance port **FLkey Mini MK2 MIDI** or **FLkey Mini MK2 25 MIDI In**.
3. Put the FLkey in Drum pad mode. The keys send on MIDI channel 1 and the pads on channel 10 by default.
4. Choose the **FLkey 2 Mini (Ch 10, 84–99)** layout. If your FLkey sends other notes, map the pads with **MIDI Learn**.
5. For mixer and transport control, choose **FLkey 2 (HUI)** in the control surface settings and select the FLkey's separate DAW input and output.
6. To use the encoders, set them to absolute CC values in Novation Components, then map them to parameters with MIDI Learn.

In HUI mode the FLkey controls volume, pan, track selection, mute, solo, bank changes and the transport. FL Studio scripts and the proprietary display functions are not supported. See also the Novation [FLkey 2 Mini settings](https://userguides.novationmusic.com/hc/en-gb/articles/35710660189202-FLkey-2-Mini-25-Settings) and [HUI setup](https://support.novationmusic.com/hc/en-gb/articles/35005140669842-How-to-setup-the-FLkey-2-as-a-HUI-device) articles.

## Ableton Push 2

1. Connect the Push 2 with USB and close Ableton Live.
2. Choose **Ableton Push 2** in the control surface settings. Alien Studio looks for the **User** port (Windows names it **MIDIIN2 (Ableton Push 2)** and **MIDIOUT2 (Ableton Push 2)**) and switches the Push to User mode. If it shows **Choose DAW ports**, pick those two under **Ports...**.
3. The 8 by 8 pads launch Session clips, with the top row as the first scene of the bank. The column of buttons to the right of the pads launches scenes. The arrow buttons move the bank by eight tracks or scenes.

A pad is blue when its clip is ready, green when playing, pulsing green when queued, red when offline and dark when empty. Choosing **Control surface off** returns the Push to Live mode.

The display, encoders, touch strip and other buttons are not used. Push 1 and Push 3 are not supported.

## Other controllers and control surfaces

| Device or protocol | Setup |
| --- | --- |
| Any USB MIDI keyboard or drum controller | Enable it as an ordinary MIDI input. Use **MIDI Learn** for pads and controls. |
| Novation Launchpad X | Dedicated control surface profile |
| Ableton Push 2 | Dedicated control surface profile for clips and scenes |
| Akai APC Mini MK2, Novation Launchpad | Starter **Pad Bank** layout. Set the hardware to the matching mode. |
| Mackie Control (MCU) and HUI surfaces | Select the surface's separate DAW input and output in the control surface settings |

## Mapping controls by pointing

**Map MIDI** in the Mixer links a hardware control to the control under the pointer.

1. Click **Map MIDI** in the Mixer.
2. Point at a track's volume, pan, **Mute** or **Solo**.
3. Move a knob or fader, or strike a pad, on your controller. A message confirms the link.
4. Point at the next control, or click **Map MIDI** again to stop.

## Synchronisation and remote control

Alien Studio can synchronise its tempo and transport with other applications and devices:

- **Ableton Link** shares tempo, phase, and play and stop with other Link-enabled applications on the same network. A change you make in Alien Studio is also sent to the others.
- **MIDI clock** sends or follows tempo and transport over MIDI.
- **MIDI Time Code** (MTC) sends or follows a position in time, for example with a tape machine or video system. Alien Studio sends 30 frames per second, non-drop.
- **OSC** (Open Sound Control) accepts remote-control messages over the network. To drive Alien Studio from an app that sends its own addresses, open **OSC remote control...** in the options and type one mapping per line in **Custom addresses**: your address, a space, then the built-in address, such as `/fader1 /track/1/volume` or `/go /transport/play`. A mapped message is checked exactly like the built-in one. When feedback is on, what Alien Studio reports about that control (play or stop, tempo, a track's mute or solo) is also sent to your address.

To follow another device or application, choose the source from the sync selector in the transport: **Sync: Internal**, **Sync: MIDI Clock**, **Sync: Ableton Link**, **Sync: MTC / SMPTE** or **Sync: OSC**. The choice is saved with the project. Then set up the matching option in the other application.

To send clock or time code, open the MIDI output settings in the **Devices** panel, choose a track's output port and turn on **Clock** or **Timecode**. When you move the Song position while playback is stopped, Alien Studio sends the new position as time code.

## MIDI 2.0 and SysEx

Alien Studio can send and receive MIDI 2.0 Universal MIDI Packets (UMP) through Windows MIDI Services. This requires a compatible Windows MIDI Services installation and a MIDI 2.0 device. If Windows MIDI Services is not available, Alien Studio uses MIDI 1.0 as normal. MIDI-CI, a SysEx librarian for UMP and high-resolution plugin delivery are not yet supported.

The **SysEx librarian** captures, saves and sends MIDI 1.0 System Exclusive (.syx) data, for example to back up the patches of a hardware synth.
