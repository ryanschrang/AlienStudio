id: PARITY-38
title: Apply clip gain, fades and envelopes to ARA-rendered audio
agent: claude
branch: claude/parity-38-ara-clip-levels
status: in-progress
pr:
files: src/AraWire.h, src/AraCoordinator.h, src/SandboxPluginWorkerMain.cpp, src/Timeline.h, src/ToneEngine.h, tests/SandboxAraTests.cpp, docs
format-bump: none (the ARA archive is kept in the slot's saved plug-in state)
depends-on: none
blocked-by: none
next: build, run ARA tests, try in the app
updated: 2026-12-23T20:00:00Z
