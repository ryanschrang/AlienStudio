id: PARITY-15
title: Use a saved synth patch on a Channel Rack instrument
agent: codex
branch: codex/rack-user-synth-patch
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/911
files: src/RackModel.h, src/RackEngine.cpp, src/RackProject.h, src/SessionProject.cpp, src/SessionProject.h, src/CommandEngine.h, src/CommandEngine.cpp, src/CommandScript.cpp, src/RackChannelCommands.h, src/PresetBrowser.h, src/ShellPanels.h, src/MainComponent.h, src/ChannelRackView.h, tests/RackEngineTests.cpp, tests/RackProjectTests.cpp, tests/RackSoundCommandTests.h
format-bump: 127
depends-on: merged PR 906
blocked-by: none
next: complete focused tests and Windows CI
updated: 2026-12-18T18:06:00-05:00
notes: Model, playback, command, persistence and UI implementation in draft. RackEngineTests passed including the custom-patch real-time allocation regression. MSVC syntax checks passed for SessionProject.cpp, CommandEngine.cpp, CommandScript.cpp and Main.cpp. Full app build, command and persistence tests, manual UI and listening remain pending.
