id: T2-05
title: MIDI map Session crossfader
agent: grok
branch: cursor/t2-05-crossfader-midi-map-3dc9
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/792
cloud-agent: bc-d2b1192c-b1e7-5d8b-9fa5-961f12ee3dc9
files: src/ControllerMapping.h, src/ControllerDispatcher.h, src/CommandEngine.cpp, src/SessionView.h, src/MainComponent.h, tests/ControlSurfaceTests.h, tests/SessionViewTests.cpp, docs/changes/T2-05-crossfader-midi-map.md, docs/status-updates/T2-05.md
format-bump: none
depends-on: none
blocked-by: none
next: wait for Windows CI on #792; after #791 merges, optionally wire MIDI to editCrossfadePosition
updated: 2026-12-14T01:25:00-05:00
notes: Hard claim is draft PR #792. Disjoint from #791 persist. Avoid FX #785/#786 and T2-04 #790.
