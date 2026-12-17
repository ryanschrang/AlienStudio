roadmap-id: T1-06
roadmap: Piano Roll controller lanes (CC and pitch bend) now play in Session and Song playback; they were saved and exported but never sent. A seek takes the values playing there would have left, and stopping centres the bend and lifts the modulation wheel and sustain pedal. ToneEngineTests and PianoRollSequenceTests pass; not heard with a plug-in or hardware.
checklist-id: T1-06
checklist: Controller lanes play: to the track's plug-in instrument and hardware MIDI output, and pitch bend, modulation and slide on the built-in synth. Channel pressure and program change lanes are not built; a sustain pedal does nothing on the built-in synth (Windows listening pending).
