id: PARITY-06
title: Finish Piano Roll MIDI CC, pitch bend, and pressure lanes
agent: antigravity
branch: antigravity/parity-06-piano-roll-cc-lanes
status: in-progress
pr: 
cloud-agent: 
files: src/PianoRollSequence.h, src/SessionProject.h, src/SessionProject.cpp, src/MidiClipImport.h, src/MidiClipExport.h, src/PianoRollMultiClip.h, src/ProjectDocument.h, src/MainComponent.h, src/SessionView.h, src/TimelineView.h, src/SynthEngine.h, src/ToneEngine.h, src/ToneEngine.cpp, src/PianoRollEditor.h, tests/PianoRollSequenceTests.cpp, tests/PianoRollTransposeTests.cpp, tests/PianoRollMultiClipTests.cpp, tests/SessionProjectTests.cpp, tests/MidiClipExportTests.cpp, tests/SynthEngineTests.cpp, tests/ToneEngineTests.cpp, docs/changes/PARITY-06-controller-lane-playback.md, docs/status-updates/PARITY-06.md
format-bump: 102
depends-on: none
blocked-by: none
next: open draft PR, implement channel pressure + scheduler playback + ToneEngine/SynthEngine routing + PianoRollEditor UX
updated: 2026-12-14T00:10:30-08:00
notes: Completes PARITY-06 after PR #736 and 39e5cc2. Avoids MainComponent.h ~893 and SessionView.h ~1529 touched by PR #792.
