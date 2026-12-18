# Instruments and plugins

Alien Studio includes built-in synths and samplers, and hosts third-party VST3 instruments and effects. Every third-party plugin is checked in a separate process before it loads, so a faulty plugin cannot easily stop the application.

## Built-in instruments

Open the **Devices** panel (`Shift+Tab`) to browse the factory sounds of the built-in synth.

1. Search or browse the sound list.
2. Click **Audition C4** to hear the selected sound.
3. Click **Use preset** to assign it, or **Edit synth** to change its settings.

Assign instruments to Session tracks in the **Mixer**. Each Channel Rack channel can have its own synth, sample or plugin.

> **Tip:** If a third-party instrument does not make a sound, first confirm that a built-in sound plays on the same track. This tells you whether the problem is in the plugin or in the routing.

## Installing and scanning VST3 plugins

Alien Studio hosts 64-bit (x64) VST3 plugins. On Windows, a VST3 plugin can be a single `.vst3` file or a folder ending in `.vst3`. Always keep the complete bundle.

1. Install the plugin with its own installer.
2. Choose **More › Plugins**.
3. Click **Scan VST3**. Scan the standard VST3 folders, a folder and its subfolders, or a single plugin.
4. Wait for the scan and the safety check to finish.
5. Add an instrument to an instrument slot, or an effect to an effect rack.
6. Open the plugin's editor and play a few notes or some audio.
7. Save the project, close it and reopen it to confirm that the plugin's settings are restored.

Alien Studio also scans in the background when it starts, unless you turn this off.

## Plugin safety

Alien Studio protects your session from plugins that misbehave:

| When | What Alien Studio does |
| --- | --- |
| Scanning | Loads each plugin in a separate process with a time limit and records any crash in the scan log |
| First use | Runs a short compatibility check in a separate process. A plugin that fails is shown as **NOT LOADED**, and its saved settings are kept. |
| Playing | If a plugin crashes or produces invalid audio, it is switched off for the rest of the session. An effect passes its input through and an instrument goes silent. The slot shows **FAILED - switched off**. |
| Opening the editor | If the editor crashes, the slot shows **editor crashed**. The plugin keeps playing if it can. |
| Next session | A plugin that crashed is blocked until its file changes, for example after an update. |

To allow a blocked plugin to load again, choose **Scan VST3 › Blocked plugins**, then choose to allow the plugin. Check the scan log and the plugin host log for details about any problem.

## Plugin presets

Click **Presets...** beside the slot selector in the **Plugins** workspace to see the presets of the selected plugin. The list includes the plugin's own programs, `.vstpreset` files in your Documents and shared VST3 preset folders, and the factory presets inside the plugin bundle. Double-click a preset, or select it and click **Load preset**.

## Managing plugin instances

- **Rename...** gives a plugin instance your own label, for example *Lead Vocal EQ*. The label is saved with the project and shown in the rack and in error messages.
- **Open plugin editors in one tabbed window** (in **Appearance**) shows plugin editors as tabs. The editor in front sets the window size. Plugins that run in the sandbox keep their own windows.
- **Use as MIDI effect** (in the **Devices** panel) places one third-party MIDI effect plugin before a track's instrument, for example an arpeggiator.
- **Save instrument rack as preset...** and **Save FX and macros as preset...** store a complete rack for reuse in other projects.

## Freezing and performance

Plugins can use a lot of processing power. To reduce the load:

- **Freeze track** renders a track to audio and temporarily switches off its plugins. Unfreeze the track to edit it again.
- Increase the buffer size in **Audio settings**.
- Watch the CPU and latency readouts on the Mixer strips (see Section 12.8).

When Alien Studio reloads plugins after a change, it reloads only the racks that changed. Audio pauses briefly while a rack loads.

## Opening a project with plugins off

If a project does not open because of a plugin, choose **File › Open project with plugins off...**. Alien Studio keeps the saved state of every third-party plugin but does not load the plugins. Stock effects still load. When you are ready, choose **File › Load switched-off plugins**.

> **Note:** If you export while plugins are switched off, the export does not include those plugins.

## The MDA plugin suite

Alien Studio can be used with an optional build of the open-source MDA plugins, ported to JUCE and VST3. The suite contains:

- **Instruments:** DX10, EPiano, JX10 and Piano.
- **Effects:** Ambience, Bandisto, BeatBox, Degrade, Delay, Detune, Dither, Dynamics, Envelope, Image, Limiter, Loudness, Overdrive, RezFilter, RingMod, Shepard, Splitter, Stereo, SubSynth and TestTone.

To build the suite on Windows, open a Visual Studio x64 developer shell in the Alien Studio repository and run:

    cmake -S tools/mda-plugins -B build/mda-plugins
    cmake --build build/mda-plugins --config Release --target AlienMdaPlugins

Then scan the folder `build/mda-plugins/VST3/Release` (see Section 13.2). The MDA plugins use a generic parameter editor. Each bundle contains the MDA and JUCE licence notices.

> **Caution:** TestTone is a signal generator. Turn down your monitors before you insert it.

## Testing plugins from the command line

The optional **AlienPluginCheck** tool tests whether plugins load, process audio, save and restore their state, and unload cleanly:

    AlienPluginCheck check "C:\path\to\plugins" --quick --no-editor

Read the report and the scan log. If a third-party effect fails, bypass it and replace it with a stock effect while you investigate.
