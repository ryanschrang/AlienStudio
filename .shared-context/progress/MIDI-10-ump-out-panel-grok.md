id: MIDI-10
title: Wire Midi2UmpOutput into MIDI Out panel (PARITY-41 residual)
agent: grok
branch: cursor/midi10-ump-out-panel-225e
status: released
pr: https://github.com/ryanschrang/AlienStudio/pull/894
cloud-agent: bc-1167f3df-a2a0-58e3-9ef8-f0a92451225e
files: src/Midi2UmpOutput.h, src/MidiOutputPanel.h, src/MidiOutputDeviceManager.h, tests/Midi2UmpOutputTests.cpp, tests/MidiOutputPanelTests.h, docs/changes/MIDI-10-ump-out-panel.md, docs/status-updates/MIDI-10.md, docs/status-updates/PARITY-41.md, .shared-context/progress/MIDI-10-ump-out-panel-grok.md, .shared-context/locks/MIDI-10-ump-out-panel.md
format-bump: none
depends-on: Midi2UmpOutput.h (#886)
blocked-by: none
next: none — merged; App SDK output open, MIDI-CI, SysEx-over-UMP librarian, high-res plugin delivery remain follow-ups
updated: 2026-12-18T10:09:05-05:00
notes: Merged as #894. UMP Out panel wiring + fixture pipe round-trip landed; PARITY-41 / MIDI-10 stay part until remaining residuals.
