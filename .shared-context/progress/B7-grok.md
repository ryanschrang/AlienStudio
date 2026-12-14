id: B7
title: Plugin sandbox worker wire-up (OOP path used)
agent: grok
branch: cursor/b7-sandbox-plugin-worker-b4b4
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/799
cloud-agent: bc-4e106363-f092-5e6d-92b3-e4cf173ab4b4
files: src/SandboxProtocol.h, src/SandboxPlugin.h, src/SandboxPluginWorkerMain.cpp, src/PluginHost.h, src/PluginPanel.h, src/MainComponent.h, CMakeLists.txt, tests/SandboxPluginTests.cpp, docs/changes/B7-sandbox-plugin-worker.md, docs/status-updates/PARITY-38.md, docs/PLUGIN_SANDBOX_DESIGN.md
format-bump: none
depends-on: PLUG-01 (#778 transport)
blocked-by: none
next: review/merge of #799 after rebase CI; follow-up slices for MIDI/instruments or crash-restore
updated: 2026-12-14T12:22:00-05:00
notes: Merged origin/main (A4/C1/C3) into #799; resolved CMakeLists + PARITY-38. Windows Debug was green pre-merge; watching CI after conflict fix. Worker remains VST3-oriented; AU stays in-process.
