id: UISCALE-10
title: Timeline context menus built from the command registry
agent: claude
branch: claude/uiscale-10-timeline-commands-304f0d
status: in-progress
pr: 
cloud-agent: 
files: src/CommandRegistry.h, src/CommandMenu.h (new), src/SongCommands.h (new), src/TimelineView.h (TimelineCanvas menus and keys only), src/AppCommands.h (catalog), src/MainComponent.h (palette rows, key hand-off), tests/CommandRegistryTests.cpp, tests/TimelineViewTests.cpp
format-bump: none
depends-on: UISCALE-05 (PR 1127), merged
blocked-by: none
next: clip and track menus first, then tests, Release build, PR ready
updated: 2026-12-26T22:10:00-05:00
notes: no roadmap row; UI audit follow-up. No new UiLocale ids planned (labels stay as they are); layout code in TimelineView is not touched.
