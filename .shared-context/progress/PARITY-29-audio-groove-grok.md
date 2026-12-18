id: PARITY-29
title: Extract groove from audio into Groove Pool
agent: grok
branch: cursor/parity-29-audio-groove-extract-8fe4
status: in-progress
pr:
cloud-agent: bc-0bbce4ff-5700-5af5-a0f5-87d575f48fe4
files: src/AudioGrooveExtract.h, src/PianoRollEditor.h, src/SessionView.h, src/TimelineView.h, src/MainComponent.h, src/UiPhrases.h, tests/AudioGrooveExtractTests.cpp, CMakeLists.txt, docs/changes/, docs/status-updates/, .shared-context/
format-bump: none
depends-on: none
blocked-by: none
next: push hard-claim PR; wait for Windows CI green
updated: 2026-12-18T09:25:00-05:00
notes: Audio onset→Template extract implemented; Session/Song menus; fixture WAV + refusal tests. Sibling OSC/UMP paths untouched. Out of slice: audio-region grooves / full audio humanize.
