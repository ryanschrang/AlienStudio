id: PLAYER-01
title: Bass and keys on a drum kit track hit pads instead of playing notes
agent: claude
branch: claude/session-part-on-kit
status: review
pr: https://github.com/ryanschrang/AlienStudio/pull/1246
cloud-agent: 
files: src/SessionPlayersPanel.h, tests/SessionPlayersPanelTests.h, docs/manual/09-song.md, docs/changes/PLAYER-01-part-on-kit-track.md
format-bump: none
depends-on: PR 1244 (merged)
blocked-by: none
next: CI, then merge
updated: 2026-12-30T04:45:00-05:00
notes: ProjectControllerTests pass locally (Release). Not tried in the running app.
