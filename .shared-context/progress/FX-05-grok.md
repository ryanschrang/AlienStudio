id: FX-05
title: Auto Filter stock effect
agent: grok
branch: cursor/fx-05-auto-filter-20eb
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/786
cloud-agent: bc-d0d5b722-5eb6-52a1-9a57-c5196e4620eb
files: src/StockDsp.h, src/StockEffects.h, src/StockEffectEditors.h, tests/StockDspTests.cpp, tests/StockEffectsTests.cpp, docs/changes/FX-05-auto-filter.md, .shared-context/progress/FX-05-grok.md, .shared-context/locks/FX-05-auto-filter.md
format-bump: none
depends-on: FX-04 (#785)
blocked-by: stacked on FX-04; rebase if FX-03 (#782) merges ahead of the stack
next: wait for FX-04 CI/merge; restack if FX-04 head moves; then ready for review after parent greens
updated: 2026-12-14T04:17:00Z
notes: Shipped Alien Auto Filter stacked on #785. Local Linux StockDspTests + StockEffectsTests PASS. Catalog size 23 (catalog[22]=autofilter). CI on head 9bfec6f: all 3 checks success; mergeable_state clean vs FX-04 base.
