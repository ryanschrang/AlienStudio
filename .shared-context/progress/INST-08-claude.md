id: INST-08
title: Factory presets core (item A of docs/FACTORY_PRESETS_PLAN.md)
agent: claude
branch: claude/ecstatic-margulis-452c02
status: ready-for-review
pr: 1191
cloud-agent:
files: src/presets/, src/PluginPresetCommands.h, src/PluginPanel.h, src/MainComponent.h, src/UiLocale.h, tests/StockPresetTests.cpp, CMakeLists.txt
format-bump: none
depends-on: JUCE 9 (merged)
blocked-by: none
next: owner listening check; items B, C, D add their tables in src/presets/
updated: 2026-12-28
notes: MainComponent.h edits are limited to the preset path (another session is fixing the plugin unsaved marker there).
