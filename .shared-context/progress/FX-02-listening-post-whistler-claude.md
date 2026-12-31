id: FX-02
title: Listening Post, the Field Station skin for Alien Whistler
agent: claude
branch: claude/zen-hawking-b43wtf
status: in-progress
pr: 
cloud-agent: cloud session (Linux container, not the shared PC)
files: src/ListeningPostSkin.h (new), src/StockEffectEditors.h (new ListeningPostEditor and Whistler's line in makeEditor), src/devices/Whistler.h (the sounding pitch readable from the window; no change to the sound), src/UiLocale.h (new ids for the skin's words), tests/WhistlerSkinChecks.h (new), tests/StockDevicesTests.cpp, docs/manual/13-plugins.md, docs/REMAINING_WORK.md, docs/changes/FX-02-listening-post-whistler-skin.md
format-bump: none
depends-on: none
blocked-by: none
next: tests first, then the skin
updated: 2026-12-31T18:30:00-05:00
notes: design approved by the user on 2026-12-31 (design board "Whistler skin design", one artboard 1200 x 720)
