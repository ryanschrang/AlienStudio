id: LIVE-04
title: Multi-core phases 0 and 1: measure callback time, audio fingerprint safety net
agent: claude
branch: claude/live-04-multicore-measure
status: in-progress
pr: 1314
files: tests/RackIntegrationTests.cpp, tests/ReferenceProjectRegressionTests.cpp, tests/ReferenceDeterminismChecks.h, src/CallbackStages.h, src/ToneEngine.cpp (compiled-out timer marks), CMakeLists.txt, docs/TRACK_CAPACITY_DESIGN.md
format-bump: none
depends-on: none
blocked-by: none
next: build, measure, write findings into TRACK_CAPACITY_DESIGN.md
updated: 2027-01-01T21:00:00-05:00
notes: measurement and tests only; no engine behaviour change
