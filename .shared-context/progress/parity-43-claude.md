id: PARITY-43
title: Video reference track, SMPTE timecode ruler and scoring workflow
agent: claude
branch: claude/parity-43-video
status: in-progress
pr: 1071
cloud-agent: 
files: src/Timecode.h, src/MarkerLock.h, src/ScoringSettings.h, src/Video*.{h,cpp}, src/Timeline.h, src/TimelineView.h, src/TempoCommands.h, src/SongMarkerCommands.h, src/Command*, src/SessionProject.{h,cpp}, src/ProjectDocument.h, src/PortableProject.h, src/ProjectController.{h,cpp}, src/MainComponent.h, src/ExternalFileDrop.h, CMakeLists.txt, tests/
format-bump: 159
depends-on: #1068 (claims format 158), merge after it
blocked-by: none
next: Windows CI on PR 1071; then a person checks playback and export on Windows
updated: 2026-12-23T00:00:00Z
notes: 
