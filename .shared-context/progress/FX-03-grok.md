id: FX-03
title: Utility, Auto Pan, Overdrive; PWM and Unison synth modes
agent: grok-build
branch: cursor/fx-03-utility-autopan-overdrive-pwm-unison-de28
status: ready
pr: https://github.com/ryanschrang/AlienStudio/pull/782
cloud-agent: bc-975147f0-a89d-551f-92f9-a8ad1a15de28
files: src/StockDsp.h, src/StockEffects.h, src/StockEffectEditors.h, src/SynthEngine.h, src/UserSynthPatch.h, src/PresetBrowser.h, tests/StockDspTests.cpp, tests/StockEffectsTests.cpp, tests/SynthEngineTests.cpp, tests/MemoryPeakTests.cpp, docs/changes/FX-03-utility-autopan-overdrive-pwm-unison.md
format-bump: none
depends-on: none
blocked-by: none
next: await merge (CI green, mergeable)
updated: 2026-12-13T23:52:00-05:00
notes: PR #782 ready. Windows Debug CI green on 312ca32 (MemoryPeak budget credit held). MERGEABLE/CLEAN. Follow-ups in plans/new-instruments-effects.plan.md and internal/fx-03-follow-up-devices.md.
