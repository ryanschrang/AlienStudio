id: PARITY-35
title: Turnkey stem separation with Spleeter 4-stem
agent: claude
branch: claude/parity-35-spleeter
status: in-progress
pr:
cloud-agent:
files: src/Stem*.h, src/OnnxStem*, src/MainComponent.h, src/TimelineView.h, src/UiLocale.h, src/AppCommands.h, CMakeLists.txt, packaging/windows, .github/workflows, tests/StemSeparationTests.h
format-bump: none
depends-on: none
blocked-by: none
next: STFT and mask code, model download, clip menu, runtime packaging
updated: 2027-01-01T20:00:00-06:00
notes: Owner chose Spleeter over HT-Demucs on 2027-01-01 (the HT-Demucs weights have no clear licence). Shares menu-count tests with PRs 1308 and 1309.
