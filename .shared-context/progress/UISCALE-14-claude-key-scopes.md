id: UISCALE-14
title: Shortcut scopes: one chord for an application command and a Song command; takeover inside a scope
agent: claude
branch: claude/uiscale-14-key-scopes-6b205e
status: in-progress
pr: 
cloud-agent: 
files: src/CommandRegistry.h, src/SongCommands.h, src/Keymap.h, src/AppearancePanel.h, src/UiLocale.h, src/MainComponent.h, src/TimelineView.h, tests/CommandRegistryTests.cpp, tests/AppearanceTests.cpp, tests/TimelineViewTests.cpp, tests/LocalisationTests.cpp
format-bump: none
depends-on: UISCALE-13 (PR 1145, merged)
blocked-by: none
next: scope on each command, scoped key lookup in the window and the timeline, takeover inside a scope, tests
updated: 2026-12-27T13:40:00-05:00
notes: Keymap.json keeps version 1; no project format change.
