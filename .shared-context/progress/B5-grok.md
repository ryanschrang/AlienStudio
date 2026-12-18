id: B5
title: Talkback mic to cue/monitor
agent: grok
branch: cursor/b5-talkback-2e71
status: in-progress
pr:
cloud-agent: bc-e2c4dddf-d6db-527a-985b-d1a9195b2e71
files: src/Talkback.h, src/ToneEngine.h, src/ToneEngine.cpp, src/TrackMixerPanel.h, src/MainComponent.h, tests/ToneEngineTests.cpp, docs/changes/B5-talkback.md, .shared-context/progress/B5-grok.md, .shared-context/locks/B5-talkback.md
format-bump: none
depends-on: none
blocked-by: none
next: open PR; wait for Windows CI ToneEngineTests
updated: 2026-12-17T22:15:00-05:00
notes: B5 residual only — Cue/PFL and External Effect untouched. Machine prefs (Talkback.json) for dim + optional MIDI bind. No project format bump.
