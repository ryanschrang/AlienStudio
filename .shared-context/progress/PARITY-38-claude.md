id: PARITY-38
title: CLAP editors (floating window)
agent: claude
branch: claude/parity-38-clap-editors
status: in-progress
pr: 
cloud-agent: 
files: src/ClapHost.h, tests/TestPlugin/ClapGainPlugin.cpp, tests/ClapHostTests.cpp, docs/changes/, docs/status-updates/, .shared-context/
format-bump: none
depends-on: none
blocked-by: none
next: embedded CLAP GUIs (set_parent into a host window), the ARA2 host and VST2 are not started
updated: 2026-12-22T00:00:00-05:00
notes: ClapHostTests pass on Linux under Xvfb; nothing tried with a real CLAP plugin or on Windows.
