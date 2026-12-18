id: T2-02
title: Beat Repeat stock effect
agent: grok
branch: cursor/t2-02-beat-repeat-a243
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/879
cloud-agent: bc-1d20b66b-9d67-5f81-97d3-a8fc85e6a243
files: src/StockDsp.h, src/StockEffects.h, src/StockEffectEditors.h, tests/StockDspTests.cpp, tests/StockEffectsTests.cpp, docs/changes/T2-02-beat-repeat.md, docs/status-updates/T2-02.md, .shared-context/progress/T2-02-beat-repeat-grok.md, .shared-context/locks/T2-02-beat-repeat.md
format-bump: none
depends-on: none
blocked-by: none
next: await CI (Windows listening still not verified)
updated: 2026-12-18T07:10:00Z
notes: PR #879 open. Local Linux StockDspTests + StockEffectsTests PASS. Catalog append beatrepeat (index 27; size 28). No format bump. Soft-release #875 is docs-only. Grain Delay / SF2 deferred.
