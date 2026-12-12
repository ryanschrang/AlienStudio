id: PARITY-09
title: Per-track real-time MIDI FX chains (engine slice)
agent: claude
branch: claude/midi-fx-rack
status: in-progress
pr: 738
cloud-agent: 
files: src/MidiFx.h, src/ToneEngine.h, src/ToneEngine.cpp, src/SessionProject.h, src/SessionProject.cpp, src/TrackMixer.h, src/ProjectController.cpp, src/CommandEngine.h, src/CommandEngine.cpp, src/CommandConvert3.cpp, src/CommandScript.cpp, tests/MidiFxTests.cpp
format-bump: 78
depends-on: none
blocked-by: none
next: MidiFx.h tests, then engine routing of clip notes, save/load, SetTrackMidiFx command
updated: 2026-12-11T17:40:00-05:00
notes: Slice 1 = engine, devices, save/load, command. UI rack, automation and presets follow in later PRs.
