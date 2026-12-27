# Export to Ableton Live (.als) and FL Studio (.flp): design

Approved by the owner on 2026-12-26.

## Intent

Alien Studio reads Ableton Live sets and FL Studio projects but can only write DAWproject, which
neither program is known to open. This adds writing both formats, so a project can leave the app
for the two programs people most often come from.

## Goals

- **File > Export project for another DAW...** replaces **File > Export to DAWproject...**. The save
  dialog offers three types: `.dawproject`, `.als`, `.flp`. English and Spanish.
- A message lists what was left out, as the DAWproject export does today.
- The real program opens each exported file. Live 12 Suite and FL Studio 2026 are installed on the
  development PC and are used for that check.

### Ableton `.als`

Tracks, groups, returns, MIDI and audio clips on the Arrangement and in Session, warping, tempo,
markers, volume, pan and send automation, and VST3 plugins with their settings. Written in Live 11's
format so Live 11 and 12 open it.

### FL Studio `.flp`

Channels, patterns with notes, the playlist, audio clips, mixer inserts with names, levels and
routing, tempo and markers. Plugins load by name with default settings. Automation is left out in
this first version.

## Non-goals

- Built-in instruments and effects do not cross. Their tracks arrive with notes and no sound source.
- No change to the project file format.
- No FL Studio plugin settings or automation in the first version.

## Anti-goals

- A file the target program refuses to open, or opens with silently wrong timing.
- Any code or template copied from Ableton, Image-Line or another parser. Both writers are written
  from the formats' published descriptions and from files this PC's own copies save.

## Approaches

1. **Write each format directly from the session snapshot, beside the DAWproject writer** (chosen).
   Same shape as `DawProjectExport.h`: one header per format, a worker-thread `write` function, notes
   for what was dropped. Tests export, re-import through the existing importer and compare.
2. **Go through the importers' neutral model (`foreign::Project`) in reverse.** One conversion from
   session to neutral, then two small writers. Rejected: the neutral model was shaped for reading and
   drops what the session knows (launcher scenes, plugin identities), so it would need widening first.
3. **Embed a template set saved by each program and fill it in.** Least risk of a refused file, but
   it ships another vendor's file in an open-source repository. Rejected.

## Delivery

Two pull requests, one after the other because they share `ForeignExport.h`, `MainComponent.h`,
`AppCommands.h` and `UiLocale.h`:

1. `EXPORT-ALS`: the menu change and the Ableton writer.
2. `EXPORT-FLP`: the FL Studio writer.

## Left to the builder

- Which Live elements are required for Live to accept a set: found by saving small sets in Live 12
  and reading them.
- The FL event ids for writing, taken from the importer and checked against files FL Studio saves.
