id: PARITY-16
title: Real-time pitch-preserving Song warp
agent: codex
branch: codex/realtime-pitch-preserving-warp
status: review
pr: https://github.com/ryanschrang/AlienStudio/pull/918
files: docs only
format-bump: none
depends-on: merged WARP-04 PR 921
blocked-by: none
next: merge the reconciled status note
notes: Live Stretch shipped in #921 (format 128), whose full Windows Debug CI passed. #925 reconciles the duplicate implementation and #923 fixed the script key. The source, tests and CMake configuration are identical to current main. The earlier WSOLA timing measurements do not apply to the merged Signalsmith mode. Streamed source and full-Song device/listening checks remain open.
