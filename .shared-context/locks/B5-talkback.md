id: B5
agent: grok
paths: src/Talkback.h, src/ToneEngine.h, src/ToneEngine.cpp, src/TrackMixerPanel.h, src/MainComponent.h, tests/ToneEngineTests.cpp
intent: talkback mic → cue/monitor with momentary hold, dim prefs, mixer UI
expires: 2026-12-19T22:00:00-05:00
updated: 2026-12-17T22:00:12-05:00
pr: https://github.com/ryanschrang/AlienStudio/pull/869
cloud-agent: bc-e2c4dddf-d6db-527a-985b-d1a9195b2e71
notes: advisory only; stale locks expected. Avoid overlapping Cue/PFL redesign. Draft PR #869.
