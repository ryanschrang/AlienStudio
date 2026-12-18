id: MIDI-10
title: Device UMP → MIDI 1.0 input pipe (PARITY-41 residual)
agent: grok
branch: cursor/midi10-ump-device-pipe-e406
status: released
pr: https://github.com/ryanschrang/AlienStudio/pull/868
cloud-agent: bc-b0bd70a7-b8eb-5ca8-9428-95d7ab59e406
files: src/Midi2UmpInput.h, tests/Midi2UmpInputTests.cpp, CMakeLists.txt, src/MidiInputPanel.h, docs/changes/MIDI-10-ump-device-pipe.md, docs/status-updates/PARITY-41.md, docs/status-updates/MIDI-10.md, .shared-context/progress/MIDI-10-grok.md, .shared-context/locks/MIDI-10-ump-input.md
format-bump: none
depends-on: Midi2Ump.h (#802)
blocked-by: none
next: none — merged; App SDK endpoint open, SysEx/MIDI-CI, high-res plugin delivery, UMP output remain follow-ups
updated: 2026-12-17T23:31:00-05:00
notes: Merged as #868. Device/fixture UMP→MIDI 1.0 pipe + Windows probe/refuse landed; PARITY-41 / MIDI-10 stay part until App SDK open and remaining residuals.
