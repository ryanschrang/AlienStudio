id: A4
title: Enable macOS Audio Unit hosting
agent: grok
branch: cursor/a4-au-hosting-3d03
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/797
cloud-agent: bc-8fe082de-7440-5087-b5c7-38f49a763d03
files: CMakeLists.txt, src/PluginScan.h, src/PluginHost.h, src/Main.cpp, src/MainComponent.h, src/PluginPanel.h, src/PluginCheckMain.cpp, src/PluginBlocklist.h, src/ChannelRackView.h, tests/PluginScanTests.cpp, tests/StockEffectsTests.cpp, tests/PluginPanelTests.cpp, tests/ScanChildHelper.cpp, docs/changes/A4-au-hosting.md, docs/status-updates/PARITY-38.md
format-bump: none
depends-on: none
blocked-by: none
next: ready for review — Windows Debug CI green; Mac AU listening still needs a person
updated: 2026-12-14T10:48:00-05:00
notes: PR #797 ready for review. AU via JUCE on Apple; CLAP/ARA deferred. Preflight/blocklist remain VST3-file-backed.
