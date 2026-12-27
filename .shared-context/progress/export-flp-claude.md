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
next: look inside an exported project in FL Studio 2026 (needs the user to grant screen access to FL Studio), then merge
updated: 2026-12-27T18:30:00-05:00
notes: second half of the approved design in docs/superpowers/specs/2026-12-27-ableton-flstudio-export-design.md.
