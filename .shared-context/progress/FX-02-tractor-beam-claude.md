id: FX-02
title: Tractor Beam, a Field Station look for the synth editor's wavetable sounds
agent: claude
branch: claude/fx-tractor-beam-skin-58cc22
status: released
pr: 1126
cloud-agent: 
files: src/TractorBeamSkin.h, src/FieldStationSynth.h (small), src/SynthPatchEditor.h (small), src/UiLocale.h, tests/TractorBeamTests.h, tests/SynthSkinTests.h (small), tests/SongFlowTests.cpp (two lines), docs/manual/04-interface.md, docs/manual/13-plugins.md
format-bump: none
depends-on: claude/fx-synth-page-switch (built by Crop Circle's session)
blocked-by: none
next: review and merge (the starting session merges once the PR is ready and green)
updated: 2026-12-26T15:20:00-05:00
notes: tests, pictures of all nine themes and a try in the running app are done; known limits are in the PR description
