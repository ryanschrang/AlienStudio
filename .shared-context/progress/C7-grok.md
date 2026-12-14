id: C7
title: Script Console session/mixer allowlist and console affordances
agent: grok
branch: cursor/c7-script-session-allowlist-b816
status: in-review
pr: https://github.com/ryanschrang/AlienStudio/pull/803
cloud-agent: bc-13f48ab7-7158-5d10-9501-408c223eb816
files: src/UserScript.h, src/UserScript.cpp, src/ScriptConsole.h, tests/CommandEngineTests.cpp, docs/SCRIPT_CONSOLE.md, docs/changes/C7-script-session-allowlist.md, docs/status-updates/EXT-01.md, docs/status-updates/PARITY-42.md
format-bump: none
depends-on: none
blocked-by: none
next: confirm Debug CI after rebase onto main (post #802)
updated: 2026-12-14T14:11:00-05:00
notes: Rebased onto main@ad80b58 (#802 C10 + #806 B7 soft). No CMakeLists conflict — #803 does not touch CMake. Head 24fe16c. Waiting CI.
