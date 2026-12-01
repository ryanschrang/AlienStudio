roadmap-id: T2-02
roadmap: each instrument layer also has a velocity range, so layers can split a track by how hard it is played (format 45, Windows listening pending)
checklist-id: RACK-01
checklist: Layer velocity ranges (format 45): a layer plays only note-ons struck from its lowest to its highest velocity (1 to 127); its note-offs still pass, so nothing is left held. Set with keys and level in Layer keys... and by AddInstrumentLayer/SetInstrumentLayer (velocityLow, velocityHigh, optional); saved only when narrower than 1 to 127, refused in older projects. PluginRuntimeTests, CommandEngineTests and PluginPanelTests cover it; not listened to in the app.
