id: PARITY-18
title: Session MIDI clip velocity and CC1 modulation envelopes
agent: codex
branch: codex/session-midi-envelopes-implementation
status: in-progress
pr: pending (claim-only PR 920 merged)
files: src/ClipEnvelope.h, src/PianoRollSequence.h, src/PianoRollProcessing.h, src/SessionProject.cpp, src/SessionProject.h, src/SessionView.h, src/Timeline.h, src/ToneEngine.cpp, src/ProjectController.h
format-bump: 129
depends-on: merged #881
blocked-by: none
next: publish implementation and run full Windows CI
notes: PianoRollSequenceTests passed (velocity, CC1 ramps, loop, reset, parser and allocation). Initial MSVC syntax checks passed for engine, project, command and app. Local Windows Debug SessionViewTests, CommandEngineTests and SessionProjectTests all passed before merging current main; full CI on the new branch and Windows listening pending.
