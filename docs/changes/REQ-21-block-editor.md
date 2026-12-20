# REQ-21 slice 2 (part): per-block editor in Plug Studio

Each block on the Plug Studio canvas has an **Edit** button. It opens a small pop-up with one slider per automatable parameter of
that stock tool (up to 24). Moving a slider sets that parameter in the block's own state, so the device saves, reopens and inserts
into a rack with the setting. Each change is one studio Undo step. No project format change: the setting rides in the block's
existing `stateBase64`.

- `src/PlugStudioModel.h`: `Model::setParameter(block, parameterId, value)` (0 to 1 of the parameter's range). Refused for a bad
  block, parameter or value, and when the value is already set.
- `src/PlugStudioView.h`: the Edit button and `ParameterPanel` (a call-out of sliders).

Not in this part: Audition (needs the audio engine to run the canvas chain), drag and drop, the plugin-browser group, and the
one-rack-slot device (a format bump, held until a format number is free).

## Tests
`PlugStudioTests.h`: set a parameter, the state is kept and read back, setting the same value is refused, bad values, blocks and
parameters are refused, one studio Undo restores it, and a saved device reopens with the edited value.

## Not verified
The Edit pop-up was compiled, not opened in the app. Nothing was listened to.
