id: C10
title: MIDI 2.0 UMP parse/route first slice
agent: grok
branch: cursor/c10-midi2-ump-parse-2e3f
status: in-review
pr: https://github.com/ryanschrang/AlienStudio/pull/802
cloud-agent: bc-8e4b96af-c5a8-5284-b0de-0587a9e72e3f
files: src/Midi2Ump.h, tests/Midi2UmpTests.cpp, CMakeLists.txt, docs/changes/C10-midi2-ump-parse-route.md, docs/status-updates/PARITY-41.md
format-bump: none
depends-on: none
blocked-by: none
next: ready for human merge — CI green, Bugbot fixed; device UMP I/O later
updated: 2026-12-14T13:24:00-05:00
notes: Residual after poly pressure + program change — first mergeable UMP parse/route only. Soft claim also covers PARITY-41 MIDI 2.0 portion. Hard claim is PR #802. Windows Debug CI passed; mergeable_state clean.
