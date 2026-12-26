id: UISCALE-01
title: UI scaling audit, phase 1 quick wins
agent: claude
branch: claude/uiscale-01-phase1
status: released
pr: https://github.com/ryanschrang/AlienStudio/pull/1115
cloud-agent: 
files: src/CompactWorkspace.h, src/UiDialogs.h, src/MainComponent.h (dialog call sites, session tick), src/SessionView.h (tick split), src/PianoRollEditor.h (setPlayheadStep), src/StepNoteGrid.h (setPlayhead), tools/check_ui_literals.py, tools/ui_literal_baseline.json, .github/workflows/ui-literals.yml
format-bump: none
depends-on: none
blocked-by: none
next: none; merged in pull request 1115
updated: 2026-12-25T07:20:00-05:00
notes: no roadmap row; the ID is new. New code with a hard-coded colour or font size above a file's ceiling fails the UI literals check.
