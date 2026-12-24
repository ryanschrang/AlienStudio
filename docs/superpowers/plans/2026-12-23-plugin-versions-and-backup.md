# Plan: REQ-31 plugin versions, CLOUD-01 backup folder

Two independent items, one branch and pull request each, no project format change in either.
PARITY-39 and REQ-27 are also unfinished but another session holds them.

## Limits for both

- Nothing here runs on the audio thread. File work runs on the controller's worker pool.
- The live document never changes because of a save: a changed plugin description makes a rack reload.
- A failure to record a version or to back up never fails the save.
- Compiles run one at a time at low load; the test programs for one item run side by side.

## 1. REQ-31: record plugin versions, warn on a mismatch

A saved plugin already carries JUCE's `version` attribute, but only from the day it was inserted, and nothing reads it.

- `src/PluginVersions.h` (new, no UI):
  - `recordedVersion(xml)`; `withVersion(xml, version)` returns the same text when there is nothing to change.
    Stock devices have no recorded version.
  - `compare(saved, installed)`: newer, older or different, number by number ("1.10" is newer than "1.9", "1.2" equals "1.2.0").
  - `listedVersion(KnownPluginList, description)`: empty when the plugin's file changed since it was scanned.
  - `record(project, lookup)`: stamps the versions of plugins that are **running**. A plugin that is missing, switched off
    or failed keeps the version it had, because its settings still come from that version.
  - `changes(project, lookup)`: one row per plugin and version pair. An unknown version on either side is no row.
- `src/PluginHost.h`: `installedVersion(instance, xml, known)`: the running plugin's own version, else the scanned one.
- `src/ProjectController`: `installedPluginVersion` hook. Save, save as, portable copy, template, autosave and shared
  snapshot stamp the copy they write. Opening a project adds the count to the status and the list to its tooltip;
  `pluginVersionChanges()` keeps the list until the next save, open or new project.
- `src/PluginLibraryView.h`: the same list in the project note.
- Tests: `PluginLibraryTests` (pure parts, note), `PluginFaultTests` (running plugin, contained crash, unloaded),
  `ProjectControllerTests` (save stamps the file only, reopen is quiet, an update warns, a missing plugin keeps its version).

Not included: installing or running old versions (the roadmap row rules it out).

## 2. CLOUD-01: backup off this PC

A backup folder the person chooses: a synced folder (OneDrive, Dropbox, Google Drive), a network share or a USB drive.
No account, no network code. Off by default.

- `src/ProjectBackup.h` (new, no UI, worker thread):
  - Each project gets its own folder. A second project of the same name from another place gets "Name (2)", told apart by a
    small record in the folder, never by overwriting.
  - A backup is a dated project file beside a `media` folder. Media is stored once per content, so a save copies only new
    audio. The file opens like any project, on another PC too.
  - The newest 20 are kept. Media goes only when no kept project file names it; if any kept file cannot be read, none goes.
  - Missing audio is counted and reported, and the rest is still backed up.
  - Files are written under a temporary name and moved into place, so a pulled drive leaves no half file under a real name.
- `src/ProjectController`: the setting is stored beside the version history setting. A successful save starts a backup after it,
  without holding the project busy; one at a time, and of several waiting only the newest runs.
- `src/ApplicationToolbar.h`, `src/MainComponent.h`: File > Backup folder: choose, back up now, open folder, turn off.
- Tests: `ProjectControllerTests` (layout, shared media, same name, pruning, unreadable file, missing audio, folder gone,
  backup opens after the original is deleted, off by default), `ApplicationToolbarTests` (menu).

## Most likely to bite a person

1. A plugin updated while the project was closed: one clear line, no dialog in the way.
2. A project saved before this change: its recorded version is the one from insertion, so it can warn once. Documented.
3. The backup drive is not plugged in: the save stands, the status says so, the next save tries again.
4. Closing the app during a backup: the last complete backup is untouched.
5. A project saved inside the backup folder: it is not backed up into itself.

## Order and checks

REQ-31 first: failing tests, code, Debug run of every suite that includes a changed header, app build, pull request,
green Debug CI, merge. Then CLOUD-01 from the new `main`. Use in the running app and real plugins stay owner checks.
