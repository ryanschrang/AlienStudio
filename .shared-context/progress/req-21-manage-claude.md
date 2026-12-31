id: REQ-21
title: Rename and delete saved Plug Studio devices
agent: claude
branch: claude/req-21-manage-devices
status: in progress
files: src/PlugStudioModel.h, src/PlugStudioView.h, tests/PlugStudioTests.h, tests/PlugStudioViewTests.h
format-bump: none
blocked-by: PR 1199 (same files; this branch is stacked on it)
next: local tests, then ready on green CI
notes: a deleted device goes to the recycle bin; racks that hold its effects are not touched.
