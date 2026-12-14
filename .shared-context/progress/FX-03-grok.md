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
next: wait for Windows CI; fix if red
updated: 2026-12-13T22:45:00-05:00
notes: PR #782 ready for review. Local StockDspTests + SynthEngineTests passed. Follow-ups in plans/new-instruments-effects.plan.md and internal/fx-03-follow-up-devices.md.
