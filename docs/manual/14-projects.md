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

### Portable projects

A normal project refers to audio files in their original locations. Before you move a project to another computer, or share it, choose **Save portable copy...**. Alien Studio collects every media file in a folder next to the project. Always move the project file and its media folder together.

### Shared snapshots

**Publish shared snapshot...** publishes a copy of the project to a shared folder, for example a cloud-synchronised folder. A collaborator opens it with **Open shared snapshot...**. The snapshot opens as an untitled project, so the published copy is never changed by mistake.

## Autosave, recovery and version history

- Alien Studio **autosaves** the project every minute. If Alien Studio does not close normally, it offers to restore the autosave the next time it starts.
- When **File › Keep version history** is on, Alien Studio keeps earlier saved versions of the project on this computer. Open one from **File › Open previous version**.
- **Recover takes** in Audio lab restores recordings that were interrupted (see Section 10.5).

> **Caution:** Autosave and version history are stored on the same computer. They do not replace a backup. Copy important projects and their media to another drive or a cloud service regularly.

> **Note:** A newer version of Alien Studio can save projects that an older version cannot open. Keep a copy of the project before you open it in a newer version.

## Browsing and previewing sounds

Open the **Devices** panel (`Shift+Tab`) and select the sample browser.

- **Local** browses the folders on your computer. **Pin** a folder to keep it at the top of the list.
- **Starter Pack** contains the built-in sounds.
- **Discover** is an offline catalogue of sounds.

Search the list, or filter it by tempo, key, **Favorites** or a collection. Click a sound to preview it. **Preview 5s** plays the first five seconds. **Detect BPM** and **Detect key** estimate the tempo and key of a sample, and **Match tempo** previews the sample at the project tempo. Detection is an estimate, so always check the result by ear.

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

## Backing up your work

To keep a project safe for the long term:

1. Save a portable copy, so that all media is collected in one place.
2. Export a stereo mix, and stems if you might remix the song later.
3. Copy the folder to a second drive or a backup service.
4. Keep the installers of the third-party plugins that the project uses, where their licences allow.
