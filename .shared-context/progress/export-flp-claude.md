id: EXPORT-FLP
title: Export FL Studio .flp projects
agent: claude
branch: claude/export-flp
status: in-progress
pr: 1147
cloud-agent: 
files: src/FlStudioExport.h, src/ForeignExport.h, src/UiLocale.h, tests/FlStudioExportTests.cpp, CMakeLists.txt, docs/manual/14-projects.md
format-bump: none
depends-on: EXPORT-ALS (merged, pull request 1141)
blocked-by: none
next: in FlStudioExport.h write events 169 (u32 15) and 28 (byte 1) after 159 (stops the FL Studio crash on audio clips, seen working), the 500 playlist track events (238 + 43) after the playlist, and byte 0x1f at +5 of each 225 record (levels were ignored without it, not yet seen working); then test, re-check in FL Studio 2026, merge
updated: 2026-12-27T18:30:00-05:00
notes: second half of the approved design in docs/superpowers/specs/2026-12-27-ableton-flstudio-export-design.md.
