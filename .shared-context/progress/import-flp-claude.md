id: IMPORT-FLP
title: Import FL Studio .flp projects
agent: claude
branch: claude/import-flp
status: in-progress
pr: 1062
cloud-agent: 
files: src/FlStudioImport.h, src/ForeignImport.h, tests/FlStudioImportTests.cpp, tests/fixtures/flp/, CMakeLists.txt
format-bump: none
depends-on: IMPORT-ALS
blocked-by: none
next: Windows CI, then review; needs a fuller real .flp to check against
updated: 2026-12-23T00:00:00Z
notes: Stacked on claude/import-als.
