id: PARITY-03
title: REX/REX2 import first slice
agent: grok
branch: cursor/parity-03-rex-import-7496
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/885
cloud-agent: bc-e4d345c9-6f7e-599f-b784-02efc5977496
files: src/RexImport.h, src/RexAudioFormat.h, src/AudioImportFormats.h, src/AudioClipImport.h, src/SessionAudioClip.h, tests/RexImportTests.cpp, tests/AudioClipImportTests.cpp, CMakeLists.txt, docs/AUDIO_REX.md, docs/changes/PARITY-03-rex-import.md, docs/status-updates/PARITY-03.md, THIRD_PARTY_NOTICES.md, .shared-context/progress/PARITY-03-grok.md, .shared-context/locks/PARITY-03-rex-import.md
format-bump: none
depends-on: none
blocked-by: none
next: CI green; Windows listening not in slice
updated: 2026-12-18T03:05:00-05:00
notes: REX1 + open uncompressed RX2 fixture import; proprietary RX2/.rcy refused; RexImportTests passed locally on Linux; Shared Library not bundled.

