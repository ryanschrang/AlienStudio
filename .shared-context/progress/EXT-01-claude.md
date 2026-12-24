id: EXT-01
title: JavaScript programs in the Script Console
agent: claude
branch: claude/ext-01-js-scripts
status: in-progress
pr: 1093
cloud-agent:
files: src/ScriptHost.h, src/ScriptHost.cpp, src/UserScript.h, src/UserScript.cpp, src/ScriptConsole.h, CMakeLists.txt
format-bump: none
depends-on: none
blocked-by: none
next: ScriptHostTests and CommandEngineTests in Debug, green CI, merge
updated: 2026-12-23T22:00:00-05:00
notes: QuickJS is compiled from JUCE's bundled header in ScriptHost.cpp; juce_javascript is not linked.
