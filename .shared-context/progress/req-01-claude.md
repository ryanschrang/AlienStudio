id: REQ-01
title: Song note takes on built-in instruments and several tracks; MIDI file drops on the Song
agent: claude
branch: claude/req-01-song-note-takes
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/1288
cloud-agent:
files: src/ProjectController.{h,cpp}, src/SongMidiDrop.h, src/TimelineView.h, src/ToneEngine.{h,cpp}, src/MidiRecording.h, src/MainComponent.h, src/ExternalFileDrop.h
format-bump: none
depends-on: none
blocked-by: none
next: local tests and CI
updated: 2026-12-31T09:20:00-05:00
notes: small ToneEngine edits (record event carries its track); LIVE-04 sessions also touch ToneEngine.
