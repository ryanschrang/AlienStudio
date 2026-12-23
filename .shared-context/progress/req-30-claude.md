id: REQ-30
title: DAWproject import and export, with the shared foreign-project import layer
agent: claude
branch: claude/req-30-dawproject
status: in-progress
pr: 1054
cloud-agent: 
files: src/Foreign*.h, src/DawProject*.h, src/PluginStateConvert.h, src/ProjectController.{h,cpp}, src/MainComponent.h, src/PluginHost.h, src/ClapHost.h, src/ApplicationToolbar.h, src/UiLocale.h, CMakeLists.txt, tests/
format-bump: none
depends-on: none
blocked-by: none
next: Windows CI, then review; no file from another DAW tried yet
updated: 2026-12-23T00:00:00Z
notes: IMPORT-ALS and IMPORT-FLP will stack on this branch.
