id: REL-01
title: Real version numbers, 1.0.<build number>
agent: claude
branch: claude/rel-01-build-version
status: in-progress
pr: 1267
cloud-agent:
files: CMakeLists.txt, cmake/, resources/AlienVersion.rc.in, src/BuildInfo.*, src/Main.cpp, src/MainComponent.h (About only), src/dj/DjModule.cpp, src/PluginCheckMain.cpp, packaging/, tools/build_*installer.ps1, .github/workflows/
format-bump: none
depends-on: none
blocked-by: none
next: Windows build check and CI
updated: 2026-12-30T21:30:00-05:00
notes: version comes from cmake/AlienVersion.cmake (commit count); stable tags are now v1.0.N
