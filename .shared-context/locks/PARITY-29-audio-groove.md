id: PARITY-29
agent: grok
paths: src/AudioGrooveExtract.h, src/PianoRollEditor.h, src/SessionView.h, src/TimelineView.h, src/MainComponent.h, tests/ClipGrooveTests.h
intent: extract groove from Session/Song audio into Groove Pool (onset timing + velocity accents)
expires: 2026-12-20T09:13:47-05:00
updated: 2026-12-18T09:13:47-05:00
pr:
cloud-agent: bc-0bbce4ff-5700-5af5-a0f5-87d575f48fe4
notes: advisory only; stale locks expected; does not touch ExternalSync / MIDI Out UMP
