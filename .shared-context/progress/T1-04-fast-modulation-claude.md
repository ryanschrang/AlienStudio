id: T1-04
title: D41 fast modulation on the affected devices only, and a light rack voice reset (audit item E)
agent: claude
branch: claude/t1-04-e-fast-modulation
status: in-progress
pr: 
cloud-agent: 
files: src/PluginRuntime.h, src/ToneEngine.cpp, src/ToneEngine.h, src/SynthEngine.h, src/RackEngine.cpp, tests/PluginAutomationPlaybackTests.cpp, tests/RackIntegrationTests.cpp
format-bump: none
depends-on: PR 1240 (stacked on claude/determined-curie-30eab7)
blocked-by: none
next: failing test, implement, measure
updated: 2026-12-29
notes: follows the D40 numbers in docs/DEVICE_TIMING.md.
