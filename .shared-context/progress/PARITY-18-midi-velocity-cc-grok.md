id: PARITY-18
title: MIDI clip velocity + CC1 envelopes (T1-07 residual)
agent: grok
branch: cursor/parity-18-midi-velocity-cc-envelope-899f
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/881
cloud-agent: bc-a7c6ed81-388b-56e5-b968-c97661f5899f
files: src/Timeline.h, src/ToneEngine.h, src/ToneEngine.cpp, src/SessionProject.h, src/SessionProject.cpp, src/SongClipCommands.h, src/CommandEngine.cpp, src/CommandScript.cpp, src/TimelineView.h, tests/CommandEngineTests.cpp, tests/SessionProjectTests.cpp, docs/changes/, docs/status-updates/
format-bump: 124
depends-on: none
blocked-by: none
next: model + playback + UI + tests; claim format 124 (#878 holds 123)
updated: 2026-12-18T02:56:37-05:00
notes: Gain/pan MIDI envelopes already on main (#844). This residual adds velocity scale + one CC (CC1) clip envelopes.
