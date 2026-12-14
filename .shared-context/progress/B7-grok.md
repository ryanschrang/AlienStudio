id: B7
title: Plugin sandbox worker wire-up (OOP path used)
agent: grok
branch: cursor/b7-sandbox-plugin-worker-b4b4
status: in-progress
pr:
cloud-agent: bc-4e106363-f092-5e6d-92b3-e4cf173ab4b4
files: src/SandboxProtocol.h, src/SandboxPlugin.h, src/SandboxPluginWorkerMain.cpp, src/PluginHost.h, src/PluginPanel.h, src/MainComponent.h, CMakeLists.txt, tests/SandboxPluginTests.cpp, docs/changes/B7-sandbox-plugin-worker.md, docs/status-updates/PARITY-38.md, docs/PLUGIN_SANDBOX_DESIGN.md
format-bump: none
depends-on: PLUG-01 (#778 transport)
blocked-by: none
next: protocol + AlienPluginWorker + host SandboxedPlugin; FX-only opt-in; tests with AlienTestPlugin
updated: 2026-12-14T10:22:50-05:00
notes: First B7 slice toward shipping sandbox. Transport (#778) unused until this. Residual A4 note: worker remains VST3-oriented for now (AU/CLAP later). Instruments stay in-process in this PR (MIDI over event ring deferred). Editors/state-on-crash deferred.
