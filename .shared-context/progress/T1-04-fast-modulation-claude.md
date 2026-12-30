id: T1-04
title: D41 fast modulation on the affected devices only, and a light rack voice reset (audit item E)
agent: claude
branch: claude/t1-04-e-fast-modulation
status: review
pr: https://github.com/ryanschrang/AlienStudio/pull/1241
cloud-agent: 
files: src/PluginRuntime.h, src/ToneEngine.cpp, src/ToneEngine.h, src/SynthEngine.h, src/RackEngine.cpp, tests/PluginAutomationPlaybackTests.cpp, tests/RackIntegrationTests.cpp, src/DeviceTimingMain.cpp, tests/SynthEngineTests.cpp, docs/DEVICE_TIMING.md, docs/changes/T1-04-d41-fast-modulation.md
format-bump: none
depends-on: PR 1240 (stacked on claude/determined-curie-30eab7)
blocked-by: none
next: review and merge after PR 1240
updated: 2026-12-30
notes: follows the D40 numbers in docs/DEVICE_TIMING.md.
