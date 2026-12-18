id: PARITY-19
title: OSC clock as sync source
agent: grok-build
branch: cursor/parity-19-osc-clock-sync-5d3d
status: in-progress
pr:
cloud-agent: bc-241519c1-dec3-5f49-bfc6-59fd6b8c5d3d
files: src/OscControl.h, src/OscRemote.h, src/OscSettingsPanel.h, src/TopBar.h, src/MainComponent.h, tests/OscControlTests.cpp, docs/changes/PARITY-19-osc-clock-sync.md, docs/status-updates/PARITY-19.md
format-bump: none
depends-on: none
blocked-by: none
next: wire SyncSource::osc; parse clock whitelist; publish SyncCommand; tests
updated: 2026-12-18T14:15:00Z
notes: ALI-47 wave 4. Out of scope custom address maps, Link redo, MTC replacement. Avoid MIDI Out / groove paths (ALI-48/49).
