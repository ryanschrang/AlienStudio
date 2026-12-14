id: C3
title: Channel layouts and surround monitor path
agent: grok
branch: cursor/c3-channel-layouts-monitor-c92e
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/800
cloud-agent: bc-c7293518-61a2-5a59-a7ab-5f34e91ac92e
files: src/ChannelLayout.h, src/SurroundMonitor.h, src/AudioDeviceSettings.h, src/ToneEngine.h, src/ToneEngine.cpp, src/MainComponent.h, tests/ChannelLayoutTests.cpp, tests/ToneEngineTests.cpp, CMakeLists.txt, docs/changes/C3-channel-layouts-monitor.md
format-bump: none
depends-on: none
blocked-by: none
next: await CI; next slice is multichannel buses (format bump); Atmos still deferred
updated: 2026-12-14T10:45:00-05:00
notes: Draft PR #800 claims C3. First slice shipped: discrete layouts + surround monitor path (stereo → front L/R). Gap remains STILL TRUE for full surround/Atmos.
