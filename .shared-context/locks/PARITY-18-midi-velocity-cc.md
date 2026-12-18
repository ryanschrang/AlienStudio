id: PARITY-18
agent: grok
paths: src/Timeline.h, src/ToneEngine.h, src/ToneEngine.cpp, src/SessionProject.h, src/SessionProject.cpp, src/SongClipCommands.h, src/CommandEngine.cpp, src/CommandScript.cpp, src/TimelineView.h
intent: MIDI clip velocity + CC1 envelopes (format 124); soft claim only
expires: 2026-12-20T02:56:37-05:00
updated: 2026-12-18T02:56:37-05:00
pr: https://github.com/ryanschrang/AlienStudio/pull/881
cloud-agent: bc-a7c6ed81-388b-56e5-b968-c97661f5899f
notes: advisory only; stale locks expected; #878 claims format 123 so this claims 124
