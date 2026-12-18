# MIDI controllers and surfaces
## MIDI input configuration
![Core Devices workspace with MIDI selector, Refresh, profile and sample browser. This installed-build overview predates the newest profile list.](screenshots/midi-settings.png)
Select MIDI on the toolbar. Enable the ordinary performance endpoint; use Ports to connect several devices and Refresh to retry. Automatic detects supported names, and Generic MIDI accommodates others. Confirm activity by playing a known sound. The DAW endpoint, often MIDIIN2/MIDIOUT2, is for surface controls and must be selected separately when appropriate.

## Akai MPK mini IV
1. Connect via USB. In MIDI Pad Bank choose Connect Mini IV. It opens the performance endpoint.
2. Set hardware pads to Note mode. Factory chromatic mapping uses channel 10, notes 36–51 for both groups of eight.
3. Choose 16 pads and the desired Drum samples, Synth / instrument or Session clips mode.
4. Use MIDI Learn for an alternate program/channel; select destination track and test release. MPK mini/Plus/IV profiles expose assignments where available.

[Akai MPK mini IV guide](https://support.akaipro.com/en/support/solutions/articles/69000872348-mpk-mini-iv-frequently-asked-questions).

## Akai Professional MPD218
Select Program 1 (chroma10) by holding PROG SELECT and tapping Pad 1. Connect USB, choose Connect MPD218 or enable its ordinary port. Use Automatic when several Akai controllers are connected.
| Hardware bank | MIDI notes on channel 10 | Drum Sampler pads |
| --- | --- | --- |
| A | 36–51 | 1–16 |
| B | 52–67 | 17–32 |
| C | 68–83 | 33–48 |
The profile exposes 48 pads and 18 knobs. Program 1 knob CCs are 3, 9, 12–15 (A), 16–21 (B), 22–27 (C) on channel 1. The sixteen-pad Pad Bank layout covers Bank A; B/C reach additional sampler pads. Pressure forwards as polyphonic aftertouch where applicable. Full Level/Note Repeat are hardware functions. Use MIDI Learn for custom programs.

[Akai MPD218 setup](https://support.akaipro.com/en/support/solutions/articles/69000820284-akai-pro-mpd218-setup-and-midi-configuration-in-mpc-beats).

## Novation FLkey 2 Mini 25
1. Connect via USB and choose Connect FLkey in Pad Bank. The ordinary MIDI endpoint may be called FLkey Mini MK2 MIDI or FLkey Mini MK2 25 MIDI In.
2. Select Drum pad mode. Default key channel is 1 and drum channel 10.
3. Choose FLkey 2 Mini (Ch 10, 84–99) for the chromatic range documented in FL Studio. If the hardware sends other notes outside that configuration, use MIDI Learn.
4. Choose FLkey 2 (HUI) in surface settings and the separate DAW input/output for supported mixer and transport control. Windows may name them MIDIIN2/MIDIOUT2.
5. Configure absolute custom encoder CCs in Novation Components and learn applicable parameters.

Control surface support covers volume, pan, track selection, mute, solo, banking and transport. FL Studio-specific scripts and proprietary display functions are outside the integration. [Novation settings](https://userguides.novationmusic.com/hc/en-gb/articles/35710660189202-FLkey-2-Mini-25-Settings) and [HUI setup](https://support.novationmusic.com/hc/en-gb/articles/35005140669842-How-to-setup-the-FLkey-2-as-a-HUI-device).

## Other devices, protocol and sync
| Device/protocol | Setup |
| --- | --- |
| Generic USB MIDI keyboard/drums | Ordinary MIDI input and Learn |
| Launchpad X | Dedicated control surface profile |
| APC Mini MK2 / Launchpad | Starter Pad Bank layout and matching hardware mode |
| Mackie MCU / HUI | Separate dedicated input/output |
| Ableton Link, MIDI clock, OSC | Sync source and applicable peer settings |

MIDI 2.0 UMP input/output work includes fixture testing, device pipes, encode/decode and output panel wiring (#886/#894). Compatible Windows MIDI Services and SDK-enabled endpoints are needed for hardware use; the probe refuses cleanly when unavailable. Full MIDI-CI, SysEx over UMP and high-resolution plugin delivery remain partial. The SysEx librarian handles supported MIDI 1.0 .syx capture/save/send.

Physical device tests are pending for the recently added hardware profiles. Use [MIDI Pad Bank setup](https://github.com/ryanschrang/AlienStudio/blob/main/docs/MIDI_PAD_BANK.md) for detailed notes.
