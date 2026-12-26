id: UISCALE-04
title: One translation system, Spanish kept
agent: claude
branch: claude/uiscale-04-one-locale-55d295
status: in-progress
pr: pending
cloud-agent: 
files: src/UiLocale.h, src/PianoRollEditor.h (text calls only), src/UiPhrases.h (deleted), tests/LocalisationTests.cpp, tests/PianoRollPitchViewTests.cpp, CMakeLists.txt (LocalisationTests link line)
format-bump: none
depends-on: none
blocked-by: none
next: build LocalisationTests, the Piano Roll tests and AlienStudio in Release at low load, then one push and the pull request
updated: 2026-12-25T13:30:00-05:00
notes: no roadmap row; the ID is from the 2026-12-25 UI audit. The Piano Roll's 141 wordings are ids in the UiLocale catalogue; nothing is translated by matching displayed text. PR 1120 also edits src/PianoRollEditor.h (accessibility); this branch touches only its text calls.
