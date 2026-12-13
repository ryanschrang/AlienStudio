# Script Console

Open **Tools > Script Console** and paste a version 1 JSON script. Choose **Preview** to see how the commands would change your current project. Choose **Apply** to commit the whole batch. **Edit > Undo Run script** reverts the batch in one step.

```json
{
  "version": 1,
  "commands": [
    { "command": "RenameTrack", "args": { "track": 0, "name": "Bass" } },
    { "command": "SetTrackPan", "args": { "track": 0, "pan": -0.25 } },
    { "command": "SetTempo", "args": { "bpm": 124 } }
  ]
}
```

Track, pattern, channel, and step numbers start at zero. Invalid commands or targets reject the batch. Review again if you edit the script or the project changes. Preview and Apply are available when the project is idle or playing and no recording or project operation is in progress.

| Command | Arguments |
| --- | --- |
| `RenameTrack` | `track` (integer), `name` (text) |
| `SetTrackVolume` | `track` (integer), `gain` (linear gain) |
| `SetTrackPan` | `track` (integer), `pan` (−1 left to 1 right) |
| `SetTrackMute` | `track` (integer), `muted` (boolean) |
| `SetTempo` | `bpm` (integer) |
| `SetRackStep` | `pattern`, `channel`, `step` (integers), `on` (boolean) |
| `SetRackStepValue` | `pattern`, `channel`, `step` (integers), `field` (text), `value` (integer) |

For a rack step value, use one of these field names: velocity, pan, pitch, probability, gate, nudge, ratchet, or condition.

Version 1 accepts up to 64 commands and 64 KiB per script. Its capabilities are limited to the project edits in the table. Use another language or tool to generate the JSON if you need loops or reusable functions.

See [MIDI extensions and project sharing](MIDI_EXTENSIONS_AND_SHARING.md) for custom chains and controller hooks.
