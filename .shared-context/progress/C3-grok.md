id: C3
title: Channel layouts and surround monitor path
agent: grok
branch: cursor/c3-channel-layouts-monitor-c92e
status: in-review
pr: https://github.com/ryanschrang/AlienStudio/pull/800
cloud-agent: bc-c7293518-61a2-5a59-a7ab-5f34e91ac92e
files: src/ChannelLayout.h, src/SurroundMonitor.h, src/AudioDeviceSettings.h, src/ToneEngine.h, src/ToneEngine.cpp, src/MainComponent.h, tests/ChannelLayoutTests.cpp, tests/ToneEngineTests.cpp, CMakeLists.txt, docs/changes/C3-channel-layouts-monitor.md
format-bump: none
depends-on: none
blocked-by: none
next: await review/merge; next code slice is multichannel buses (format bump); Atmos still deferred
updated: 2026-12-14T11:18:00-05:00
notes: PR #800 ready for review. Windows Debug CI green; mergeable clean. First slice: discrete layouts + surround monitor path. Gap remains STILL TRUE for full surround/Atmos.
