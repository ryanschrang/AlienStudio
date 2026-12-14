id: A4
title: Enable macOS Audio Unit hosting
agent: grok
branch: cursor/a4-au-hosting-3d03
status: in-progress
pr:
cloud-agent: bc-8fe082de-7440-5087-b5c7-38f49a763d03
files: CMakeLists.txt, src/PluginScan.h, src/PluginHost.h, src/Main.cpp, src/MainComponent.h, src/PluginPanel.h, src/PluginCheckMain.cpp, tests/PluginScanTests.cpp, docs/changes/A4-au-hosting.md, docs/status-updates/PARITY-38.md
format-bump: none
depends-on: none
blocked-by: none
next: wire JUCE_PLUGINHOST_AU on Apple; generalize hosted-format gates; AU folder discovery; tests
updated: 2026-12-14T09:53:03-05:00
notes: Incremental A4/PARITY-38 first PR. JUCE hosts AU natively; CLAP needs third-party host (deferred); ARA needs SDK + document model (deferred). Preflight/blocklist remain VST3-file-backed for now.
