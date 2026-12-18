# Mixing and FX
## Routing and levels
![Mixer with track strips, return controls and Master.](screenshots/mixer.png)
Each track routes to Master, an available bus or an enabled hardware pair. Sends feed return racks. Add return or Add bus creates a strip within capacity. The release profile allows eight returns, eight buses and eight VCAs; a new project starts with four returns. VCAs scale assigned faders. Group buses feed Master.

Adjust levels and pan, use mute/solo for individual checks and restore the intended mix before export. Crossfader A/B assignments support live transitions. Open Routing to inspect the relationships.

## Show FX device dock
![Current-source FX dock component preview. Illustrative EQ and reverb cards expose mix, controls and editor actions.](screenshots/current-fx-dock.png)
The merged #896 adds Show FX, a collapsible device dock below the editor. It follows the selected Session track, or choose Master FX, a return or a bus. The horizontal cards display processing order and parallel membership.
1. Select the target rack and open Show FX.
2. Click + FX, choose a stock effect or scanned VST3.
3. Adjust host dry/wet Mix and exposed stock parameters. Use On/bypass to compare.
4. Click Editor for complete controls. Arrows move earlier/later; Remove deletes the effect.

The dock exposes two automatable stock parameters with live values. The effect list and rack commands are shared with the Plugins workspace; edits use the same rack state.

## Stock FX and macro processing
Use EQ for frequency balance, compression for dynamics, saturation for coloration, filter for tone, reverb for space, delay for repeats and limiter for controlling peaks. Recent stock additions include cabinet/amp, beat repeat and grain delay (#870/#879/#882). Use the current picker for the complete available set.

For shared reverb, add it to Return A, raise a track's send and balance the return against the track. Insert effects instead process the track directly. Order can change the sound; compare with bypass and equalized monitoring levels.

Rack macros link mapped device parameters. Recent #903 adds envelope follower Response curve and Threshold, with five curves from Square to Square root and thresholds Off, 5%, 10%, 25%, 50%. Choose a setting and compare modulation by ear. #855 adds linked-parameter work. Song automation controls supported parameters, sends and mixer values.
