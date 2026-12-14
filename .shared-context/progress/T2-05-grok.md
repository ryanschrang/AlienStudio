id: T2-05
title: Persist Session crossfader with the project
agent: grok
branch: cursor/t2-05-crossfader-persist-3dc9
status: in-progress
pr:
cloud-agent: bc-d2b1192c-b1e7-5d8b-9fa5-961f12ee3dc9
files: src/TrackMixer.h, src/TrackMixerPanel.h, src/SessionProject.h, src/SessionProject.cpp, src/ProjectController.h, src/ProjectController.cpp, src/ControllerMapping.h, src/ControllerDispatcher.h, tests/MixerRoutingTests.cpp, docs/changes/T2-05-crossfader-persist.md, docs/status-updates/T2-05.md
format-bump: 101
depends-on: none
blocked-by: none
next: store crossfade side on TrackSettings and position on SessionProjectData; history edits; MIDI map target; tests
updated: 2026-12-14T01:00:00-05:00
notes: Avoid FX #785/#786 and T2-04 #790. Soft claim only until draft PR opens.
