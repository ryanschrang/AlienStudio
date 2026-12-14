id: C9
title: Splice-style sample discovery first slice
agent: grok
branch: cursor/c9-splice-discovery-2ab5
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/805
cloud-agent: bc-54104c91-3b64-5057-849d-0d37d7a42ab5
files: src/SpliceDiscovery.h, src/SampleBrowser.h, src/ShellPanels.h, tests/SpliceDiscoveryTests.cpp, tests/fixtures/splice/describe_a_sound_ok.json, tests/SampleBrowserTests.h, CMakeLists.txt, docs/changes/C9-splice-discovery.md, docs/status-updates/BROWSE-01.md
format-bump: none
depends-on: none
blocked-by: none
next: wait for Windows CI on #805; OAuth/HTTP download remain S2–S4
updated: 2026-12-14T12:32:00-05:00
notes: Local sample tags already on main; this slice is Splice residual (API-ready offline browse). No CURL/OAuth in this PR. Hard claim is open PR #805.
