id: IMPORT-ALS
title: Import Ableton Live .als projects
agent: claude
branch: claude/import-als
status: in-progress
pr: 1060
cloud-agent: 
files: src/AbletonImport.h, src/ForeignImport.h, tests/AbletonImportTests.cpp, CMakeLists.txt
format-bump: none
depends-on: REQ-30
blocked-by: none
next: Windows CI, then review; needs a real .als to check against
updated: 2026-12-23T00:00:00Z
notes: Stacked on claude/req-30-dawproject until it merges.
