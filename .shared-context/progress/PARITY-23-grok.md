id: PARITY-23
title: Live hint readings and preset/plugin command palette
agent: grok
branch: cursor/parity-23-live-hint-palette-b141
status: review
pr: https://github.com/ryanschrang/AlienStudio/pull/729
cloud-agent: 
files: src/HintBar.h, src/PaletteCatalog.h, src/MainComponent.h, tests/HintBarTests.cpp, tests/PaletteCatalogTests.cpp, CMakeLists.txt, docs/changes/PARITY-23-live-hints-and-catalog.md
format-bump: none
depends-on: none
blocked-by: none
next: wait for CI
updated: 2026-12-10T01:40:00-05:00
notes: Extends the merged palette. Menu actions stay. Presets and plugins are extra rows. PARITY-13 also edits MainComponent.h.
