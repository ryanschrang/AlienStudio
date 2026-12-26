id: UISCALE-08
title: Split MainComponent.h into a thin shell plus per-feature coordinators
agent: claude
branch: claude/reverent-kirch-b6482d
status: in-progress
pr: 
cloud-agent: 
files: src/MainComponent.h, src/coordinators/*.h (new), tests/*CoordinatorTests.cpp (new), CMakeLists.txt (test targets)
format-bump: none
depends-on: UISCALE-05 (PR 1127), UISCALE-07 (PR 1128), both merged
blocked-by: none
next: read MainComponent.h, group by feature, extract coordinators one per commit
updated: 2026-12-26T12:30:00-05:00
notes: no roadmap row; UI audit finding P0 "MainComponent.h size". Behaviour, shortcuts and file formats unchanged.
