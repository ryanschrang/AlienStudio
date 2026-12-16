roadmap-id: T2-05
roadmap: MIDI Learn can map a CC to the Session crossfader (no format change, Windows live checks pending)
checklist-id: LIVE-05
checklist: Session MIDI map offers Session crossfader as a continuous Learn target (controller kind crossfader): absolute and relative CCs move the live blend from A to B (0/64/127 like pan), outside Undo, and refuse note sources. MapController/ClearControllerMapping, ControlSurfaceTests and SessionViewTests cover the chooser, command and dispatcher; hardware listening pending. Project persistence of the position remains the separate crossfader-persist pull request.
