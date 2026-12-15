id: T2-05
title: Dual A/B probabilistic scene follow actions
agent: antigravity
branch: antigravity/t2-05-dual-scene-follow-actions
status: review
pr: https://github.com/ryanschrang/AlienStudio/pull/812
files: src/SceneFollow.h, src/SceneCommands.h, src/CommandEngine.h, src/CommandEngine.cpp, src/CommandScript.cpp, src/ProjectController.cpp, src/SessionProject.h, src/SessionProject.cpp, src/SessionView.h, tests/SceneFollowTests.h, tests/SessionViewTests.cpp, docs/changes/T2-05-dual-scene-follow-actions.md, docs/status-updates/T2-05.md
format-bump: 102
depends-on: none
blocked-by: none
next: await Windows CI and live performance verification
updated: 2026-12-14T18:36:00-05:00
notes: Closes the remaining T2-05 code gap listed in docs/status-updates/T2-05.md. Linux CommandEngineTests and SessionViewTests passed.
