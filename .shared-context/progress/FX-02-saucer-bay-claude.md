id: FX-02
title: Saucer Bay, the Field Station skin for Alien Filter
agent: claude
branch: claude/fx-saucer-bay-filter-skin-1f0417
status: released
pr: 1140
cloud-agent: 
files: src/SaucerBaySkin.h, src/StockEffectEditors.h (new SaucerBayScope and SaucerBayEditor, FilterCurve::plot, and the Filter's line in makeEditor), src/FieldStation.h (paintWords takes the wording under the maker's name), src/UiLocale.h (new ids for the skin's words), tests/StockEffectsTests.cpp, docs/manual/04-interface.md, docs/changes/FX-saucer-bay-skin.md
format-bump: none
depends-on: none
blocked-by: none
next: none; merged as pull request 1140 (merge commit 7e5317e2). Tried by hand in the running app on 2026-12-27 at about 06:00, after the merge, by the session that built it (its notes: Release build of 846d9919, Midnight theme)
updated: 2026-12-27T20:50:00-05:00
notes: the Filter only. The Auto Filter is to share this look later, in its own pull request.
