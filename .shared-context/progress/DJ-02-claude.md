id: DJ-02
title: DJ two-deck core (streaming decks, keylock, crossfader, master and headphone cue)
agent: claude
branch: claude/dj-02-two-deck-core
status: in-progress
pr: 
cloud-agent: 
files: src/DjModuleAbi.h, src/dj/, src/DjModulePanel.h, src/DjHostAudio.h, src/MainComponent.h, tests/Dj*Tests.cpp, CMakeLists.txt, docs/DJ_MODULE.md
format-bump: none
depends-on: DJ-01 (PR 958, not merged yet; this branch is stacked on it)
blocked-by: none
next: ABI v2 (render + command queue + state snapshot), then deck engine with tests
updated: 2026-12-20T15:00:00-05:00
notes: Audio callback stays in the app and calls into the module; module is JUCE-free.

## Update
- Engine, ABI v2, host audio, decoder and deck window written; DjEngineTests and DjModuleLoaderTests pass (Debug). Release app builds and starts with the module loaded.
- Not verified: listening, headphone cue on hardware, window look, dropouts at 64/128/256.
- Next: DJ-03 analysis and sync.
