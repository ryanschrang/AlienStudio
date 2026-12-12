id: PARITY-09
title: Per-track real-time MIDI FX chains (presets and live input)
agent: claude
branch: claude/midi-fx-rack
status: in-progress
pr: pending
cloud-agent: 
files: src/MidiFx.h, src/ToneEngine.h, src/ToneEngine.cpp, src/SessionProject.h, src/SessionProject.cpp, src/TrackMixer.h, src/ProjectController.cpp, src/CommandEngine.h, src/CommandEngine.cpp, src/CommandConvert3.cpp, src/CommandScript.cpp, tests/MidiFxTests.cpp
format-bump: none
depends-on: none
blocked-by: none
next: Note Echo device; optional record-MIDI-FX-output
updated: 2026-12-12T02:50:00-05:00
notes: PR 738 (engine, rack panel, automation, lane picker) merged. This PR adds chain presets and live MIDI input. The format bump to 78 already landed.
