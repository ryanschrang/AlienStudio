# Script Console

Open **Tools > Script Console** and paste a version 1 JSON script or a [JavaScript program](#javascript), or choose **Examples** for a starter. Choose **Commands** to list the allow-listed API in the preview pane. Choose **Preview** to see how the commands would change your current project. Choose **Apply** to commit the whole batch. **Save script...** writes the editor text as `.alienscript`, `.js` or `.json`. **Edit > Undo Run script** reverts the batch in one step.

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

## JavaScript

A script that does not start with `{` runs as JavaScript. Use it when you need loops, conditions or what is already in the project:

```js
project.tracks.forEach((t, track) => {
  if (/bass/i.test(t.name)) run('SetTrackVolume', { track, gain: t.gain * 0.8 });
});
log(project.tracks.length, 'tracks checked');
```

| Name | What it does |
| --- | --- |
| `run(command, args)` | Adds one of the commands above. Nothing changes until you choose **Apply**. |
| `log(...)` | Writes a line above the preview. `console.log` does the same. |
| `project` | A read-only copy of the project, as it was before the script. |

`project` holds `tempo`, `launchQuantization`, `masterGain`, `scale` (`root` and `type`, or `null`), `tracks`, `scenes` and `rack`:

- `tracks[i]`: `name`, `gain`, `pan`, `muted`, `soloed`, `armed`, `colour`, `clips` (each with `scene` and `name`)
- `scenes[i]`: `name`
- `rack`: `swing`, `channels[i]` (`name`, `volume`, `pan`, `muted`, `soloed`) and `patterns[i]` (`name`, `length`, and `steps`, which lists the steps that are on for each channel, or `null` for a channel with piano roll notes)

`project` does not change while the script runs. A track that the script creates comes after `project.tracks.length - 1`.

The program runs when you choose **Preview**. It can use the JavaScript language only: it has no files, network, timers, modules or promises. It is stopped after 1 second, or when it uses more than 64 MiB of memory. It can run up to 256 commands.

## Limits

A JSON script can hold up to 64 commands. Any script can be up to 64 KiB. Its capabilities are limited to the allow-listed project edits above. Commands that need decoded audio, clipboard payloads, or prepared plugin state stay outside this API.

See [MIDI extensions and project sharing](MIDI_EXTENSIONS_AND_SHARING.md) for custom chains and controller hooks.
