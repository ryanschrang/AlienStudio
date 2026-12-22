id: PARITY-41
title: Poly aftertouch (key pressure) in Piano Roll clips
agent: claude
branch: claude/parity-41-poly-aftertouch
status: in-progress
pr: 
cloud-agent: 
files: src/PianoRollSequence.h, src/SessionProject.h, src/SessionProject.cpp, src/ToneEngine.cpp, src/MidiClipExport.h, src/MidiClipImport.h, tests/, docs/changes/, docs/status-updates/
format-bump: 155 (154 is claimed by the open PARITY-34 PR, 1042)
depends-on: none
blocked-by: none
next: a Piano Roll lane to draw key pressure; built-in synth key pressure
updated: 2026-12-22T00:00:00-05:00
notes: model, playback, MIDI file and project save done; tests pass on Linux.
