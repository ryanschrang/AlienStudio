id: PARITY-39
title: Note timing editing for a Session audio clip
agent: claude
branch: claude/parity-39-note-timing
status: in-progress
pr: 
cloud-agent: 
files: src/PitchNotes.h, src/CommandEngine.h, src/CommandEngine.cpp, src/SessionView.h, tests/NoteTimingEditTests.h, tests/CommandEngineTests.cpp, tests/SessionViewTests.cpp, docs/changes/, docs/status-updates/, .shared-context/
format-bump: none
depends-on: none
blocked-by: none
next: vibrato and formant editing, note length stretching and a spectral editor are not started
updated: 2026-12-22T00:00:00-05:00
notes: CommandEngineTests note timing checks pass on Linux; the dialog is compile-checked, SessionViewTests not yet run.
