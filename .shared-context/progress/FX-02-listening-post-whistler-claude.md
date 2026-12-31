id: FX-02
title: Listening Post, the Field Station skin for Alien Whistler
agent: claude
branch: claude/zen-hawking-b43wtf
status: in-progress
pr: 1289
cloud-agent: cloud session (Linux container, not the shared PC)
files: src/ListeningPostSkin.h (new), src/StockEffectEditors.h (new ListeningPostEditor and Whistler's line in makeEditor), src/devices/Whistler.h (the sounding pitch readable from the window; no change to the sound), src/UiLocale.h (new ids for the skin's words), tests/WhistlerSkinChecks.h (new), tests/StockDevicesTests.cpp, docs/manual/04-interface.md, docs/manual/13-plugins.md, docs/REMAINING_WORK.md, docs/changes/FX-02-listening-post-whistler-skin.md
format-bump: none
depends-on: none
blocked-by: none
next: GitHub's Debug build, change-notes and UI-literals checks; then ready for review
updated: 2026-12-31T19:20:00-05:00
notes: design approved by the user on 2026-12-31 (design board "Whistler skin design", one artboard 1200 x 720); built from the board, which was read. Preset name and the board's white now-dot left out; a small Colour wave added. Built and tested with GCC on Linux in the cloud session only; not run in the app (the shared PC is not reachable from this session), nobody listened.
