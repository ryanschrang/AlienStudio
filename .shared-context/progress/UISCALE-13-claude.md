id: UISCALE-13
title: Application commands can take the Song timeline's key chords again
agent: claude
branch: claude/uiscale-13-timeline-key-rebind-74e7b5
status: review
pr: 1145
cloud-agent: 
files: src/Keymap.h, src/AppearancePanel.h, src/UiLocale.h, tests/CommandRegistryTests.cpp, tests/AppearanceTests.cpp, tests/TimelineViewTests.cpp
format-bump: none
depends-on: none
blocked-by: none
next: Debug CI, then merge
updated: 2026-12-27T11:50:00-05:00
notes: Keymap::tryRebind lets an application command take a chord from a song.* command, whose row is then empty. No edit to src/TimelineView.h.
