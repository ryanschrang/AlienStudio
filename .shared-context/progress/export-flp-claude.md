id: EXPORT-FLP
title: Export FL Studio .flp projects
agent: claude
branch: claude/export-flp
status: released
pr: 1147
cloud-agent: 
files: src/FlStudioExport.h, src/ForeignExport.h, src/UiLocale.h, tests/FlStudioExportTests.cpp, CMakeLists.txt, docs/manual/14-projects.md
format-bump: none
depends-on: EXPORT-ALS (merged, pull request 1141)
blocked-by: none
next: none; still to hear or try by hand: the export from the app's File menu, sound in FL Studio, a muted playlist clip, older FL Studio versions
updated: 2026-12-27T23:30:00-05:00
notes: second half of the approved design in docs/superpowers/specs/2026-12-27-ableton-flstudio-export-design.md. Checked in FL Studio 2026 (26.1.7.5654) with dd3a82cb: audio and pattern clips draw without the earlier crash, mixer levels and names show.
