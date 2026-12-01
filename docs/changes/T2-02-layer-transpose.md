roadmap-id: T2-02
roadmap: each instrument layer can also be transposed by -24 to +24 semitones, for example a pad an octave above the instrument (format 45, Windows listening pending)
checklist-id: RACK-01
checklist: Layer transpose (format 45): a layer plays each note `transpose` semitones away; its key and velocity ranges apply to the key played, note-ons and note-offs move together, and a note shifted past 0 or 127 is skipped both times. Set in Layer keys... and by AddInstrumentLayer/SetInstrumentLayer (optional transpose); saved only when not 0. PluginRuntimeTests, CommandEngineTests and PluginPanelTests cover it; not listened to in the app.
