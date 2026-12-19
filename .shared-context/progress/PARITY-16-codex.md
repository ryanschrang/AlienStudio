id: PARITY-16
title: Real-time pitch-preserving Song warp
agent: codex
branch: codex/realtime-pitch-preserving-warp
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/918
files: src/LiveRepitch.h, src/Timeline.h, src/ToneEngine.h, src/ToneEngine.cpp, src/Arrangement.h, src/ArrangementWarp.h, src/ProjectController.cpp, src/TimelineView.h, src/SongClipCommands.h, src/SessionProject.cpp, src/SessionProject.h, src/CommandScript.cpp
format-bump: pending after #911
depends-on: merged #728 and #834
blocked-by: none
next: run integrated Windows playback and persistence tests, then merge main and allocate the version after #911
notes: TimelineTests pass including 0.5x to 2x pitch and stereo; MSVC syntax checks passed for engine, persistence, commands and Main.cpp before streamed fallback. 32-voice synthetic DSP timing at 64 frames: 0.514 ms p99, 0.583 ms maximum against 1.333 ms budget, excluding full app overhead. Actual device and listening checks pending.
