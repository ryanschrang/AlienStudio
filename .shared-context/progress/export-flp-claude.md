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
next: write the exporter and its round-trip test, then open the file in FL Studio 2026
updated: 2026-12-27T07:00:00-05:00
notes: second half of the approved design in docs/superpowers/specs/2026-12-27-ableton-flstudio-export-design.md.
