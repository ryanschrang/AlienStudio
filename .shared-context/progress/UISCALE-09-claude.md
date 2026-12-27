id: UISCALE-09
title: Usable layouts at the minimum window (mixer, plug-ins, song toolbar)
agent: claude
branch: claude/uiscale-09-min-window-layout-2f21e7
status: active
pr: the draft pull request titled "UISCALE-09: usable mixer, plug-in and song layouts at the minimum window"
cloud-agent: 
files: src/TrackMixerPanel.h (MixerChannelStrip::resized), src/PluginPanel.h (resized), src/TimelineView.h (toolbar lines of the view's resized only, no menus), src/LayoutBreakpoints.h (new constants), tests/WorkspaceLayoutTests.cpp (known-issue list), docs/changes (one note)
format-bump: none
depends-on: UISCALE-06 (merged)
blocked-by: none
next: fix the six "from 100%" known issues, remove their lines from the test
updated: 2026-12-26T22:00:00-05:00
notes: UISCALE-10 edits src/TimelineView.h and src/AppCommands.h, UISCALE-11 edits src/PianoRollEditor.h and src/UiLocale.h; this work touches only the toolbar layout lines of TimelineView.h.
