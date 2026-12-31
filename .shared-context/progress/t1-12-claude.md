id: T1-12
title: Windows Audio device opens in seconds, not over a minute
agent: claude
branch: claude/t1-12-wasapi-open
status: in-progress
pr: 1266
cloud-agent:
files: tools/patch_juce.cmake, CMakeLists.txt
format-bump: none
depends-on: none
blocked-by: none
next: CI, then the owner tries the audio settings on hardware
updated: 2026-12-30T12:00:00-05:00
notes: JUCE queryMaxNumChannels made ~6,500 IsFormatSupported calls per device in WASAPI shared modes
