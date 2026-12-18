id: T2-02
title: Grain Delay stock effect
agent: grok
branch: cursor/t2-02-grain-delay-e657
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/882
cloud-agent: bc-7f00e0f7-28f2-54ba-ac0e-1fa91310e657
files: src/StockDsp.h, src/StockEffects.h, src/StockEffectEditors.h, tests/StockDspTests.cpp, tests/StockEffectsTests.cpp, docs/changes/T2-02-grain-delay.md, docs/status-updates/T2-02.md, .shared-context/progress/T2-02-grain-delay-grok.md, .shared-context/locks/T2-02-grain-delay.md
format-bump: none
depends-on: PR #879 Beat Repeat (stacked)
blocked-by: none
next: wait Windows Debug CI; restack if #879 moves
updated: 2026-12-18T08:15:00Z
notes: Hard claim PR #882 stacked on #879. Catalog graindelay index 28 (size 29). Local StockDspTests PASS. Out of scope: SF2, full Live Grain Delay parity.
