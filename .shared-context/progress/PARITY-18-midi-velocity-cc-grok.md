id: PARITY-18
title: MIDI clip velocity + CC1 envelopes (T1-07 residual)
agent: grok
branch: cursor/parity-18-midi-velocity-cc-envelope-899f
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/881
cloud-agent: bc-a7c6ed81-388b-56e5-b968-c97661f5899f
files: src/Timeline.h, src/ToneEngine.h, src/ToneEngine.cpp, src/SessionProject.h, src/SessionProject.cpp, src/SongClipCommands.h, src/CommandEngine.cpp, src/CommandScript.cpp, src/TimelineView.h, tests/CommandEngineTests.cpp, tests/SessionProjectTests.cpp, tests/TimelineTests.cpp, docs/changes/, docs/status-updates/
format-bump: 124
depends-on: none
blocked-by: none
next: Windows CI; fix if red
updated: 2026-12-18T03:20:00-05:00
notes: Ready PR #881. Velocity + CC1 on Song MIDI clips; format 124 (#878 holds 123).
