id: INST-08
title: Translate the synth and MIDI effect preset names (item H of docs/FACTORY_PRESETS_PLAN.md)
agent: claude
branch: claude/inst-08-translate-names
status: ready
pr: 1226
cloud-agent:
files: src/presets/PresetNames.h, src/UiLocale.h, the views that show preset names, tests/LocalisationTests.cpp
format-bump: none
depends-on: INST-08 item A (merged)
blocked-by: none
next: item I (drum kits), which also adds strings to UiLocale.h
updated: 2026-12-29
notes: display only; the English name stays the stored key.
