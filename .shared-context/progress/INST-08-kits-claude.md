id: INST-08
title: Drum kits from the Starter Pack (item I of docs/FACTORY_PRESETS_PLAN.md)
agent: claude
branch: claude/inst-08-drum-kits
status: ready
pr: 1235
cloud-agent:
files: src/DrumKits.h, src/DrumSamplerPanel.h, src/ProjectController.{h,cpp}, src/CommandEngine.cpp, src/UiLocale.h, tests
format-bump: none
depends-on: INST-08 item H (#1226, stacked for UiLocale.h)
blocked-by: none
next: nothing until audit waves 1 and 2 land (feature hold); item F not started
updated: 2026-12-29
notes: a kit is one command batch (LoadDrumSample / ClearDrumPad), so one Undo step.
