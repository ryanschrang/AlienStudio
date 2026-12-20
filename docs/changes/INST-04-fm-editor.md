# INST-04: the two-operator FM settings are editable (checked, no new editor needed)

The FEATURE_CHECKLIST row for INST-04 still says "an editor for their settings is open". In code it is not: the Edit synth window
(`SynthPatchEditor`) builds a slider for every control whose scope matches the patch, and the FM scope already holds **FM ratio**
(0.25 to 16), **FM index** (0 to 20) and **FM decay (s)** (0.01 to 10, retriggers the audition note). They audition on change, and Save
writes them to the user preset library, to project JSON and to the SetLiveUserPatch / SetTrackUserPatch script form.

What this change adds is the missing proof: `PresetBrowserTests.h` now checks that an FM patch shows the three sliders at its values,
that moving them auditions (the decay retriggers), that Save keeps them, that they round trip through the preset file and project
JSON and count as an edit, and that a saw shows no FM sliders. No source change.

Not verified: the editor was not looked at or listened to in the app. The checklist row should be updated by its owner.
