id: MIDI-02
title: Live MIDI arrival time to sample offset; MIDI output anchored to sample time
agent: claude
branch: claude/midi-timing
status: in-progress
pr: 1233
cloud-agent:
files: src/ToneEngine.h, src/ToneEngine.cpp, src/NoteQueue.h, src/MidiInputEngine.h, src/MidiInputPanel.h, src/Midi2UmpInput.h, src/MainComponent.h, src/coordinators/PadBankCoordinator.h, tests/MidiRecordingTests.cpp
format-bump: none
depends-on: none (1210 and 1217 merged; main merged into this branch)
blocked-by: none
next: green CI, then ready
updated: 2026-12-29
notes:
