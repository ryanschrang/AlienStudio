id: FX-04
title: Ring Mod, Soft Clipper, Vinyl stock effects
agent: grok
branch: cursor/fx-04-ringmod-softclip-vinyl-20eb
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/785
cloud-agent: bc-d0d5b722-5eb6-52a1-9a57-c5196e4620eb
files: src/StockDsp.h, src/StockEffects.h, src/StockEffectEditors.h, tests/StockDspTests.cpp, tests/StockEffectsTests.cpp, docs/changes/FX-04-ringmod-softclip-vinyl.md, .shared-context/progress/FX-04-grok.md, .shared-context/locks/FX-04-stock-devices.md
format-bump: none
depends-on: none
blocked-by: FX-03 open PR #782 (Utility/Auto Pan/Overdrive + PWM/Unison); do not duplicate those devices
next: wait for Windows CI; rebase catalog append order if FX-03 merges first; FX-05 (#786) stacked on this PR
updated: 2026-12-14T03:42:00Z
notes: Shipped Ring Modulator, Soft Clipper, Vinyl. Local Linux StockDspTests + StockEffectsTests PASS. Catalog size 22 (append after external). FX-05 Auto Filter stacked as #786.
