id: UISCALE-03
title: Accessible canvas base for the custom-painted editors
agent: claude
branch: claude/uiscale-03-accessible-canvas-40c9cb
status: in-progress
pr: 
cloud-agent: 
files: src/AccessibleCanvas.h (new), src/TimelineView.h (TimelineCanvas), src/PianoRollEditor.h, src/ChannelRackView.h (ChannelRackGrid), src/StepNoteGrid.h, tests/AccessibleCanvasTests.cpp (new), CMakeLists.txt (one test target and its name in three lists)
format-bump: none
depends-on: none
blocked-by: none
next: merge when the Debug build check is green; Narrator has not been tried by a person
updated: 2026-12-25T13:00:00-05:00
notes: no roadmap row; the ID is new. Stays out of the files UISCALE-02 (PR 1117) changes, except CMakeLists.txt, where its lines are far from that PR's ViewRegistryTests lines. Per-note and per-clip child elements are out of scope.
