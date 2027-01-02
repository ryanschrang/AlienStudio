id: MIDI-10
title: MIDI 2.0 in shipped builds through Windows MIDI Services
agent: claude
branch: claude/midi-10-windows-midi-services
status: in-progress
pr: 1258
cloud-agent:
files: src/Midi2*.h, src/WindowsMidiServices*.h, src/MidiInputPanel.h, src/MidiOutputPanel.h, src/MidiOutputDeviceManager.h, tests/Midi2*.cpp, CMakeLists.txt, packaging/windows, docs/changes/MIDI-10-windows-midi-services.md, docs/status-updates/MIDI-10.md
format-bump: none
depends-on: none
blocked-by: none (owner approved the preview package and go-live terms, 2026-12-30)
next: green CI and installer check; MIDI-CI (juce_midi_ci); per-note controllers (needs engine expression)
updated: 2026-12-30T12:00:00-05:00
notes: Windows 11 25H2+ has the MIDI service; the API DLL is not in Windows yet, so it must ship beside the exe.
