id: UISCALE-07
title: Change notifications: ProjectController publishes what changed, views refresh what they show
agent: claude
branch: claude/uiscale-07-change-notifications-885f63
status: in-progress
pr: 1128
cloud-agent: 
files: src/ProjectChanges.h (new), src/ProjectChangeDiff.h (new), src/ProjectController.h/.cpp (listener list, publishing), src/DocumentHistory.h (current()), src/CommandEngine.cpp (two callback sites), src/MainComponent.h (timerCallback, refreshAll), src/SessionView.h, src/TrackMixerPanel.h, src/StepSequencerView.h, src/ChannelRackView.h, tests/ProjectChangesTests.cpp (new), CMakeLists.txt (one test target)
format-bump: none
depends-on: UISCALE-05 (PR 1127, branch merged in so MainComponent.h edits sit on top of it)
blocked-by: none
next: local tests through the build queue, then Debug CI and merge
updated: 2026-12-26T01:00:00-05:00
notes: no roadmap row; UI audit finding P0 "change notifications". Does not split MainComponent.h.
