id: PARITY-16
title: Real-time pitch-preserving Song warp
agent: codex
branch: codex/realtime-pitch-preserving-warp
status: done
pr: https://github.com/ryanschrang/AlienStudio/pull/918
files: docs only
format-bump: none
depends-on: merged #728 and #834
blocked-by: none
next: none; the real-time pitch-preserving warp shipped as WARP-04 Live Stretch in #921, so the separate livePitchPreserving mode was dropped
notes: TimelineTests pass including 0.5x to 2x pitch and stereo; MSVC syntax checks passed for engine, persistence, commands and Main.cpp before streamed fallback. 32-voice synthetic DSP timing at 64 frames: 0.514 ms p99, 0.583 ms maximum against 1.333 ms budget, excluding full app overhead. Actual device and listening checks pending.
