id: PARITY-09
title: Per-track real-time MIDI FX chains (presets, live input, Note Echo, commit to clip)
agent: claude
branch: claude/midi-fx-rack
status: in-progress
pr: 742
cloud-agent: 
files: src/MidiFx.h, src/ToneEngine.h, src/ToneEngine.cpp, src/SessionProject.h, src/SessionProject.cpp, src/TrackMixer.h, src/ProjectController.cpp, src/CommandEngine.h, src/CommandEngine.cpp, src/CommandConvert3.cpp, src/CommandScript.cpp, tests/MidiFxTests.cpp
format-bump: none
depends-on: none
blocked-by: none
next: none planned; review and merge PR 742
updated: 2026-12-12T06:30:00-05:00
notes: PR 738 (engine, rack panel, automation, lane picker) merged. This PR adds chain presets, live MIDI input, the Note Echo device and Commit to clip (instead of live record-of-output). The format bump to 78 already landed.
