id: FX-02
title: Saucer Bay, the Field Station skin for Alien Chorus
agent: claude
branch: claude/charming-bohr-liy680
status: in-progress
pr: 1143
cloud-agent: cloud session (Linux container, not the shared PC)
files: src/SaucerBayChorusSkin.h (new), src/StockEffectEditors.h (new SaucerBayChorusEditor and the Chorus's line in makeEditor), src/StockDsp.h and src/StockEffects.h (the Chorus tells its window where its sweep is; no change to the sound), src/UiLocale.h (new ids for the skin's words), tests/StockEffectsTests.cpp, docs/manual/04-interface.md, docs/changes/FX-saucer-bay-chorus-skin.md
format-bump: none
depends-on: none
blocked-by: none
next: tests first, then the skin
updated: 2026-12-27T14:00:00Z
notes: the Chorus only. Phaser and Flanger are to share this look later, each in its own pull request. Built and tested with GCC in the cloud session's container; it does not use the shared PC's build queue or build-test/current.
