id: UISCALE-12
title: Marker menu: Lock to timecode shared a number with Note...
agent: claude
branch: claude/uiscale-12-marker-menu-ids-b738ad
status: in-progress
pr: 
cloud-agent: 
files: src/SongCommands.h (one line, the cmdLockMarker number), src/TimelineView.h, tests/TimelineViewTests.cpp, docs/changes/UISCALE-12-marker-menu-ids.md
format-bump: none
depends-on: none
blocked-by: none
next: fix the number, add a compile-time check, run TimelineViewTests
updated: 2026-12-27T11:45:00-05:00
notes: the numbers live in src/SongCommands.h since PR 1139, so the fix touches one line there; UISCALE-13 works in that file too
