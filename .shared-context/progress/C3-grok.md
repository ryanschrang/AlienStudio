id: C3
title: Channel layouts and surround monitor path
agent: grok
branch: cursor/c3-channel-layouts-monitor-c92e
status: in-progress
pr:
cloud-agent: bc-c7293518-61a2-5a59-a7ab-5f34e91ac92e
files: src/ChannelLayout.h, src/SurroundMonitor.h, src/AudioDeviceSettings.h, src/CueOutput.h, src/ToneEngine.h, src/ToneEngine.cpp, src/MainComponent.h, tests/ChannelLayoutTests.cpp, tests/ToneEngineTests.cpp, CMakeLists.txt, docs/changes/C3-channel-layouts-monitor.md
format-bump: none
depends-on: none
blocked-by: none
next: ship layout types + surround monitor outs; defer Atmos and multichannel mix summing
updated: 2026-12-14T10:23:49-05:00
notes: Competitive gap C3 still true (no surround/Atmos). First slice is named discrete layouts (mono..7.1), machine-local monitor preference, startup opens N outs, stereo master feeds front L/R. No Atmos objects/beds.
