roadmap-id: T2-03
roadmap: a Master spectrum on Master FX: 1/6-octave bands from 20 Hz to 20 kHz of what the Master output plays (the mix or the reference), from an FFT on the interface thread (no format change, Windows check pending)
checklist-id: FINISH-02
checklist: Master spectrum (T2-03): the engine writes the Master output into a fixed ring; the interface takes the latest 4096 samples, Hann-windowed, through an FFT of its own and draws 1/6-octave bands (a full-scale sine reads 0 dB) on a log-frequency axis, rising at once and falling 1.5 dB a frame. ToneEngineTests cover band levels, two tones, silence, low bands, the tap's order and no allocation, and the engine feed; PluginPanelTests the view on Master FX only; not looked at in the app.
