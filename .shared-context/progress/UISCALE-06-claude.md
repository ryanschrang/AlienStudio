id: UISCALE-06
title: Layout breakpoints and min-size tests
agent: claude
branch: claude/uiscale-06-layout-breakpoints-a19114
status: review
pr: the pull request titled "UISCALE-06: layout breakpoints and min-size tests" from this branch (number not known before the single push)
cloud-agent: 
files: src/LayoutBreakpoints.h (new), src/StudioTheme.h (one include), src/WindowLayout.h (limits), src/CompactWorkspace.h, src/DetachableView.h (one line), src/TopBar.h (two thresholds), src/MainComponent.h (one threshold in resized), tests/LayoutProbe.h (new), tests/WorkspaceLayoutTests.cpp (new), CMakeLists.txt (one test target and its name in the test lists)
format-bump: none
depends-on: none
blocked-by: none
next: merge when the Debug build check is green; then set status released. Follow-up: the 18 named known issues in tests/WorkspaceLayoutTests.cpp (mixer, plugins and song lose controls at the 960x650 minimum)
updated: 2026-12-26T09:00:00-05:00
notes: no roadmap row; the ID is new. Same numbers as before, so no visible change. MainComponent.h and TopBar.h edits are single constants, to stay clear of UISCALE-04 and UISCALE-05.
