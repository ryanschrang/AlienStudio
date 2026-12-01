roadmap-id: T2-03
roadmap: the Master spectrum also draws the mix's running average and the reference's average spectrum at its playback level, to compare tonal balance (no format change, Windows check pending)
checklist-id: FINISH-02
checklist: Tonal balance (T2-03): a reference's average spectrum is measured once when it loads (power-averaged 4096-sample windows, half a window apart) and drawn dashed, shifted by its matching gain; the mix's average builds from the live spectrum while the mix plays and is not silent, and restarts with the loudness Reset. ToneEngineTests cover power averaging, a recording's average, short recordings and the shift; PluginPanelTests the view; not looked at in the app.
