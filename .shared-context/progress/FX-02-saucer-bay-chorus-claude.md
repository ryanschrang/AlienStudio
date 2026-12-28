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
next: none; merged as pull request 1143 (merge commit c3f7c1df). Checked on the shared PC on 2026-12-27 from a Release build of main 0d6cd4f3 made through tools/agent_build.sh: StockEffectsTests and LocalisationTests pass, all 15 saved pictures were looked at, and the face was tried by hand in the running app. No fault found in the code. One thing differs from the pull request's test steps: the craft keep circling while playback is stopped, because the app keeps running a track's effects then; they wait only while the effect is switched off. Nobody has compared the sound by ear
updated: 2026-12-27T20:50:00-05:00
notes: the Chorus only. Phaser and Flanger are to share this look later, each in its own pull request. Built and tested with GCC in the cloud session's container; it does not use the shared PC's build queue or build-test/current (untouched). Left out of the picture: the Delay, Feedback, Voices and Spread knobs and the third craft, which the Chorus does not have. The whole app does not compile with GCC at main (src/coordinators/PluginLibraryCoordinator.h:37), so the window was seen only in the tests' pictures.
