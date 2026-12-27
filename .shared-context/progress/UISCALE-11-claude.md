id: UISCALE-11
title: Piano Roll in Spanish: leftovers and toolbar fit
agent: claude
branch: claude/uiscale-11-piano-roll-spanish-0ec51b
status: in-progress
pr: pending
cloud-agent: 
files: src/UiLocale.h (new roll* ids at the end of the roll block), src/PianoRollEditor.h (text calls and the toolbar row in resized()), tests/LocalisationTests.cpp, tests/WorkspaceLayoutTests.cpp (only the Piano Roll known-issue lines, if the toolbar change removes them)
format-bump: none
depends-on: none
blocked-by: none
next: add ids, lay the toolbar out from its text, extend LocalisationTests, build in Release through tools/agent_build.sh
updated: 2026-12-26T22:05:00-05:00
notes: no roadmap row; the ID is from the 2026-12-26 Release check of main in Spanish. UISCALE-10 may add ids to src/UiLocale.h too; merge main before pushing.
