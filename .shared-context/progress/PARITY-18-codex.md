id: PARITY-18
title: Session MIDI clip velocity and CC1 modulation envelopes
agent: codex
branch: codex/session-midi-envelopes
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/920
files: src/ClipEnvelope.h, src/PianoRollSequence.h, src/PianoRollProcessing.h, src/SessionProject.cpp, src/SessionProject.h, src/SessionView.h, src/Timeline.h, src/ToneEngine.cpp, src/ProjectController.h
format-bump: pending after #911 and #918
depends-on: merged #881
blocked-by: none
next: run focused Windows integration tests, then merge the preceding format change and allocate the version
notes: PianoRollSequenceTests passed (velocity, CC1 ramps, loop, reset, parser and allocation). Initial MSVC syntax checks passed for engine, project, command and app. Full SessionViewTests, CommandEngineTests, SessionProjectTests and Windows listening pending.
