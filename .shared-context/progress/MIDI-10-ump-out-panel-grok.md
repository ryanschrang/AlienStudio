id: MIDI-10
title: Wire Midi2UmpOutput into MIDI Out panel (PARITY-41 residual)
agent: grok
branch: cursor/midi10-ump-out-panel-225e
status: in-progress
pr: https://github.com/ryanschrang/AlienStudio/pull/894
cloud-agent: bc-1167f3df-a2a0-58e3-9ef8-f0a92451225e
files: src/Midi2UmpOutput.h, src/MidiOutputPanel.h, src/MidiOutputDeviceManager.h, tests/Midi2UmpOutputTests.cpp, tests/MidiOutputPanelTests.h, docs/changes/MIDI-10-ump-out-panel.md, docs/status-updates/MIDI-10.md, docs/status-updates/PARITY-41.md, .shared-context/progress/MIDI-10-ump-out-panel-grok.md, .shared-context/locks/MIDI-10-ump-out-panel.md
format-bump: none
depends-on: Midi2UmpOutput.h (#886)
blocked-by: none
next: wait for Windows CI green on #894
updated: 2026-12-18T09:28:00-05:00
notes: Hard claim #894. HybridMidiOutputBackend + drainPipeToUmp wired; Midi2UmpOutputTests pipe round-trip green locally; panel lists UMP endpoints / MIDI 2 opt-in / refuse tooltip. Sibling OSC clock (ALI-47) and audio groove extract (ALI-49) untouched. Out of slice — MIDI-CI, SysEx-over-UMP librarian, high-res per-note to plugins, App SDK output endpoint.
