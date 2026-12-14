# Script Console

Open **Tools > Script Console** and paste a version 1 JSON script, or choose **Examples** for a starter. Choose **Commands** to list the allow-listed API in the preview pane. Choose **Preview** to see how the commands would change your current project. Choose **Apply** to commit the whole batch. **Save script...** writes the editor text as `.alienscript` or `.json`. **Edit > Undo Run script** reverts the batch in one step.

```json
{
  "version": 1,
  "commands": [
    { "command": "CreateTrack", "args": {} },
    { "command": "RenameTrack", "args": { "track": 0, "name": "Bass" } },
    { "command": "SetTrackPan", "args": { "track": 0, "pan": -0.25 } },
    { "command": "SetTempo", "args": { "bpm": 124 } }
  ]
}
```

Track, pattern, channel, scene, return, bus, and step numbers start at zero. Invalid commands or targets reject the batch. Review again if you edit the script or the project changes. Preview and Apply are available when the project is idle or playing and no recording or project operation is in progress.

## Tracks and mixer

| Command | Arguments |
| --- | --- |
| `CreateTrack` | (none) |
| `DeleteTrack` | `track` |
| `MoveTrack` | `track`, `to` |
| `RenameTrack` | `track`, `name` |
| `ColorTrack` | `track`, `colour` |
| `SetTrackVolume` | `track`, `gain` (linear) |
| `SetTrackPan` | `track`, `pan` (−1 left to 1 right) |
| `SetTrackMute` | `track`, `muted` |
| `SetTrackSolo` | `track`, `soloed` |
| `SetTrackArmed` | `track`, `armed` |
| `SetTrackMonitor` | `track`, `mode` |
| `SetTrackOutput` | `track`, `bus` |
| `SetTrackSend` | `track`, `return`, `level` |
| `SetTrackSendMode` | `track`, `return`, `preFader` |
| `SetMasterVolume` | `gain` |

## Scenes and clips

| Command | Arguments |
| --- | --- |
| `CreateScene` | (none) |
| `DuplicateScene` | `scene` |
| `MoveScene` | `scene`, `to` |
| `RenameScene` | `scene`, `name` |
| `DeleteScene` | `scene` |
| `CreateClip` | `track`, `scene` |
| `DuplicateClip` | `track`, `scene`, `toTrack`, `toScene` (optional `linked`) |
| `MakeClipUnique` | `track`, `scene` |
| `DeleteClip` | `track`, `scene` |
| `MoveClip` | `track`, `scene`, `toTrack`, `toScene` |

## Returns and buses

| Command | Arguments |
| --- | --- |
| `CreateReturn` | (none) |
| `RenameReturn` | `return`, `name` |
| `DeleteReturn` | `return` |
| `SetReturnVolume` | `return`, `gain` |
| `SetReturnPan` | `return`, `pan` |
| `SetReturnMute` | `return`, `muted` |
| `CreateBus` | (none) |
| `RenameBus` | `bus`, `name` |
| `DeleteBus` | `bus` |
| `SetBusVolume` | `bus`, `gain` |
| `SetBusPan` | `bus`, `pan` |
| `SetBusMute` | `bus`, `muted` |
| `SetBusSolo` | `bus`, `soloed` |

## Channel rack

| Command | Arguments |
| --- | --- |
| `AddRackChannel` | `sound` |
| `RemoveRackChannel` | `channel` |
| `RenameRackChannel` | `channel`, `name` |
| `SetRackChannelVolume` | `channel`, `volume` |
| `SetRackChannelPan` | `channel`, `pan` |
| `SetRackChannelMute` | `channel`, `muted` |
| `SetRackChannelSolo` | `channel`, `soloed` |
| `CreateRackPattern` | (none) |
| `SetRackStep` | `pattern`, `channel`, `step`, `on` |
| `SetRackStepValue` | `pattern`, `channel`, `step`, `field`, `value` |
| `FillRackSteps` | `pattern`, `channel`, `every` |
| `ClearRackSteps` | `pattern`, `channel` |
| `SetRackPatternLength` | `pattern`, `length` |
| `SetRackSwing` | `amount` |
| `CloneRackPattern` | `pattern` |
| `ClearRackPattern` | `pattern` |
| `RenameRackPattern` | `pattern`, `name` |

For a rack step value, use one of these field names: velocity, pan, pitch, probability, gate, nudge, ratchet, or condition.

## Project and launch

| Command | Arguments |
| --- | --- |
| `SetTempo` | `bpm` |
| `SetLaunchQuantization` | `steps` |
| `SetLivePreset` | `preset` |
| `SetProjectScale` | `root`, `type` |

## MIDI extensions

| Command | Arguments |
| --- | --- |
| `InstallMidiDevice` | `track`, `devices` (see [MIDI extensions](MIDI_EXTENSIONS_AND_SHARING.md)) |
| `MapController` | `source`, `channel`, `controller`, `target`, plus target-specific fields |
| `ClearControllerMapping` | `source`, `channel`, `controller` |

Version 1 accepts up to 64 commands and 64 KiB per script. Its capabilities are limited to the allow-listed project edits above. Use another language or tool to generate the JSON if you need loops or reusable functions. Commands that need decoded audio, clipboard payloads, or prepared plugin state stay outside this API.

See [MIDI extensions and project sharing](MIDI_EXTENSIONS_AND_SHARING.md) for custom chains and controller hooks.
