id: EXPORT-ALS
title: Export Ableton Live .als sets
agent: claude
branch: claude/export-als
status: in-progress
pr: 1141
cloud-agent: 
files: src/AbletonExport.h, src/ForeignExport.h, src/MainComponent.h, src/AppCommands.h, src/UiLocale.h, src/ProjectController.h, tests/AbletonExportTests.cpp, CMakeLists.txt, docs/manual/14-projects.md
format-bump: none
depends-on: none
blocked-by: none
next: read a set saved by Live 12, then tests and the writer
updated: 2026-12-27T00:00:00-05:00
notes: EXPORT-FLP follows in a second pull request; it shares ForeignExport.h and the menu wiring.
