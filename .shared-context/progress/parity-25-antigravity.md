id: PARITY-25
title: Dynamic FX rack capacity up to 32 slots and rack preset hostWet preservation
agent: antigravity
branch: antigravity/parity-25-dynamic-fx-slots
status: review
pr: https://github.com/ryanschrang/AlienStudio/pull/814
cloud-agent: 
files: src/PluginState.h, src/ParameterAutomation.h, src/PluginRuntime.h, src/PluginHost.h, src/DeviceCommands.h, src/PluginPanel.h, src/RackPreset.h, src/WavExport.h, src/MainComponent.h, src/SessionProject.h, src/SessionProject.cpp, tests/DeviceCommandTests.h, tests/MasteringChainTests.h, tests/RackPresetTests.h, tests/InstrumentRackPresetTests.h, tests/PluginRuntimeTests.cpp, tests/PluginAutomationPlaybackTests.cpp, tests/PluginPanelTests.cpp, docs/changes/PARITY-25-dynamic-fx-slots.md, docs/status-updates/PARITY-25.md
format-bump: 103
depends-on: none
blocked-by: none
next: await Windows CI
updated: 2026-12-15T02:08:00Z
notes: Completing PARITY-25 beyond PR #753 host Dry/Wet by lifting the 8-FX-slot ceiling per rack to 32 dynamic slots (format 103) and preserving hostWet in rack presets.
