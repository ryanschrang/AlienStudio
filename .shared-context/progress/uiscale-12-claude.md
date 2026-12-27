id: UISCALE-12
title: Marker menu: Lock to timecode shared a number with Note...
agent: claude
branch: claude/uiscale-12-marker-menu-ids-b738ad
status: review
pr: 1144
cloud-agent: 
files: src/SongCommands.h (one line, the cmdLockMarker number), src/TimelineView.h, tests/TimelineViewTests.cpp
format-bump: none
depends-on: none
blocked-by: none
next: merge on green Debug CI
updated: 2026-12-27T11:45:00-05:00
notes: the numbers live in src/SongCommands.h since PR 1139, so the fix touches one line there; UISCALE-13 works in that file too
