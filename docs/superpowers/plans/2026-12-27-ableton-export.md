# Ableton Live (.als) Export Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** File > Export project for another DAW... writes an Ableton Live set that Live 11 and 12 open.

**Architecture:** `src/AbletonExport.h` walks a `SessionProjectData` snapshot and builds the set's XML, the inverse of `src/AbletonImport.h`, in the shape of `src/DawProjectExport.h`. `src/ForeignExport.h` picks the writer from the file's extension. The existing menu command, chooser and worker thread carry all three formats.

**Tech Stack:** C++20, JUCE 8 (`juce_core` XML and gzip), CMake.

**Spec:** `docs/superpowers/specs/2026-12-27-ableton-flstudio-export-design.md`

## Global Constraints

- Written as Live 11: `<Ableton MajorVersion="5" MinorVersion="11.0_433" SchemaChangeCount="3" Creator="Ableton Live 11.0">`, gzip.
- No project format change. No file or template from Ableton in the repository.
- Builds and tests run only through `tools/agent_build.sh`.
- English and Spanish strings go through `src/UiLocale.h` ids.

## What Live insists on (found by opening trial sets in Live 12.4.16)

Live fills in every element a set leaves out, but refuses one that disagrees with itself:

- Each MIDI and audio track needs `MainSequencer/ClipSlotList` and `FreezeSequencer/ClipSlotList` with exactly one `ClipSlot` per scene ("Slot count mismatch" otherwise). A group track needs one `Slots/GroupTrackSlot` per scene.
- Every track, group and return carries one `Sends/TrackSendHolder` per return track, and `SendsPre` one `SendPreBool` per return.
- A group's tracks follow it directly and name it in `TrackGroupId`.
- An audio clip's `SampleRef/FileRef/Path` must be absolute.
- `AutomationTarget` ids are unique and below `NextPointeeId`.

## Review Focus

- A track that holds both MIDI and audio clips: Live has no such track; the MIDI clips go, the audio is named in the notes.
- A project with no scenes filled: still one scene, so the slot counts agree.
- Names with XML characters and non-ASCII letters survive.
- A missing or unreadable audio file is left out and named, and the set still opens.
- A hold automation point: Live has no hold, so it becomes two events at one time.

---

### Task 1: The set writer

**Files:** Create `src/AbletonExport.h`, `tests/AbletonExportTests.cpp`; modify `CMakeLists.txt` (test target beside `AbletonImportTests`, and the test list near line 1399).

**Interfaces:** Produces
`std::unique_ptr<juce::XmlElement> alien::ableton::document(const SessionProjectData&, const dawproject::ExportContext&, juce::StringArray& notes)` and
`bool alien::ableton::write(const SessionProjectData&, const juce::File&, const dawproject::ExportContext&, juce::StringArray& notes, juce::String& error)`.

- [ ] Write `AbletonExportTests`: build the same source project as `DawProjectExportTests`, export, read back with `ableton::open`, rebuild, and require equal tempo, tempo and meter maps, marker and scene names, group and return names and levels, mixer strips, region start, length, offset, fades and warps, clip notes, the launcher clip, and the plugin's class id and state. Plus one case per Review Focus line.
- [ ] Run `tools/agent_build.sh test AbletonExportTests`; expect a compile failure (no header).
- [ ] Write `AbletonExport.h`.
- [ ] Run the test; expect `AbletonExportTests passed`. Run `AbletonImportTests` too.
- [ ] Commit.

### Task 2: The menu

**Files:** Modify `src/ForeignExport.h`, `src/MainComponent.h`, `src/AppCommands.h`, `src/UiLocale.h`, `docs/manual/14-projects.md`; add `docs/changes/EXPORT-ALS-ableton.md`.

- [ ] `foreign_export::wildcard` becomes `"*.dawproject;*.als"`; `write` picks by extension. Plugin presets for `.als` are the same `PluginIdentities`.
- [ ] The command's label becomes "Export project for another DAW..." in both languages; the chooser's title and default name follow, and the chosen extension is kept (default `.dawproject`).
- [ ] Manual section rewritten for both formats; change note validated with `python tools/fold_change_notes.py --check`.
- [ ] Run `LocalisationTests` and the UI literal check; commit.

### Task 3: Proof in Live

- [ ] Build the app, export a real project with audio, a group, a return, automation and a VST3 plugin, and open it in Live 12. Fix what Live refuses or shows wrongly, with a test for each fix.
- [ ] Copy the Release build to `build-test/current`, fill in the pull request and mark it ready.
