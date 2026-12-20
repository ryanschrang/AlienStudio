id: DJ-04
title: DJ cues, loops, beat jump, 3-band EQ with kill and filter
agent: claude
branch: claude/dj-04-cues-loops-eq
status: in-progress
pr: 
cloud-agent: 
files: src/DjModuleAbi.h, src/dj/DjEngine.h, src/dj/DjMixer.h, src/DjModulePanel.h, tests/DjEngineTests.cpp, tests/DjMixerTests.cpp, CMakeLists.txt, docs/DJ_MODULE.md
format-bump: none
depends-on: DJ-03 (PR 965, not merged yet; this branch is stacked on it)
blocked-by: none
next: DJ-05 plugin and effect slots
updated: 2026-12-20T18:00:00-05:00
notes: Library browser is left out of this step; decks already take a file by button or drag and drop.

## Update
- ABI v4, channel strip (EQ, kills, filter), hot cues, loops, beat jump and the deck window written; DjMixerTests, DjEngineTests, DjBeatGridTests, DjModuleLoaderTests pass (Debug). Release app builds (two compiler crashes in unrelated files, third attempt clean).
- Not verified: listening to EQ, filter and loops, how the window looks, a launch of this build.
