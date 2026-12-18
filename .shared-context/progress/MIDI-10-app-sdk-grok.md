id: MIDI-10
title: Windows MIDI Services App SDK endpoint open (PARITY-41 residual)
agent: grok
branch: cursor/midi10-app-sdk-endpoint-5544
status: in-review
pr: https://github.com/ryanschrang/AlienStudio/pull/880
cloud-agent: bc-7a069dab-7479-5679-a636-9af960645544
files: src/Midi2UmpInput.h, src/WindowsMidiServicesAppSdk.h, tests/Midi2UmpInputTests.cpp, CMakeLists.txt, docs/changes/MIDI-10-app-sdk-endpoint.md, docs/status-updates/MIDI-10.md, docs/status-updates/PARITY-41.md, .shared-context/progress/MIDI-10-app-sdk-grok.md, .shared-context/locks/MIDI-10-app-sdk.md
format-bump: none
depends-on: Midi2UmpInput.h (#868)
blocked-by: none
next: human review/merge
updated: 2026-12-18T03:58:00-05:00
notes: Windows Debug CI green on 40bbf562; mergeable_state clean; no review comments. Ready for human review/merge. Hardware listening and ALIEN_WINDOWS_MIDI_SERVICES=ON not verified.
