id: C6
title: First localisation slice (menus + appearance)
agent: grok
branch: cursor/c6-localisation-first-slice-c34d
status: review
pr: https://github.com/ryanschrang/AlienStudio/pull/804
cloud-agent: bc-c750ca7c-6c26-5ec9-b855-7c541359c34d
files: src/UiLocale.h, src/AppearancePrefs.h, src/AppearancePanel.h, src/ApplicationToolbar.h, src/Keymap.h, src/MainComponent.h, src/Main.cpp, tests/LocalisationTests.cpp, CMakeLists.txt, docs/changes/C6-localisation.md
format-bump: none
depends-on: none
blocked-by: none
next: wait for CI after rebase onto main (post-#799 B7 merge)
updated: 2026-12-14T13:33:00-05:00
notes: Rebased onto origin/main after #799 merged; CMakeLists + MainComponent.h auto-merged cleanly (LocalisationTests + sandbox wiring both present). Renamed Locale.h to UiLocale.h so Windows tests do not pick up CRT locale.h.

