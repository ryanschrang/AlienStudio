id: PARITY-32
title: Track playlists first slice (reuse versions)
agent: grok
branch: cursor/parity-32-track-playlists-2602
status: in-review
pr: https://github.com/ryanschrang/AlienStudio/pull/878
cloud-agent: bc-369b5f6e-a7d1-5c44-b960-14112bd32602
files: src/Timeline.h, src/SessionProject.h, src/SessionProject.cpp, src/SongClipCommands.h, src/CommandEngine.h, src/CommandEngine.cpp, src/CommandScript.cpp, src/CommandConvert3.cpp, src/TimelineView.h, tests/TimelineTests.cpp, tests/SessionProjectTests.cpp, tests/CommandEngineTests.cpp, tests/TimelineViewTests.cpp, tests/TimelinePlaybackTests.cpp, docs/changes/PARITY-32-track-playlists.md, docs/status-updates/PARITY-32.md, .shared-context/progress/PARITY-32-grok.md, .shared-context/locks/PARITY-32-track-playlists.md
format-bump: 123
depends-on: none
blocked-by: none
next: push PR; CI on Windows
updated: 2026-12-18T02:05:00-05:00
notes: Reuses TrackVersion/parked from #836. First slice landed locally: playlist naming, create/switch/comp, playlist lanes (view), format 123 playlists key. Out of scope: unlimited Ableton take lanes; Session-view playlists. Linux env cannot link libstdc++; verification is CI.
