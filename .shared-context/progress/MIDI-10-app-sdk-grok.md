id: MIDI-10
title: Windows MIDI Services App SDK endpoint open (PARITY-41 residual)
agent: grok
branch: cursor/midi10-app-sdk-endpoint-5544
status: in-progress
pr: 
cloud-agent: bc-7a069dab-7479-5679-a636-9af960645544
files: src/Midi2UmpInput.h, tests/Midi2UmpInputTests.cpp, CMakeLists.txt, docs/changes/MIDI-10-app-sdk-endpoint.md, docs/status-updates/MIDI-10.md, docs/status-updates/PARITY-41.md, .shared-context/progress/MIDI-10-app-sdk-grok.md, .shared-context/locks/MIDI-10-app-sdk.md
format-bump: none
depends-on: Midi2UmpInput.h (#868)
blocked-by: none
next: implement SDK bridge, real WinRT open behind ALIEN_HAVE_WINDOWS_MIDI_SERVICES, stub tests
updated: 2026-12-18T02:55:36-05:00
notes: Residual after #868 probe/refuse. Open real App SDK input endpoint when available; refuse cleanly otherwise; no UMP output / MIDI-CI / SysEx librarian / high-res plugin delivery.
