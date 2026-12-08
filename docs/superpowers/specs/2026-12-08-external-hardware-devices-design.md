# External Instrument and External Audio Effect: design

Date: 2026-12-08. Status: waiting for approval.

## Intent

Use outside hardware as part of a project. A hardware synth plays a track's MIDI and its audio comes back into that
track's effects and mixer. An outboard compressor or reverb sits between two effects in a chain. Timing is corrected,
and the song can be exported with the hardware in it.

## What exists today

- A track can send notes and controllers to a MIDI port (`MidiOutputTarget`, format 62). The internal synth keeps
  playing too.
- Track input monitoring adds device input to a track, with no delay compensation.
- Delay compensation covers plugins and stock effects that report a latency, up to 96,000 samples
  (`PluginRuntime::maxDelay`).
- The app opens the audio device with no inputs and two outputs on every launch. Device choices are not saved. The
  settings window allows up to 32 inputs and only 2 outputs.
- The engine writes the mix to every output channel it is given (`ToneEngine.cpp`, end of `renderBlock`).
- Export is offline only: it renders a copy of the engine with no audio inputs. There is no real-time export.
- Stock devices go in effect slots only (`instantiateStock` refuses the instrument slot).

## Goals

1. An External Audio Effect that can be placed in any mixer effect chain: track, bus, return or master.
2. An External Instrument that can be placed in a track's instrument slot.
3. Round-trip latency measured with one button, adjustable by hand, and compensated like a plugin's latency.
4. A real-time export that includes the hardware.

## Non-goals

- Channel Rack channels, instrument layers and layer effect chains.
- MIDI hardware inserts, CV/gate, cue mixes and talkback.
- Real-time freeze and real-time stem export.
- Following sample-rate changes automatically. A stale measurement is flagged and measured again by the user.

## Anti-goals

- An export that finishes with silence where the hardware should be.
- A send that reaches the monitor outputs and feeds back.
- Any change to how a project without these devices sounds or exports.

## Constraints

- No allocation, lock, blocking call or logging in the audio callback.
- Original code only, no new dependency.
- Each part is its own pull request with a note in `docs/changes/`; roadmap and checklist are not edited.
- Builds run one target at a time with low load.

## Approaches

| Approach | Trade-off |
| --- | --- |
| **A. Built-in devices in the existing instrument and effect slots** (chosen) | Fits anywhere in a chain, saved and undone like other devices, latency compensation is already there. Needs a way for a device to reach hardware channels. |
| B. Routing settings on the track | Smaller change, but cannot sit between two effects, and needs its own latency and save code. |
| C. A bundled VST3 plugin | A hosted plugin cannot reach the audio device's other channels. Not workable. |

## Design

### Reaching the hardware

The engine owns a `HardwareIO` value for the current block: pointers to the device inputs and outputs, advanced by the
sub-block offset. It hands it to each external device when the device is prepared. The device reads its return from the
inputs and adds its send to the outputs. Offline and in tests the pointers are null (or fakes), and a missing channel
reads as silence and takes no send.

Ports are stored as channel numbers among the enabled channels, the same convention as a track's record input.

- Sends cannot use outputs 1 and 2, which carry the mix. A two-output interface therefore cannot run a hardware
  insert, and the device says so. An External Instrument needs no spare output.
- The mix goes to outputs 1 and 2 only. Outputs from 3 up are silent unless a device sends to them.
- Two devices may use the same send channel; their sends are summed, and each device says the channel is shared.
- The audio settings window allows up to 32 outputs.
- The audio device settings are saved per computer (not in the project) and restored at launch, so the enabled
  channels survive a restart.

### External Audio Effect (part 1)

A stock effect, "External Audio Effect".

Controls: send (mono or stereo pair), return (mono or stereo pair), send gain, return gain, Dry/Wet, latency in
samples, manual offset in milliseconds, Ping.

The dry signal is delayed by the same latency as the return, so Dry/Wet stays in phase. Bypass passes audio through,
sends nothing and reports no latency, as other bypassed devices do.

The device reports `round trip + offset` as its latency, never below zero or above the host limit.

### Latency ping

The user presses Ping. The device sends one short click at -12 dBFS and counts samples until the return rises above a
threshold set from the noise heard just before. It gives up after 2 seconds with "No signal came back", and keeps the
old value. During a ping the device passes no audio.

The result is saved with the sample rate and buffer size it was measured at. If either differs later, the device shows
"Measured at a different setting, ping again" and keeps using the value converted to time.

The count and the detection run on the audio thread with fixed memory; the window reads the result.

### External Instrument (part 2)

A stock instrument, "External Instrument", in the track's instrument slot.

Controls: MIDI output port and channel, return (mono or stereo pair), return gain, latency, manual offset, Ping.

- The port and channel are the track's existing `MidiOutputTarget`, set with the existing command. The MIDI Out panel
  and the device show the same values.
- Because the instrument slot is filled, the internal synth and drum sampler do not play. Removing the device brings
  them back. A MIDI output set without this device behaves as it does today.
- Ping sends one note (C3, velocity 100) to the port and measures when the return starts, then sends the note-off. A
  slow attack makes the figure late, which the manual offset corrects.
- A missing port or return channel leaves the track silent and says why on the device.
- The existing all-notes-off on stop, seek, loop wrap and device change is unchanged.

### Delay compensation

Both devices report their latency through the existing path, so other tracks wait for them. A new measurement or offset
grows the alignment lines on the message thread (`reserveAlignment`).

Live monitoring through these devices has the hardware's round trip. That cannot be removed.

### Export before part 3

Offline export, stem export and freeze refuse when an active (not bypassed) external device would be rendered, naming
the track and device. This ships in part 1, so no silent export is ever possible.

### Real-time export (part 3)

The export window gains a "Real time" choice, preselected and required when the project has an active external device.

- The song plays once through the open device from the range start. The master output is recorded to a temporary file
  through a fixed queue, written by a background thread. The first `total latency` samples are skipped and the tail is
  kept, as in offline export.
- Metronome, previews and reference listening are not recorded.
- The file is written at the device's sample rate. Format, bit depth, dither and normalizing work as they do now.
- Cancel, a device change, a queue overflow or a late callback that drops audio ends the export with a message and
  leaves any existing file unchanged.
- Editing and transport controls are blocked while it runs.

### Saving

Each device saves its settings in its own state, like other stock effects. A new project format number marks projects
that use them, so an older build refuses them with its usual "saved by a newer version" message instead of dropping
the device.

## Testing

Automated, with fake hardware buffers (a delay line standing in for the cable):

- Send lands on the chosen channels only, and never on outputs 1 and 2.
- Ping finds a known delay to the sample, including across block boundaries, and times out on silence.
- A return with a known delay lines up with a direct track to the sample.
- External Instrument: one note-on and one note-off reach the port, the internal synth stays silent.
- Offline export, stems and freeze refuse; they are unchanged without these devices.
- Save and reload; missing channels load without error.
- Real-time export of a software-only project with no random elements matches the offline render sample for sample
  at the same rate, driven by a fake device.

Not provable without hardware, and listed as unverified in each pull request: real round-trip accuracy, driver latency
behaviour, MIDI jitter, and how a hardware synth sounds in time. These need an interface with at least four outputs or
a loopback cable.

## Delivery

| Pull request | Contents |
| --- | --- |
| 1 | `HardwareIO`, output channels, saved device settings, External Audio Effect, ping, export refusal |
| 2 | External Instrument |
| 3 | Real-time export |

## Left to the builder

Class and file layout, the ping detector's exact threshold, and the device windows' layout, which follows the existing
stock effect editors.
