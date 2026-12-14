id: FX-05
title: Auto Filter stock effect
agent: grok
branch: cursor/fx-05-auto-filter-20eb
status: in-progress
pr:
cloud-agent: bc-d0d5b722-5eb6-52a1-9a57-c5196e4620eb
files: src/StockDsp.h, src/StockEffects.h, src/StockEffectEditors.h, tests/StockDspTests.cpp, tests/StockEffectsTests.cpp, docs/changes/FX-05-auto-filter.md, .shared-context/progress/FX-05-grok.md
format-bump: none
depends-on: FX-04 (#785)
blocked-by: stacked on FX-04; rebase if FX-03 (#782) merges ahead of the stack
next: implement Auto Filter DSP + effect + editor + tests; stacked PR on #785
updated: 2026-12-14T03:38:00Z
notes: Highest-value next T2-02 slice (Ableton Auto Filter). Does not reopen FX-04 scope. Append after vinyl as catalog[22].
