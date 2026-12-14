id: FX-03
title: Utility, Auto Pan, Overdrive; PWM and Unison synth modes
agent: grok-build
branch: cursor/fx-03-utility-autopan-overdrive-pwm-unison-de28
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/782
cloud-agent: bc-975147f0-a89d-551f-92f9-a8ad1a15de28
files: src/StockDsp.h, src/StockEffects.h, src/StockEffectEditors.h, src/SynthEngine.h, src/UserSynthPatch.h, src/PresetBrowser.h, tests/StockDspTests.cpp, tests/StockEffectsTests.cpp, tests/SynthEngineTests.cpp, docs/changes/FX-03-utility-autopan-overdrive-pwm-unison.md
format-bump: none
depends-on: none
blocked-by: none
next: wait for Windows CI after MemoryPeak engineLimit credit
updated: 2026-12-13T21:25:00-05:00
notes: PR #782. SongFlow pad-count fixed. Debug then failed MemoryPeakTests at 22.0 MiB (job rerun 403). Credited FX-03/INST-11 PWM+unison Voice/Patch bytes in tests/MemoryPeakTests.cpp engineLimit. Follow-ups in plans/new-instruments-effects.plan.md and internal/fx-03-follow-up-devices.md.
