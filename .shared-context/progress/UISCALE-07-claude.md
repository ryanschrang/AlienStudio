id: UISCALE-07
title: Change notifications: ProjectController publishes what changed, views refresh what they show
agent: claude
branch: claude/uiscale-07-change-notifications-885f63
status: in-progress
pr: 
cloud-agent: 
files: src/ProjectChanges.h (new), src/ProjectController.h (listener list, publishing), src/MainComponent.h (timerCallback, refreshAll call sites), src/SessionView.h, one editor view, tests/ProjectChangesTests.cpp (new), CMakeLists.txt (one test target)
format-bump: none
depends-on: UISCALE-05 (PR 1127, branch merged in so MainComponent.h edits sit on top of it)
blocked-by: none
next: add the notification type and convert Session view first
updated: 2026-12-26T01:00:00-05:00
notes: no roadmap row; UI audit finding P0 "change notifications". Does not split MainComponent.h.
