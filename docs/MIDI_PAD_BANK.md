# MIDI Pad Bank

Open **Devices > MIDI > Pad Bank**. Choose **Session clips**, **Drum samples**, or **Synth / instrument**, then click a pad to play it.

- **Session clips** uses consecutive slots on the selected track. Choose **Use selected clip** to put the selected slot on Pad 1, or choose a **Bank** to jump to a page of slots. Launching a populated slot switches the transport to Session playback.
- **Drum samples** plays the selected track's drum pads. Select a pad and use **Browse** to load a sample. In clip mode, **Browse** loads audio into an empty Session slot.
- **Synth / instrument** auditions the selected track's instrument with short notes starting at C4. Each pad is one semitone higher.
- **Pads per bank** offers 4, 8, 12, or 16 pads. The size, pad colours, and learned notes are kept locally.

## Akai MPK mini IV

1. Choose **Connect Mini IV** in the Pad Bank. It opens the performance MIDI port. On Windows this is usually named **MPK mini IV**. Akai lists the performance and DAW control ports separately. [Akai MPK mini IV port guide](https://support.akaipro.com/en/support/solutions/articles/69000872348-mpk-mini-iv-frequently-asked-questions)
2. Set the hardware pads to send **notes**. The automatic mapping recognizes channel 10, notes 36–51, on the MPK mini IV performance port. Choose **16 pads** to use both groups of eight.
3. If your hardware program sends different notes or uses another channel, click the desired on-screen pad, choose **MIDI Learn**, then tap the hardware pad. Learn takes priority over the automatic layout.

For clip launch, choose **Session clips**, select a populated slot in Session, and click **Use selected clip**. Tap the first mapped hardware pad. Use the on-screen pad to check the clip and track independently of the hardware mapping.
## Akai MPD218

1. Connect the MPD218 using USB. Select the chromatic preset (Program 1, chroma10) by holding PROG SELECT and pressing Pad 1. The device is class-compliant. [Akai setup guide](https://support.akaipro.com/en/support/solutions/articles/69000820284-akai-pro-mpd218-setup-and-midi-configuration-in-mpc-beats).
2. In MIDI settings choose the MPD218 port, or open Pad Bank and choose **Connect MPD218**. Automatic detects the device. The MPD218 profile also exposes separate assignments for 48 pads and 18 knobs. Use Automatic when both your MPK and MPD are connected.
3. For drum sampling, route MIDI to the drum track, load samples into its first 48 Drum Sampler pads, and use the hardware PAD BANK A, B and C. Enable Gate per sample for early release with a fade.

The Program 1 chromatic layout sends the following notes (channel 10). The separate Pad Bank window's 16-pad layout covers Bank A, while Banks B and C reach the additional Drum Sampler pads directly.

| Hardware bank | MIDI notes | Drum Sampler pads |
| --- | --- | --- |
| A | 36-51 | 1-16 |
| B | 52-67 | 17-32 |
| C | 68-83 | 33-48 |

The six CTRL BANK knobs send CCs on channel 1. Program 1 uses CC 3, 9, 12-15 (bank A), 16-21 (B), and 22-27 (C). These assignments can be changed using the active controller profile or MIDI Learn for mixer and plug-in parameters. [Factory chromatic preset data](https://github.com/mungewell/mpd-utils/blob/master/preset_mpd218/Preset1-chroma10.mpd218).

Other MPD218 programs or custom presets can send different notes and CCs. Use the MIDI Learn feature or the hardware editor to match the desired control. Full Level and Note Repeat are hardware functions. Pad pressure messages are forwarded as MIDI polyphonic aftertouch.

## Novation FLkey 2 Mini 25

1. Connect the controller by USB and choose **Connect FLkey** in Pad Bank (or select its ordinary MIDI port in MIDI settings). It may appear as **FLkey Mini MK2 MIDI** or **FLkey Mini MK2 25 MIDI In** in Windows. Automatic recognizes this port and forwards the keyboard, pads, wheels, pedal and programmed encoder CCs.
2. Set the hardware to Drum pad mode. The controller defaults to key channel 1 and drum channel 10. To map the documented chromatic 84-99 pad range, select **FLkey 2 Mini (Ch 10, 84-99)** from Controller layouts. The layout uses notes in ascending order, starting at the lower-left hardware pad. If the hardware sends another note range or channel outside FL Studio, use **MIDI Learn** for each pad. Select Drum samples and load samples into the virtual pads. [Novation settings](https://userguides.novationmusic.com/hc/en-gb/articles/35710660189202-FLkey-2-Mini-25-Settings) and [drum layout](https://userguides.novationmusic.com/hc/en-gb/articles/35710659717906-Working-with-the-FLkey-2-Mini-25-in-FL-Studio).
3. To use mixer and transport control, choose **FLkey 2 (HUI)** in Alien Studio's control-surface settings and use the separate DAW input/output (MIDIIN2/MIDIOUT2 or DAW In/Out). Select the supported HUI modes on the controller. The Alien Studio HUI surface supports volume, pan, track selection, mute, solo, banking and transport. [Novation HUI setup](https://support.novationmusic.com/hc/en-gb/articles/35005140669842-How-to-setup-the-FLkey-2-as-a-HUI-device).
4. For custom encoder modes, configure absolute MIDI CC messages in Novation Components and use Alien Studio MIDI Learn. [Novation Components guide](https://support.novationmusic.com/hc/en-gb/articles/35227065484562-FLkey-2-Components-Guide).

Physical controller testing is still pending. The dedicated FL Studio scripting functions and proprietary display feedback are outside the HUI integration.
