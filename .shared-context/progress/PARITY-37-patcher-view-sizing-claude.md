---
id: PARITY-37
title: Patcher view grows, scrolls and keeps level labels visible
agent: claude
branch: claude/parity-37-patcher-view-sizing
status: review
pr: 1085
updated: 2026-12-23
files: src/PatcherView.h, src/PluginPanel.h, tests/PluginPanelTests.cpp, docs/manual/12-mixer.md
format-bump: none
depends-on: the docs pull request for the Patcher view (1084), for the manual text only
---
Three display problems seen in the running app: the view keeps its opening size, six effects in series cut off Output, and a box can hide a cable's level.

Fixed and tested. In the running app: the view grew when FX 1 to FX 3 added a column, six effects in series scroll to Output, and a -6 dB label stays clear of the boxes. Not tried there: resting a dragged cable at the edge with a physical mouse, pen or finger (PluginPanelTests covers it).
