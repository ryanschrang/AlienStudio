id: DJ-03
title: DJ analysis and sync (beat grid, key, sync with phase lock, quantized start)
agent: claude
branch: claude/dj-03-analysis-sync
status: in-progress
pr: 
cloud-agent: 
files: src/DjModuleAbi.h, src/dj/DjEngine.h, src/dj/DjBeatGrid.h, src/DjAnalysis.h, src/DjTrackDecoder.h, src/DjModulePanel.h, tests/DjBeatGridTests.cpp, tests/DjEngineTests.cpp, CMakeLists.txt, docs/DJ_MODULE.md
format-bump: none
depends-on: DJ-02 (merged, PR 961)
blocked-by: none
next: DJ-04 cues, loops, EQ and filter
updated: 2026-12-20T17:00:00-05:00
notes: Analysis runs in the app on the decoder thread; the module is JUCE-free and receives bpm, first beat and key as commands.

## Update
- ABI v3, beat grid fit, analysis, engine sync and quantize, deck UI written; DjBeatGridTests, DjEngineTests, DjModuleLoaderTests pass (Debug). Release app builds.
- Not verified: real music (only synthetic click tracks), listening to sync, window look, a launch of this build.
