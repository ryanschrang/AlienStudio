id: FX-02
title: Saucer Bay, the Field Station skin for Alien Filter
agent: claude
branch: claude/fx-saucer-bay-filter-skin-1f0417
status: review
pr: 1140
cloud-agent: 
files: src/SaucerBaySkin.h, src/StockEffectEditors.h (new SaucerBayScope and SaucerBayEditor, FilterCurve::plot, and the Filter's line in makeEditor), src/FieldStation.h (paintWords takes the wording under the maker's name), src/UiLocale.h (new ids for the skin's words), tests/StockEffectsTests.cpp, docs/manual/04-interface.md, docs/changes/FX-saucer-bay-skin.md
format-bump: none
depends-on: none
blocked-by: none
next: review and merge (the starting session merges once GitHub's build is green). Not yet tried by hand in the running app: the request to control the app got no answer; see the pull request.
updated: 2026-12-27T04:50:00-05:00
notes: the Filter only. The Auto Filter is to share this look later, in its own pull request.
