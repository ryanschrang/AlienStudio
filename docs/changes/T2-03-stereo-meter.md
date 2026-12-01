roadmap-id: T2-03
roadmap: a stereo row on Master FX showing correlation, width and balance of the Master output, flagging a mix that cancels in mono (no format change, Windows check pending)
checklist-id: FINISH-02
checklist: Master stereo meter (T2-03): over 300 ms windows the engine publishes the left/right correlation (+1 mono to -1 opposite), the width (side energy's share of mid plus side) and the balance in dB, from fixed sums in the callback; Master FX shows them and turns orange with "cancels in mono" below 0. ToneEngineTests cover mono, opposite, unrelated, unbalanced, one-sided and silent signals, no allocation and the engine feed; PluginPanelTests the row; not looked at in the app.
