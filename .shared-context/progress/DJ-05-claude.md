id: DJ-05
title: DJ effect slots (stock effects and hosted plugins on each deck, tempo-synced, fault-contained)
agent: claude
branch: claude/dj-05-effect-slots
status: in-progress
pr: 
cloud-agent: 
files: src/DjModuleAbi.h, src/DjModuleLoader.h, src/dj/DjEngine.h, src/DjModule*.h, src/DjFxChain.h, src/DjHostAudio.h, src/DjModulePanel.h, src/MainComponent.h, tests/DjFxChainTests.cpp, tests/DjEngineTests.cpp, CMakeLists.txt, docs/DJ_MODULE.md
format-bump: none
depends-on: DJ-04 (PR 970, not merged yet; this branch is stacked on it)
blocked-by: none
next: ABI v5 insert hook, host FX chain, slot UI
updated: 2026-12-20T20:00:00-05:00
notes: Effects run in the app (the module is JUCE-free) through an insert hook the module calls per deck after the channel strip. In-process only; no sandbox worker in this step.

## Update
- ABI v5 insert hook, DjFxChain (3 slots per deck, stock and in-process VST3, bypass, wet, tempo, fault parking), deck window slots; DjFxChainTests and the other Dj tests pass in Debug.
- Not verified: listening, hosted plugins on a real deck, the window look, a launch of the build.
