# Instruments and plugins

Alien Studio includes built-in synths and samplers, and hosts third-party VST3 and CLAP instruments and effects. Every third-party plugin is checked in a separate process before it loads, so a faulty plugin cannot easily stop the application.

## Built-in instruments

Open the **Devices** panel (`Shift+Tab`) to browse the factory sounds of the built-in synth.

1. Search or browse the sound list.
2. Click **Audition C4** to hear the selected sound.
3. Click **Use preset** to assign it, or **Edit synth** to change its settings.

### Editing and saving a synth sound

**Edit synth** opens the controls of the selected sound. Every control auditions as you change it, and **Save** keeps the sound in your preset library.

Sine, saw and square sounds have a second look for this window, called **Mothership**. Operator FM sounds have one called **Crop Circle**, with a **Sound / Voice** switch between the operators and the controls every sound has. To use these looks, turn on the Field Station look in the **Appearance** settings (see Section 4.9).

Struck sounds have one called **Debris Field**, with the same option: four pieces of wreckage choose the material, and a screen shows the tones it rings at.

Wavetable sounds have one too, called **Tractor Beam**, which the same setting turns on.

- Every sound has a second layer: **Layer wave** (Off, Sine, Saw or Square), **Layer pitch**, **Layer detune**, **Layer mix** and **Layer pressure**.
- An additive sound has a drawbar slider for each of its first eight harmonics.
- An operator FM sound combines four or six sine waves, called operators. See the next section.
- A struck sound has a **Material** drop-down (Wooden bar, Metal bar, Glass or Membrane) besides **Strike hardness** and **Ring time (s)**.
- A wavetable sound can play a table of your own. **Import WAV...** reads a single cycle, or a file of two or more whole 2048-sample cycles (up to eight frames). A frame slider with **Add frame** and **Remove**, and a harmonic-bar area, let you draw each frame. **Built-in** goes back to the standard table. Imported cycles keep their harmonic levels but not their phase.

### Operator FM sounds

In frequency modulation (FM) synthesis, one operator changes the tone of another. The five factory sounds with names that start with **FM4** or **FM6** use this method, for example **FM6 Tine Piano** and **FM4 Brass**. To make your own sound, select one of them and click **Edit synth**.

- **Routing** sets which operators modulate others and which ones you hear. In **4 op: 2>1, 4>3**, operator 2 modulates operator 1, and operator 4 modulates operator 3. There are eight routings for four operators and eight for six.
- **Feedback** sends the highest operator back into itself, which makes it brighter and then noisy.
- **Operator** selects the operator to edit. Each one has a ratio to the played note, a detune in cents, a level, and its own attack, decay, sustain and release.

> **Tip:** Whole-number ratios sound harmonic, like strings or brass. Other ratios, such as 1.41 or 3.5, sound like bells and metal.

### Filter, modulation and effects

**Edit synth** also contains these sound-shaping sections:

- **Filter resonance** emphasises the frequencies at the cutoff. **Filter env (octaves)** sets how far the filter envelope moves the cutoff, and **Filter attack**, **Filter decay**, **Filter sustain** and **Filter release** set its shape.
- **LFO 1** and **LFO 2** each have a shape (Sine, Triangle, Saw or Square) and a rate.
- Four modulation slots, **Mod 1** to **Mod 4**, each connect a source to a target with an amount. The sources are the two LFOs, the filter envelope, velocity and the mod wheel. The targets are pitch, cutoff, level, wavetable or FM tone, resonance and pulse width.
- **Drive**, **Bit crush**, **Chorus** and **Chorus rate** process the finished sound.

You can automate the filter and effect settings of a Session track's synth in the Song (see Section 9.6). To control a setting from hardware, use the **MIDI map** in Session: choose the track and then **Synth**.

In the preset browser, **Favourite** stars the selected sound (the button then reads **Unstar**), and **Favourites** shows only starred sounds. Starred sounds are listed first and are found by searching *fav*. **Use on track** plays a saved sound of yours on the selected Session track, and **Use on rack** plays it on the selected Channel Rack channel. Choosing a factory sound, sample or plugin in its place clears the saved sound.

To rename, tag or delete a saved sound, select it and click **Manage...**. Tags are your own search words, separated by spaces. Deleting a saved sound can't be undone.

Assign instruments to Session tracks in the **Mixer**. Each Channel Rack channel can have its own synth, sample or plugin.

> **Tip:** If a third-party instrument does not make a sound, first confirm that a built-in sound plays on the same track. This tells you whether the problem is in the plugin or in the routing.

## Stock instruments

Choose these in a track's instrument slot; they are not available in Channel Rack channels yet. Each has four factory presets and follows velocity, sustain, pitch bend (MPE included), the mod wheel and pressure.

### Alien Whistler

A one-voice eerie lead. Notes that overlap slide into each other (**Glide**); a note played on its own can start above its pitch and drop into it (**Fall**). **Static** adds a whistle of noise that follows the note, **Colour** folds the tone to brighten it, and **Space** adds a short echo. With the Field Station look on (see Section 4.9), it opens as **Listening Post**, which draws how a phrase will bend with the settings as they stand and shows the pitch that is sounding.

## Installing and scanning plugins

Alien Studio hosts 64-bit (x64) VST3 and CLAP plugins. On Windows, a VST3 plugin can be a single `.vst3` file or a folder ending in `.vst3`. Always keep the complete bundle. A CLAP plugin is a file ending in `.clap`. VST2 plugins are not supported.

1. Install the plugin with its own installer.
2. Choose **More › Plugins**.
3. Click **Scan plugins...**. Scan the standard plugin folders, a folder and its subfolders, or a single plugin file.
4. Wait for the scan and the safety check to finish.
5. Add an instrument to an instrument slot, or an effect to an effect rack.
6. Open the plugin's editor and play a few notes or some audio.
7. Save the project, close it and reopen it to confirm that the plugin's settings are restored.

Alien Studio also scans in the background when it starts, unless you turn this off.

### The plugin library

Click **Library** in the **Plugins** workspace for one searchable list of every plugin file Alien Studio knows about, whether it loaded (OK), was blocked, crashed, timed out, is incompatible or is missing. Each row shows its folder and the scanner's explanation. Use the search box and the state, kind and sort filters to narrow the list, and the row's **Rescan**, **Allow**, **Show in folder** and **Remove from list** buttons. **Add folder...** remembers a folder, including its subfolders, to search at startup and with **Scan all**. A remembered folder that is unreachable (for example an unplugged drive) keeps its plugins in the list. The library also reports plugins that the open project uses but cannot find.

## Plugin safety

Alien Studio protects your session from plugins that misbehave:

| When | What Alien Studio does |
| --- | --- |
| Scanning | Loads each plugin in a separate process with a time limit and records any crash in the scan log |
| First use | Runs a short compatibility check in a separate process. A plugin that fails is shown as **NOT LOADED**, and its saved settings are kept. |
| Playing | If a plugin crashes or produces invalid audio, it is switched off for the rest of the session. An effect passes its input through and an instrument goes silent. The slot shows **FAILED - switched off**. |
| Opening the editor | If the editor crashes, the slot shows **editor crashed**. The plugin keeps playing if it can. |
| Next session | A plugin that crashed is blocked until its file changes, for example after an update. |

To allow a blocked plugin to load again, choose **Scan plugins... › Blocked plugins (crashed while playing)**, then choose to allow the plugin. Check the scan log and the plugin host log for details about any problem.

## Running plugins in a separate process (experimental)

The **Scan plugins...** menu has two switches: **Run effect plugins in a separate process (experimental)** and **Run instrument plugins in a separate process (experimental, stereo output only)**. Both are off by default. A plugin that runs this way is hosted by a worker process. If the worker crashes or stalls, Alien Studio restarts it with the plugin's recent settings (kept every five seconds and when you save), while the slot is silent. After three restarts in a minute the slot is switched off. Instruments run this way keep sample-accurate notes, and held notes are released when a worker is replaced. They have no extra outputs or MIDI output.

## Plugin presets

Click **Presets...** beside the slot selector in the **Plugins** workspace to see the presets of the selected plugin. The list includes the plugin's own programs, `.vstpreset` files in your Documents and shared VST3 preset folders, and the factory presets inside the plugin bundle. Double-click a preset, or select it and click **Load preset**.

## Presets for Alien Studio's effects and instruments

Select a stock effect or instrument and click **Presets...**. The list shows its factory presets, then **Your presets**. Click a name to load it. A tick marks the preset that the controls match now, and **Edit › Undo** takes a load back.

To save your own:

1. Set the effect's controls as you want them.
2. Click **Presets...**, type a name and click **Save**. A preset with the same name is replaced.

Click **×** beside one of your presets to move it to the Recycle Bin.

A preset of your own holds the settings that can be automated. It doesn't hold a loaded impulse response, a learned noise profile or a recorded loop: loading a preset leaves those as they are. It loads exactly as you saved it, including **Mix** on a return track. Your presets are saved in `%APPDATA%\Alien Studio\Effect Presets`, so updating or reinstalling Alien Studio leaves them alone. A project keeps the effect's settings, not the preset, so it opens the same on a computer that doesn't have it.

## Managing plugin instances

- **Rename...** gives a plugin instance your own label, for example *Lead Vocal EQ*. The label is saved with the project and shown in the rack and in error messages.
- **Open plugin editors in one tabbed window** (in **Options > Theme, shortcuts and scaling**) shows plugin editors as tabs. The editor in front sets the window size. Plugins that run in the sandbox keep their own windows.
- **Use as MIDI effect** (in the **Devices** panel) places one third-party MIDI effect plugin before a track's instrument, for example an arpeggiator.
- **Save instrument rack as preset...** and **Save FX and macros as preset...** store a complete rack for reuse in other projects.

### Building your own effect in Plug Studio

**Plug Studio** combines stock effects into one device with its own name, colour and macros.

1. In the **Plugins** workspace, open the rack preset menu and choose **Plug Studio...**.
2. Add tools from the **Stock tools** list to the canvas. The signal passes through them in order. You can also drag a tool onto the canvas to choose where it goes. To change the order, drag a tool by its name or use the arrow buttons. To remove a tool, click its name and press **Delete**.
3. Click **Edit** on a tool to change its settings, and set its dry/wet mix.
4. Name a macro and click **Map...** to choose the settings that it controls. A device has up to eight macros.
5. Click **Audition** and play the project to hear the device on the track that the **Plugins** workspace shows. You hear each change as you make it, and the project doesn't change. Click **Stop** to end the audition.
6. Enter a **Device name** and click **Save**, or click **Insert** to add the device to the selected rack.

**Insert** puts the whole device in one slot, under its own name. You can bypass, move, copy and undo it like any other effect, and its window shows the macros as knobs, which you can also automate. **Insert blocks** adds each tool as an effect of its own instead, so that you can edit each one in the rack. An older version of Alien Studio cannot open a project saved by this one.

Devices are saved in `Documents/Alien Studio/User Devices`. To rename or delete one, click **Manage...** and choose the device. A deleted device goes to the Recycle Bin. Racks that already use the device keep their copy of it. To turn an existing rack into a device, choose **Save rack as user device...**.

#### Wiring your own device

The tools of a device normally run one after another. In Plug Studio, click **Wiring** to see them as boxes between **In** and **Out**, and to choose what feeds what. Click **Blocks** to return to the list. For example, you can run a reverb beside the dry signal, or send the input to two tools and add their results.

1. Add tools from the **Stock tools** list by double-clicking them. While the device is still a chain, a new tool joins the chain. In a wired device, it starts with nothing wired to it.
2. Drag from one box to another to wire them. Or click a box and tick its sources under **Inputs** (for **In**, tick what it feeds). Several wires into one box are added together.
3. To set a wire's level, click the wire and move the **Wire level** slider, or choose **Level** in the menu of the box that it leads to. Double-click the slider for 0 dB.
4. To remove a wire, click it and press **Delete**.
5. Click a box for **Edit settings...**, **Off** and **Remove**.

A wire cannot lead back to where its signal came from, so loops are not possible. At least one wire must reach **Out**. **Back to chain** removes the wiring, and **Undo** brings it back. Audition, macros, **Save** and **Insert** work as they do for a chain. Where two paths meet and one of them is delayed by its tools, Alien Studio delays the other to match.

A wired device holds up to 16 tools and 64 wires. **Insert blocks** is not available for it, because a rack runs its effects in a line. A device is an audio effect: it cannot hold MIDI tools, instruments, third-party plugins or another device.

### ARA plugins

ARA is an extension of the VST3 format. An ARA plugin, such as a pitch editor, reads the audio clips of a track directly, so you do not have to record them into the plugin first. Plugins that support ARA show **[ARA]** in the plugin list.

1. Load the ARA plugin into the first effect slot of a Session track. In any other slot, it works as a normal effect.
2. Place audio clips on that track in the Song.
3. Right-click a clip and choose **Edit in ARA plug-in**. The plugin window opens with that clip selected.
4. Edit the audio in the plugin and play the song.

The clip gain, fades, and volume and pan envelopes apply to what the plugin plays. Where two of these clips crossfade, the new clip fades in but the end of the old clip is not played.

The edits are saved with the project and are used in exports and when you freeze the track. ARA plugins always run in a separate process. If you delete all clips of a file and then undo it in the same session, the plugin's edits return.

To turn the notes that the plugin has detected into MIDI, right-click the clip in the Song and choose **Notes from the plug-in to a new MIDI track**. Alien Studio waits for the plugin to finish its analysis, and then places the notes on a new track at the position of the audio clip. Audio longer than 16 bars of 4/4 becomes several MIDI clips. The new track has no instrument, so add one to hear the notes. One undo removes the track and its clips.

## Freezing and performance

Plugins can use a lot of processing power. To reduce the load:

- **Freeze track** renders a track to audio and temporarily switches off its plugins. The audio has the sample rate last used in **Export song** (48 kHz if you have not chosen one). Unfreeze the track to edit it again.
- Increase the buffer size in **Audio settings**.
- Watch the CPU and latency readouts on the Mixer strips (see Section 12.9).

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

Then scan the folder `build/mda-plugins/VST3/Release` (see Section 13.3). The MDA plugins use a generic parameter editor. Each bundle contains the MDA and JUCE licence notices.

> **Caution:** TestTone is a signal generator. Turn down your monitors before you insert it.

## Testing plugins from the command line

The optional **AlienPluginCheck** tool tests whether plugins load, process audio, save and restore their state, and unload cleanly:

    AlienPluginCheck check "C:\path\to\plugins" --quick --no-editor

Read the report and the scan log. If a third-party effect fails, bypass it and replace it with a stock effect while you investigate.
