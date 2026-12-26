id: UISCALE-06
title: Layout breakpoints and min-size tests
agent: claude
branch: claude/uiscale-06-layout-breakpoints-a19114
status: in-progress
pr: 
cloud-agent: 
files: src/LayoutBreakpoints.h (new), src/StudioTheme.h (one include), src/WindowLayout.h (limits), src/CompactWorkspace.h, src/DetachableView.h (one line), src/TopBar.h (two thresholds), src/MainComponent.h (one threshold in resized), tests/LayoutProbe.h (new), tests/WorkspaceLayoutTests.cpp (new), CMakeLists.txt (one test target and its name in the test lists)
format-bump: none
depends-on: none
blocked-by: none
next: build at low load, run the new test and the tests that use the changed headers, open the pull request
updated: 2026-12-25T19:20:00-05:00
notes: no roadmap row; the ID is new. Same numbers as before, so no visible change. MainComponent.h and TopBar.h edits are single constants, to stay clear of UISCALE-04 and UISCALE-05.
