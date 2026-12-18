id: PARITY-19
title: OSC out/feedback + Settings first slice
agent: grok-build
branch: cursor/parity-19-osc-out-settings-5d3d
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/877
cloud-agent: bc-241519c1-dec3-5f49-bfc6-59fd6b8c5d3d
files: src/OscControl.h, src/OscRemote.h, src/OscSettingsPanel.h, src/MainComponent.h, src/ApplicationToolbar.h, src/UiLocale.h, tests/OscControlTests.cpp, docs/changes/PARITY-19-osc-out-settings.md, docs/status-updates/PARITY-19.md, .shared-context/progress/PARITY-19-grok.md, .shared-context/locks/PARITY-19-osc-out.md
format-bump: none
depends-on: none
blocked-by: none
next: wait on Windows CI OscControlTests; address review if any
updated: 2026-12-18T07:05:00Z
notes: Slice 2 on #827. PR #877 open. Out of scope: OSC clock sync source; arbitrary custom address maps. Linux env cannot link libstdc++; CI is the verify path.
