id: PARITY-38
title: CLAP plugin hosting (effects first)
agent: claude
branch: parity-38/clap-host
status: in-progress
pr:
cloud-agent:
files: src/ClapHost.h, src/PluginScan.h, src/PluginHost.h, CMakeLists.txt, tests/ClapHostTests.cpp, tests/TestPlugin
format-bump: none
depends-on: none
blocked-by: none
next: ClapPluginFormat (juce::AudioPluginFormat) over the CLAP C headers; scan .clap; load effects; test with a small in-repo CLAP gain plugin
updated: 2026-12-20T13:10:00-05:00
notes: ARA2, VST2 and instruments come after. Sandbox worker picks CLAP up through the format manager.
