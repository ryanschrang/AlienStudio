id: C10
title: MIDI 2.0 UMP parse/route first slice
agent: grok
branch: cursor/c10-midi2-ump-parse-2e3f
status: in-progress
pr:
cloud-agent: bc-8e4b96af-c5a8-5284-b0de-0587a9e72e3f
files: src/Midi2Ump.h, tests/Midi2UmpTests.cpp, CMakeLists.txt, docs/changes/C10-midi2-ump-parse-route.md, docs/status-updates/PARITY-41.md
format-bump: none
depends-on: none
blocked-by: none
next: open PR; run Midi2UmpTests; leave device UMP I/O for a later slice
updated: 2026-12-14T12:23:36-05:00
notes: Residual after poly pressure + program change — first mergeable UMP parse/route only. Soft claim also covers PARITY-41 MIDI 2.0 portion; no open PR claimed C10/PARITY-41 at start.
