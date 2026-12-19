id: PARITY-29
title: Extract groove from audio into Groove Pool
agent: grok
branch: cursor/parity-29-audio-groove-extract-8fe4
status: released
pr: https://github.com/ryanschrang/AlienStudio/pull/893
cloud-agent: bc-0bbce4ff-5700-5af5-a0f5-87d575f48fe4
files: src/AudioGrooveExtract.h, src/PianoRollEditor.h, src/SessionView.h, src/TimelineView.h, src/MainComponent.h, src/UiPhrases.h, tests/AudioGrooveExtractTests.cpp, CMakeLists.txt, docs/changes/, docs/status-updates/, .shared-context/
format-bump: none
depends-on: none
blocked-by: none
next: none — merged; grooves on audio regions (warp markers) and full audio humanize remain follow-ups
updated: 2026-12-18T11:11:51-05:00
notes: Merged as #893. Audio onset→Template extract, Session/Song menus, AudioGrooveExtractTests landed. Soft-claim lock removed in this docs-only PR.
