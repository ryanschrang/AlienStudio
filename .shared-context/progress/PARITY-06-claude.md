id: PARITY-06
title: Controller lane points follow note edits in the Piano Roll
agent: claude
branch: claude/parity-06-cc-follow
status: released
pr: 1007
cloud-agent:
files: src/PianoRollSequence.h, src/PianoRollProcessing.h, src/PianoRollClipboard.h, src/PianoRollEditor.h, tests/PianoRollClipboardTests.cpp, tests/PianoRollSequenceTests.cpp, tests/PianoRollPitchViewTests.cpp
format-bump: none
depends-on: none
blocked-by: none
next: line and step drawing in lanes, then CC 7/11 smoothing, each in its own PR
updated: 2026-12-21T12:00:00-05:00
notes: soft state only
