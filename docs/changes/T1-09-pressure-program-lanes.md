roadmap-id: T1-09
roadmap: Clip controller lanes now hold channel pressure and program change as well as CC and pitch bend: drawn in the Piano Roll, played to the plug-in instrument and hardware MIDI output, and imported from and exported to .mid files (project format 114). PianoRollSequenceTests, SessionProjectTests, MidiClipExportTests and ToneEngineTests pass; not tried with hardware or a plug-in. SysEx in clips and MIDI 2.0 clip events are still not built.
checklist-id: T1-09
checklist: Channel pressure and program change lanes in MIDI clips; on the built-in synth only pressure does anything, and only while MPE is on (Windows and hardware checks pending).
