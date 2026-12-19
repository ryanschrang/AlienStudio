id: PLUGMAN-01
title: Plugin manager: Plugin Library, remembered scan folders, merged plugin list
agent: claude
branch: plugin-manager/library
status: in-progress
pr: 
cloud-agent: 
files: src/PluginLibrarySettings.h, src/PluginLibrary.h, src/PluginLibraryView.h, src/PluginPanel.h, src/MainComponent.h, src/PluginScan.h, tests/PluginLibraryTests.cpp, CMakeLists.txt
format-bump: none
depends-on: none
blocked-by: none
next: open the PR, run the other plugin tests, copy a Release exe to build-test/plugin-manager
updated: 2026-12-19T12:00:00-05:00
notes: shares PluginPanel.h and MainComponent.h with PLUG-01 (#924); keep edits small and merge main when it lands
