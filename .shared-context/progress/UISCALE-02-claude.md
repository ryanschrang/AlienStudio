id: UISCALE-02
title: View registry keyed by id
agent: claude
branch: claude/uiscale-02-view-registry-2e14b8
status: released
pr: https://github.com/ryanschrang/AlienStudio/pull/1117
cloud-agent: 
files: src/ViewRegistry.h (new), src/ViewModes.h, src/MainComponent.h (view selection, window layout save/restore), src/TopBar.h (view buttons, More list), src/ApplicationToolbar.h (View menu), src/ExternalFileDrop.h (landingView), src/WindowLayout.h (state keyed by view id), tests/ViewRegistryTests.cpp (new), tests/SongFlowTests.cpp, tests/WindowLayoutTests.h, tests/ApplicationToolbarTests.h, tests/RackIntegrationTests.cpp, tests/MidiClipImportTests.cpp, CMakeLists.txt (one test target)
format-bump: none
depends-on: none
blocked-by: none
next: none; merged in pull request 1117
updated: 2026-12-25T11:40:00-05:00
notes: no roadmap row; phase 2 of the UI audit. Workspace views are shown, tested and saved by id (alien::views::*), not tab number. rackTabIndex, patternModeForTab, filedrop::landingTab, layout::viewCount/viewKeys and ApplicationToolbar::viewCount are gone; use the ids, patternModeForView, landingView and ApplicationToolbar::viewMenu. Views are still all built at start-up.
