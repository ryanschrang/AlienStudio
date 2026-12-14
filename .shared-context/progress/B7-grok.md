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
next: wait Windows CI on #799; then MIDI/instruments or crash-restore as follow-up
updated: 2026-12-14T10:35:00-05:00
notes: Draft PR #799 claims B7. SandboxTransport now used for opt-in VST3 effects via AlienPluginWorker. Residual A4 note: worker remains VST3-oriented. Instruments/editors/crash-restore deferred.
