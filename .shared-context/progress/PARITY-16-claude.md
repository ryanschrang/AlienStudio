id: PARITY-16
title: Live-warped streamed clips are silent after a jump or loop wrap
agent: claude
branch: claude/serene-snyder-733c85
status: in-progress
pr: 1248
cloud-agent:
files: src/StreamWindow.h, src/ToneEngine.h, src/ToneEngine.cpp, tests/TimelinePlaybackTests.cpp, tests/StreamWindowTests.cpp, docs/changes/
format-bump: none
depends-on: none
blocked-by: none
next: failing test, then fix
updated: 2026-12-30
notes: does not touch MainComponent.h, CMakeLists.txt or SessionPlayersPanel.h
