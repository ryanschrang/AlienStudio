id: EXPORT-ALS
title: Export Ableton Live .als sets
agent: claude
branch: claude/export-als
status: review
pr: 1141
cloud-agent: 
files: src/AbletonExport.h, src/ForeignExport.h, src/MainComponent.h, src/AppCommands.h, src/UiLocale.h, src/ProjectController.h, tests/AbletonExportTests.cpp, CMakeLists.txt, docs/manual/14-projects.md
format-bump: none
depends-on: none
blocked-by: none
next: merge on green CI, then EXPORT-FLP in its own pull request
updated: 2026-12-27T00:00:00-05:00
notes: EXPORT-FLP follows in a second pull request; it shares ForeignExport.h and the menu wiring.
