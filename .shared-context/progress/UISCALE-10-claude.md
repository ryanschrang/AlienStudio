id: UISCALE-10
title: Timeline context menus built from the command registry
agent: claude
branch: claude/uiscale-10-timeline-commands-304f0d
status: review
pr: 1139
cloud-agent: 
files: src/CommandRegistry.h, src/CommandMenu.h (new), src/SongCommands.h (new), src/TimelineView.h (TimelineCanvas menus and keys only), src/AppCommands.h (catalog), src/MainComponent.h (palette rows, key hand-off), tests/CommandRegistryTests.cpp, tests/TimelineViewTests.cpp, tests/AppearanceTests.cpp
format-bump: none
depends-on: UISCALE-05 (PR 1127), merged
blocked-by: none
next: Debug CI, review. Left for later: marker, ruler, tempo, meter, take, chord, section and place menus (hand-built, 120 addItem calls)
updated: 2026-12-26T23:10:00-05:00
notes: no roadmap row; UI audit follow-up. No new UiLocale ids planned (labels stay as they are); layout code in TimelineView is not touched.
