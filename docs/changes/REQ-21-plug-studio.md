# REQ-21 slice 1: Plug Studio

A window to build a personal effect from Alien Studio's stock tools, save it, and insert it into a rack.

## What changed
- `src/UserDevice.h`: the user device (name, colour, stock effects in series with their mix and bypass, eight macros). It is stored as `<name>.aliendevice` in `Documents/Alien Studio/User Devices` and read back with the same checks an FX rack preset gets (`rack_preset::fromJson`), then each effect's mix and label are restored. `insert` adds the effects to the end of the shown rack as fresh devices (so one device can go in twice) and maps its macros onto the rack's first free macro knobs, as one Undo step ("Insert user device") built from `InsertDevice`, `RenameRackMacro`, `MapRackMacro` and `SetRackMacro` through `batchWithPlugins`. No new command and no project format change.
- `src/PlugStudioModel.h`: the window's model: add a tool, move, bypass, mix, remove, name, colour, macros (map a parameter, name, value), Undo until Save, Save, Open, and the library list.
- `src/PlugStudioView.h`: the window. Stock tools on the left (searchable; double-click adds), the canvas of blocks in the middle (bypass, mix, move earlier and later, remove), the face on the right (name, colour, eight macros with a Map menu), and New, Open, Save, Undo and Insert along the bottom.
- `MainComponent.h`: the Plugins page's rack preset menu gains **Plug Studio...** and **Save rack as user device...** (opens the studio with the shown rack's effects and macros on the canvas).

## Limits
- A device holds Alien Studio's own effects only: a third-party plugin, an instrument, a sidechain key and External Audio Effect are refused.
- Insert needs the rack's free room (32 effects) and as many free macro knobs as the device uses; it says what is missing.
- Not built from the plan: Audition, a per-block stock editor on click, drag and drop (blocks move with the arrow buttons), View > Plug Studio, a "User devices" group in the plugin browser, and Rename and Duplicate in the library (a device is saved under its name, so saving the same name replaces it). Slice 2 (one rack slot holding the whole device) is not started.

## Tests
`tests/PlugStudioTests.h`, run inside `CommandEngineTests`: build a two-tool device (add, reorder, bypass, mix, macro), Undo, save, open, insert (effects, mix, bypass, macro on the first free knob), one Undo, insert twice, and refusals (empty, VST3 block, damaged file, newer file, missing rack).

## Not verified
The window was not opened or used by hand; no listening to a device.
