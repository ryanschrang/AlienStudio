id: WARP-04
title: Live Stretch for transposed and detuned clips
agent: claude
branch: claude/warp-04-live-transpose
status: in-progress
pr: pending
cloud-agent: 
files: src/Timeline.h, src/ToneEngine.cpp, src/TimelineView.h (menu state only), tests/LiveStretchTests.cpp, tests/TimelinePlaybackTests.cpp, tests/SessionProjectTests.cpp
format-bump: none
depends-on: none
blocked-by: none
next: let the live stretcher apply the clip's transpose; test
updated: 2026-12-27T21:45:00-05:00
notes: reversed clips stay on the prepared cache.
