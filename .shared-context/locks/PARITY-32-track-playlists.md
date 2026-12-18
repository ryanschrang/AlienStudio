id: PARITY-32
agent: grok
paths: src/Timeline.h, src/SessionProject.h, src/SessionProject.cpp, src/SongClipCommands.h, src/CommandEngine.h, src/CommandEngine.cpp, src/CommandScript.cpp, src/TimelineView.h
intent: track playlists first slice on Song tracks (reuse versions; format 123)
expires: 2026-12-20T01:48:39-05:00
updated: 2026-12-18T01:48:39-05:00
pr: https://github.com/ryanschrang/AlienStudio/pull/878
cloud-agent: bc-369b5f6e-a7d1-5c44-b960-14112bd32602
notes: advisory only; stale locks expected
