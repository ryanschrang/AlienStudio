id: C10
title: MIDI 2.0 UMP parse/route first slice
agent: grok
branch: cursor/c10-midi2-ump-parse-2e3f
status: released
pr: https://github.com/ryanschrang/AlienStudio/pull/802
cloud-agent: bc-8e4b96af-c5a8-5284-b0de-0587a9e72e3f
files: src/Midi2Ump.h, tests/Midi2UmpTests.cpp, CMakeLists.txt, docs/changes/C10-midi2-ump-parse-route.md, docs/status-updates/PARITY-41.md
format-bump: none
depends-on: none
blocked-by: none
next: none — merged; device UMP I/O, SysEx7/8, high-res plugin delivery remain follow-ups
updated: 2026-12-14T14:10:56-05:00
notes: Merged as #802. First UMP parse/MIDI 1.0 route slice landed; PARITY-41 stays part until device transport and SysEx librarian land.
