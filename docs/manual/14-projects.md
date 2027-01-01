# Projects, files and media

This chapter explains how Alien Studio stores your work, how to move projects between computers, and how to find, preview and import sounds.

## Saving and opening projects

| Command | Shortcut | Function |
| --- | --- | --- |
| **File › New** | `Ctrl+N` | Starts a new, empty project |
| **File › Open project...** | `Ctrl+O` | Opens a saved project (`.alienstudio`) |
| **File › Open recent** | | Opens one of the projects you used recently |
| **File › Save** | `Ctrl+S` | Saves the project |
| **File › Save as...** | `Ctrl+Shift+S` | Saves the project under a new name or location |
| **File › Save portable copy...** | | Saves the project together with copies of all of its media files |
| **File › Save as template...** | | Saves the project as a starting point for new projects |

The window title shows an unsaved marker when the project has changes that are not saved.

### Starting from a template

**File › New from template** starts a new project with a short band arrangement that you can play along to. Choose a style:

| Template | Tempo | Empty track for you |
| --- | --- | --- |
| **EDM** | 128 BPM | Vocals |
| **Pop** | 104 BPM | Vocals |
| **Rock** | 115 BPM | Guitar |
| **Punk** | 170 BPM | Guitar |

Each project has eight looped bars with drums, bass and chords written by the session players (see Section 9.12). A guide track plays a simple melody to show where your part could go. Mute or delete it when you record your own. The drum sounds come from the Starter Pack. If it is missing, a message says that the drum pads are empty.

### Plugins that have another version

A saved project records the version of each third-party plugin that is running in it. When you open the project and a plugin has another version on your computer, the status line says how many plugins differ. Hold the pointer over the message to see each plugin with both versions, or open **Library** in the **Plugins** workspace. Nothing else changes: the plugins load as usual.

If a plugin on your computer is older than the one the project was saved with, some of its settings may not come back. Install the newer version before you save the project. Saving records the versions that you have now.

A project that was saved before Alien Studio recorded versions can show this message once for plugins that you updated in the meantime. Save the project to clear it.

### Portable projects

A normal project refers to audio files in their original locations. Before you move a project to another computer, or share it, choose **Save portable copy...**. Alien Studio collects every media file in a folder next to the project. Always move the project file and its media folder together.

### Shared snapshots

**Publish shared snapshot...** publishes a copy of the project to a shared folder, for example a cloud-synchronised folder. A collaborator opens it with **Open shared snapshot...**. The snapshot opens as an untitled project, so the published copy is never changed by mistake.

## Autosave, recovery and version history

- Alien Studio **autosaves** the project every minute. If Alien Studio does not close normally, it offers to restore the autosave the next time it starts.
- When **File › Keep version history** is on, Alien Studio keeps earlier saved versions of the project on this computer. Open one from **File › Open previous version**.
- **Recover takes** in Audio lab restores recordings that were interrupted (see Section 10.5).

### Comparing two versions

To see what differs between the open project and a saved one:

1. Choose **Tools › Script Console...**.
2. Click **Compare...** and select the other project file.

The list shows what exists only in the file (-), what exists only in the open project (+) and what has changed (~). The comparison does not change either project.

To combine the open project with a copy somebody else changed:

1. Choose **Tools › Script Console...** and click **Merge...**.
2. Click **Version you both started from...** and select the project as it was before either of you changed it.
3. Click **The other copy...** and select the file you got back.
4. Where both of you changed the same thing, choose **Mine** or **Theirs**.
5. Click **Save merged project...** and choose a new file name.

Audio that only the other copy has is copied into a folder beside the merged project, so keep the other copy's media folder next to it until you have saved. The merge does not change any of the three projects.

If the merged project names audio or video files that cannot be found, the window lists them under **Files that cannot be found**. You can still save: put the files back at those places, or choose them again after you open the merged project.

> **Caution:** Autosave and version history are stored on the same computer. They do not replace a backup. Choose a backup folder on another drive, or in a folder that a cloud service syncs. See **Backing up your work** at the end of this chapter.

> **Note:** A newer version of Alien Studio can save projects that an older version cannot open. Keep a copy of the project before you open it in a newer version.

## Browsing and previewing sounds

Open the **Devices** panel (`Shift+Tab`) and select the sample browser.

- **Local** browses the folders on your computer. **Pin** a folder to keep it at the top of the list.
- **Starter Pack** contains the built-in sounds.
- **Discover** is an offline catalogue of sounds.

Search the list, or filter it by tempo, key, **Favorites** or a collection. Click a sound to preview it. **Preview 5s** plays the first five seconds. **Detect BPM** and **Detect key** estimate the tempo and key of a sample, and **Match tempo** previews the sample at the project tempo. Detection is an estimate, so always check the result by ear.

## Changing a project with a script

The **Script Console** makes many small changes in one step. It can, for example, rename and colour every track or fill in a drum pattern.

1. Choose **Tools › Script Console...**.
2. Click **Examples** and choose one, or click **Open script...** to open a file.
3. Click **Preview**. The lower box lists every change, or says what is wrong and in which line.
4. Click **Apply**. To take all of it back, choose **Edit › Undo Run script**.

A script is either a list of commands in JSON or a JavaScript program. A program can use loops and read the open project. It cannot reach your files or the internet, and it is stopped after one second. Click **Commands** to see what a script can change.

A script can load a factory preset on a stock effect or instrument:

```json
{ "version": 1, "commands": [ { "command": "LoadFactoryPreset",
  "args": { "stage": "track", "rack": 0, "slot": 0, "preset": "drum-punch" } } ] }
```

**stage** is `track`, `bus`, `return` or `master`. **rack** and **slot** count from 0; slot -1 is a track's instrument. If the preset name is wrong, **Preview** lists the names that the effect has.

> **Note:** If the message says that a script did not stop, save your project and restart Alien Studio. Your project was not changed.

## Importing media

- Drag a sound from the browser to an empty Session cell, to a position in the Song, or to a Drum Sampler pad.
- Use **Import audio** in Session, or the file browser in the Drum Sampler.

Alien Studio imports WAV, FLAC, AIFF and OGG files, and MP3, M4A and AAC files where Windows provides a decoder. It also imports REX loops, Standard MIDI Files and MusicXML clips.

## Importing tracks from another project

**File › Import tracks from project...** copies selected tracks from another saved project into the current one, as a single undoable operation. The import includes:

- Track names, colours and mixer strips.
- Session and Song clips, Drum Sampler pads, instrument racks and effect racks.
- Group buses, when free slots are available.

The import does not include Channel Rack patterns, returns, VCAs, automation, track folders or sidechain inputs. Send levels are reset. Unfreeze frozen tracks in the source project before you import them.

## Exchanging projects with other DAWs

Alien Studio can open projects from other music software and export its own projects as an Ableton Live set, an FL Studio project or in the DAWproject format.

### Importing a project

1. Choose **File › Import project from another DAW...**. If the current project has unsaved changes, you are asked about them first.
2. Select an Ableton Live set (`.als`), an FL Studio project (`.flp`) or a DAWproject file (`.dawproject`).
3. Read the report. It lists everything that changed or could not be imported.
4. Listen to the project, compare it with the original and save it under a new name.

| Format | What is imported |
| --- | --- |
| Ableton Live | Tracks, groups and returns, Session and Arrangement clips, warping, automation and the settings of VST3 plugins |
| FL Studio | Channels, patterns, the first playlist arrangement, mixer inserts and sends, volume and pan automation, markers and tempo. Plugins load with their default settings. |
| DAWproject | Tracks, clips, notes, audio, plugins, and automation of volume, pan and sends |

The built-in instruments and effects of the other program are not imported. Third-party plugins are loaded only if they are installed and scanned on your computer. Audio files stored with the project are copied to a new folder beside it.

> **Note:** An import is a starting point, not an exact copy. Keep the original project.

### Exporting a project

1. Choose **File › Export project for another DAW...**.
2. Pick the format in the file type list, or type the extension after the name: `.dawproject`, `.als` or `.flp`. A name without one of them is saved as a DAWproject file.
3. Read the message. It lists what was left out.

| Format | What is exported |
| --- | --- |
| DAWproject | Tracks, clips, notes, audio, plugins, and automation of volume, pan and sends |
| Ableton Live | Tracks, groups and returns, Session and Arrangement clips, warping, tempo and time signature changes, markers, volume, pan and send automation, and VST3 plugins with their settings. Live 11 and later open the set. |
| FL Studio | A channel and a mixer insert for each track, a pattern for each clip with notes, the playlist, audio clips, mixer names, levels, routing and sends, tempo and markers |

Built-in instruments and effects are not exported: those tracks arrive with their notes and need an instrument in the other program. Channel Rack clips on the Song are not exported either.

An Ableton Live set refers to your audio files where they are; it does not copy them. Keep them in place, or use Live's **Collect All and Save** after you open the set. Live has no track that holds both notes and audio, so such a track becomes a MIDI track without its audio clips. Controller data in clips, mute automation and CLAP plugins are left out, and curved automation becomes straight lines.

An FL Studio project also refers to your audio files where they are. Plugins and automation are not exported to FL Studio: each channel arrives with its notes and needs an instrument there. A looped clip becomes one playlist clip for each pass, because a pattern does not repeat inside a playlist clip. Warped, looped or transposed audio plays at its own speed and pitch, and tempo and time signature changes along the song are left out.

## File names and previews

### Choosing how files are named

**File › File naming...** sets the names that Alien Studio gives to the files it creates: takes, loops, rendered clips, song exports and stems, and the folders for stems and takes. Combine your own text with these wildcards:

| Wildcard | Is replaced by |
| --- | --- |
| `{project}` | The project name |
| `{date}` and `{time}` | The date and time when the file is created |
| `{bpm}` | The tempo |
| `{track}` | The track name (takes and loops) |
| `{kind}` | The type of loop recording |
| `{source}` | The name of the clip that was rendered |
| `{number}` and `{name}` | The number and name of a stem |

For example, `{project} {date} {bpm} BPM` names an export after the project, the date and the tempo. Click **Use defaults** to restore the original names. The names are saved with the project and with templates.

### Previewing a project before you open it

The **Open project...** dialog can play the first 20 seconds of a project without opening it. Select the project and click **Play preview**. A project has a preview after you export the whole song, or after you choose **File › Save preview for the Open dialog**. Saving the project does not update the preview. It is stored beside the project as a `.preview.ogg` file.

## Backing up your work

### Backing up each save automatically

Alien Studio can copy each project that you save to a second place, for example a USB drive, a network share or a folder that OneDrive, Dropbox or Google Drive syncs. This is off until you choose a folder.

1. Choose **File › Backup folder › Choose backup folder...**.
2. Select a folder that is not on the same drive as your projects.

From then on, each save is also backed up. The copy is made in the background, so you can continue to work. The status line shows **Saved and backed up** when it is complete.

- Each project has its own folder with the newest 20 saves. Each file name contains the date and time.
- Sounds are stored once in the **media** folder beside them. Do not move or rename that folder.
- **Back up now** makes a backup without waiting for the next save. If the project has changes, it is saved first.
- **Open backup folder** shows the backups. **Stop backing up** turns the function off and keeps the backups that exist.
- **Save portable copy...** and templates are not backed up.

If the drive is not connected, the project is still saved and the status line says that it could not be backed up. The backup is made at the next save, or when you next start Alien Studio.

To go back to a backup, on this computer or another one, choose **File › Open project...** and select a file in the backup folder. Then choose **Save portable copy...** and select its normal place. This also brings the sounds back, so that the project does not depend on the backup folder.

> **Note:** A backup contains the project and its audio, not the plugins.

### Keeping a project for the long term

To keep a finished project safe:

1. Save a portable copy, so that all media is collected in one place.
2. Export a stereo mix, and stems if you might remix the song later.
3. Copy the folder to a second drive or a backup service.
4. Keep the installers of the third-party plugins that the project uses, where their licences allow.
