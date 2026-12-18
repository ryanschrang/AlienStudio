id: MIDI-10
title: Device UMP → MIDI 1.0 input pipe (PARITY-41 residual)
agent: grok
branch: cursor/midi10-ump-device-pipe-e406
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/868
cloud-agent: bc-b0bd70a7-b8eb-5ca8-9428-95d7ab59e406
files: src/Midi2UmpInput.h, tests/Midi2UmpInputTests.cpp, CMakeLists.txt, src/MidiInputPanel.h, docs/changes/MIDI-10-ump-device-pipe.md, docs/status-updates/PARITY-41.md, docs/status-updates/MIDI-10.md, .shared-context/progress/MIDI-10-grok.md, .shared-context/locks/MIDI-10-ump-input.md
format-bump: none
depends-on: Midi2Ump.h (#802)
blocked-by: none
next: wait for CI; App SDK endpoint open is a follow-up
updated: 2026-12-17T22:12:00-05:00
notes: PR #868 open. feedPipe + Fixture/Windows probe-refuse landed; Midi2UmpInputTests green locally. Out of scope SysEx librarian, MIDI-CI, high-res plugin delivery, UMP output, App SDK open.
