id: PARITY-16
title: Live Re-Pitch, tempo and chord detection for streamed audio
agent: claude
branch: claude/parity-16-streamed-tools
status: in progress
files: src/ClipMono.h, src/ClipTempo.h, src/ChordDetectAudio.h, src/LiveRepitch.h, src/StreamWindow.h, src/ToneEngine.cpp, src/ToneEngine.h, src/WavExport.h, src/CommandEngine.cpp, src/SongClipCommands.h, src/SessionView.h, src/TimelineView.h
format-bump: none
blocked-by: none
next: local tests, then ready on green CI
notes: an offline render loads the disk windows of live-warped clips on its own thread; before, a streamed Live Stretch clip could have gaps in an export.
