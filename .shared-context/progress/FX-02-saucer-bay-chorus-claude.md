id: FX-02
title: Saucer Bay, the Field Station skin for Alien Chorus
agent: claude
branch: claude/charming-bohr-liy680
status: released
pr: 1143
cloud-agent: cloud session (Linux container, not the shared PC)
files: src/SaucerBayChorusSkin.h (new), src/StockEffectEditors.h (new SaucerBayChorusEditor and the Chorus's line in makeEditor), src/StockDsp.h and src/StockEffects.h (the Chorus tells its window where its sweep is; no change to the sound), src/UiLocale.h (new ids for the skin's words), src/FieldStation.h (station::capitals, so accented Spanish letters are raised too), tests/StockEffectsTests.cpp, docs/manual/04-interface.md, docs/changes/FX-saucer-bay-chorus-skin.md
format-bump: none
depends-on: none
blocked-by: none
next: none; merged as pull request 1143. Still owed on the shared PC: a build through tools/agent_build.sh and a try by hand in the running app; the cloud session could not reach the PC
updated: 2026-12-28T00:00:00Z
notes: the Chorus only. Phaser and Flanger are to share this look later, each in its own pull request. Built and tested with GCC in the cloud session's container; it does not use the shared PC's build queue or build-test/current (untouched). Left out of the picture: the Delay, Feedback, Voices and Spread knobs and the third craft, which the Chorus does not have. The whole app does not compile with GCC at main (src/coordinators/PluginLibraryCoordinator.h:37), so the window was seen only in the tests' pictures.
