id: MIDI-10
agent: grok
paths: src/Midi2UmpOutput.h, src/MidiOutputPanel.h, src/MidiOutputDeviceManager.h, tests/Midi2UmpOutputTests.cpp, tests/MidiOutputPanelTests.h
intent: wire Midi2UmpOutput encoder/backend into MIDI Out panel (UMP-capable or MIDI 2.0 opt-in; MIDI 1.0 fallback; refuse without UMP backend)
expires: 2026-12-25T09:14:22-05:00
updated: 2026-12-18T09:14:22-05:00
pr: https://github.com/ryanschrang/AlienStudio/pull/894
cloud-agent: bc-1167f3df-a2a0-58e3-9ef8-f0a92451225e
notes: advisory only; stale locks expected; do not touch OSC clock sync or audio groove extract paths; hard claim is #894
