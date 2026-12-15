# PARITY-24 slice 1: project tempo range 20-999 BPM (whole numbers), Tap tempo and a nudge. Fractional BPM and tempo ramps are later slices.
roadmap-id: T1-01
roadmap: the project tempo and every Song tempo change now accept 20 to 999 BPM instead of 60 to 200 (PARITY-24 slice 1, whole BPM only; the tempo bar slider, the ruler tempo prompt, Command Engine SetTempo/SetTempoChange and the project load check all use the one range in `timeline::minTempo/maxTempo`; no format change, so an older build refuses a project saved below 60 or above 200 BPM; Windows listening pending)
