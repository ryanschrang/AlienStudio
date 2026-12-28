id: WARP-04
title: Live Stretch for transposed and detuned clips
agent: claude
branch: claude/warp-04-live-transpose
status: released
pr: https://github.com/ryanschrang/AlienStudio/pull/1152
cloud-agent: 
files: src/Timeline.h, src/ToneEngine.cpp, src/TimelineView.h, tests/LiveStretchTests.cpp, tests/TimelinePlaybackTests.cpp
format-bump: none
depends-on: none
blocked-by: none
next: merge on green CI
updated: 2026-12-27T21:45:00-05:00
notes: reversed clips stay on the prepared cache.
