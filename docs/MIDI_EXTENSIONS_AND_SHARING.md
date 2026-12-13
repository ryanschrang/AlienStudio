# MIDI extension SDK and project sharing

## Install a MIDI extension

Save the example as a UTF-8 file named `Octave and launch.alienscript`. Go to **Tools > Script Console > Open script**, then choose **Preview** and **Apply**. JSON files and pasted scripts use the same format.

```json
{
  "version": 1,
  "commands": [
    {
      "command": "InstallMidiDevice",
      "args": {
        "track": 0,
        "devices": [
          { "kind": "pitch", "on": true, "params": [12] },
          { "kind": "velocity", "on": true, "params": [40, 110, 0] }
        ]
      }
    },
    {
      "command": "MapController",
      "args": { "source": "cc", "channel": 0, "controller": 16, "target": "pan", "track": 0 }
    },
    {
      "command": "MapController",
      "args": { "source": "note", "channel": 0, "controller": 36, "target": "scene", "slot": 0 }
    }
  ]
}
```

Track and slot numbers start at zero. MIDI channels in the JSON run from 0 through 15, corresponding to the hardware labels 1 through 16. MIDI note and controller numbers run from 0 through 127.

### Custom MIDI devices

`InstallMidiDevice` replaces a track's existing MIDI FX chain and gives each stage a fresh identity. The graph runs in array order during clip playback. A script can install one chain per track. Each chain can contain one to eight stages. Each stage has a `kind`, an `on` boolean for enabling or bypassing it, and a `params` array. The project stores the resulting chain, and you can edit it in the MIDI FX panel. Undo restores the previous chain and its automation together.

| Kind | Parameters in order |
| --- | --- |
| `pitch` | Semitones (−48 to 48) |
| `chord` | Chord (0 to 10 in panel order), inversion (0 to 3) |
| `arpeggiator` | Rate (1 to 6), order (0 to 4), octaves (1 to 4) |
| `scale` | Root (0 to 11, beginning at C), scale (0 to 9 in panel order) |
| `velocity` | Low and high (1 to 127), fixed (0 or 1) |
| `noteLength` | Duration (0 to 5), mode (0 for fixed, 1 for shorten) |
| `random` | Chance (0 to 100), pitch range (1 to 24), velocity spread (0 to 64) |
| `noteEcho` | Repeats (1 to 8), interval (0 to 4), decay (0 to 100), pitch step (−12 to 12) |

Extensions are data-only. Author custom behavior by composing the available stages or generating scripts with your own tools. The host validates the script on the message thread and the audio engine runs the existing fixed-storage MIDI processors.

### MIDI controller hooks

`MapController` subscribes an enabled device's CC or note to a project action. Use `source: "cc"` for continuous controls and either `"cc"` or `"note"` for presses. A targeted control or action replaces its previous mapping.

| Target | Extra arguments |
| --- | --- |
| `play`, `stop`, `stopAll` | None |
| `scene` | `slot` for the scene |
| `clip` | `track` and `slot` for the scene |
| `volume`, `pan`, `mute`, `solo` | `track` |
| `send`, `macro` | `track` and `slot` for the return or macro |
| `parameter` | `instance` as 16 hexadecimal digits and `parameterId` as text |

Use `ClearControllerMapping` with the same `source`, `channel`, and `controller` to release a binding. Save the project to keep the hooks. A mapped note can control clip or scene launches, transport, mute, or solo. The message-thread dispatcher enforces the same behavior as a mapping made with MIDI Learn.

## Share a project snapshot

1. Set up a shared folder with your sync provider or network share. Give collaborators access through that provider.
2. Choose **File > Publish shared snapshot**, then select the shared folder. Alien Studio adds a dated `.aliensnapshot` folder containing `Session.alienstudio` and its collected audio. Publishing includes current edits and preserves the local project's save and undo state.
3. Once the provider finishes syncing, your collaborator chooses **File > Open shared snapshot** and selects `Session.alienstudio` inside the snapshot folder. It opens as an unsaved project, so regular Save asks for a destination.
4. To work independently of the shared audio folder, use **File > Save portable copy** to collect the audio locally. To hand changes back, publish a new snapshot into the same shared folder.

Keep each snapshot folder intact and follow your provider's rules for making files available offline. Concurrent collaborators publish separate snapshots and choose which copy to continue from. Plugin binaries and third-party sample libraries inside plugins are installed separately on each computer.
