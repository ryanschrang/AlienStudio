id: HELP-DOCS
title: Help menu opens the User Manual and What's New PDFs; Windows builds ship them
agent: claude
branch: claude/project-thread-m3fwyw
status: in-review
pr: #910
cloud-agent: 
files: src/HelpDocuments.h, src/ApplicationToolbar.h, src/UiLocale.h, src/MainComponent.h, CMakeLists.txt, packaging/windows/AlienStudio.iss, .github/workflows/windows-build.yml, .github/workflows/windows-ci.yml, .github/workflows/windows-nightly.yml, tests/HelpDocumentsTests.cpp, tests/ApplicationToolbarTests.h
format-bump: none
depends-on: PR #908 adds docs/Alien_Studio_User_Manual.pdf and docs/Alien_Studio_README.pdf (not touched here)
blocked-by: none
next: Windows check that Help opens both PDFs from an installed nightly
updated: 2026-12-18T21:05:00Z
notes: until #908 merges, builds skip the copy and Help opens the PDFs on GitHub
