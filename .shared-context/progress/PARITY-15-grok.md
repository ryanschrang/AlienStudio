id: PARITY-15
title: Use a saved synth patch on the live synth
agent: grok
branch: cursor/parity-15-use-user-patch-c11d
status: in-progress
pr:
cloud-agent:
files: src/UserSynthPatch.h, src/PresetBrowser.h, src/ShellPanels.h, src/MainComponent.h, src/ToneEngine.h, src/ToneEngine.cpp, src/ProjectDocument.h, src/ProjectController.h, src/ProjectController.cpp, src/SessionProject.h, src/SessionProject.cpp, src/CommandEngine.h, src/CommandEngine.cpp, src/CommandConvert3.cpp, src/CommandScript.cpp, src/UserScript.h, tests/PresetBrowserTests.h, tests/ProjectSettingCommandTests.h, docs/changes/PARITY-15-use-user-patch.md, docs/status-updates/PARITY-15.md
format-bump: 118
depends-on: none
blocked-by: none
next: store live custom Patch (format 118), SetLiveUserPatch, Use preset for user rows
updated: 2026-12-17T10:37:00-05:00
notes: Claim only so far. Format 117 is current on main; no open PR claims 118.
