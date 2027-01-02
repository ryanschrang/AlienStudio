# Visual device builder (EXT-01), version 1

A design record. What is unfinished is listed in [REMAINING_WORK.md](REMAINING_WORK.md).

## What it is

Plug Studio (REQ-21) already builds a device from Alien Studio's stock effects, names knobs, saves it as a
`.aliendevice` file and puts it on a track as one slot. Its blocks can only run one after another.
Version 1 of the device builder adds **wiring**: blocks are boxes in a patch view, and wires say what feeds
what. One output can feed several blocks (parallel paths), several wires can feed one input (they are added
together), each wire has a level, and a wire from **In** straight to **Out** is the dry signal.

No code is written by the user. No new DSP, no new command and no second device format.

## Pieces

| Piece | Where | Job |
| --- | --- | --- |
| Wire, checks, order, delay plan | `src/DeviceWiring.h` | A `Wire` is `from` (a block, or In), `to` (a block, or Out) and a level. A graph is refused if it loops, repeats a wire, points at a block that is not there, or has a level outside 0 to 2. |
| DSP | `src/UserDeviceEffect.h` | The slot runs its blocks in wiring order. Parallel paths are delayed to line up when a tool has latency. |
| File and state | `src/UserDevice.h` | A wired device is file version 2. A device without wires is still version 1. |
| Edits | `src/PlugStudioModel.h` | Connect, disconnect, set a level, go back to a chain. One studio Undo step each. |
| Patch view | `src/PlugStudioPatch.h` | Draws the blocks and wires. Drag from one box to another to wire them, or click a box to tick its inputs. |

Knobs are the device's eight macros, as before: each moves block settings and is an automatable parameter.

## Rules

- **A chain stays a chain.** A device has no wires until the user changes one. Then the chain is written out
  as wires and edited. "Back to chain" drops them.
- **Limits:** a wired device holds at most 16 blocks and 64 wires. Levels are 0 to 2 (up to +6 dB).
- **A device must reach Out** to be saved or inserted.
- **Audio thread:** buffers and delay lines are allocated on the message thread when a device is loaded. The
  audio thread only tries the existing spin lock; while a new wiring is swapped in, the input passes.
- **Bad input is refused whole.** A file with a bad wire does not open. A project slot with a bad wire loads no
  blocks and passes its input.
- **Project format:** an older build would play a wired slot as a chain, so the format moves to 171
  (170 is taken by the open pull request 1304).

## Not in version 1

- MIDI tools: no note or controller blocks. A device is an audio effect.
- Instruments: no oscillators, envelopes or voices.
- Modulation blocks (LFO, envelope follower) and feedback loops.
- Third-party plug-ins, outboard hardware or another user device as a block.
- Drawing a panel of your own: the face is the name, colour and eight knobs.
- Moving boxes by hand: the patch view lays them out itself.
- **Insert blocks** for a wired device, because a rack runs its effects in a line.
