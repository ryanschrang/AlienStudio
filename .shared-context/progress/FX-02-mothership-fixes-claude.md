id: FX-02
title: Mothership fixes: window position and dragging from the number
agent: claude
branch: claude/fx-mothership-fixes
status: in-progress
pr: 1124
cloud-agent: 
files: src/PresetBrowser.h (showPatchEditor), src/WindowChrome.h, src/FieldStationSynth.h (one line in CoreLook), tests/SynthSkinTests.h
format-bump: none
depends-on: none
blocked-by: none
next: failing tests, then the two fixes
updated: 2026-12-26T00:05:00-05:00
notes: the shared parts keep their interface; Crop Circle is adding a page switch to Desk on claude/fx-synth-page-switch
