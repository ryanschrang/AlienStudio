id: MIDI-10
title: MIDI 2.0 in shipped builds through Windows MIDI Services
agent: claude
branch: claude/midi-10-windows-midi-services
status: in-progress
pr:
cloud-agent:
files: src/Midi2*.h, src/WindowsMidiServices*.h, src/MidiInputPanel.h, src/MidiOutputPanel.h, src/MidiOutputDeviceManager.h, tests/Midi2*.cpp, CMakeLists.txt, packaging/windows, docs/changes/MIDI-10-windows-midi-services.md, docs/status-updates/MIDI-10.md
format-bump: none
depends-on: none
blocked-by: owner OK to download Windows.Devices.Midi2 NuGet package before the SDK is linked
next: output through the SDK seam, input arrival times, device selection, MIDI-CI, SysEx, per-note controllers (all testable with stubs)
updated: 2026-12-30T12:00:00-05:00
notes: Windows 11 25H2+ has the MIDI service; the API DLL is not in Windows yet, so it must ship beside the exe.
