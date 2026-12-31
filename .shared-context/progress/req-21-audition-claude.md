id: REQ-21
title: Plug Studio audition and drag and drop
agent: claude
branch: claude/req-21-plug-studio-audition
status: in progress
files: src/DeviceAudition.h, src/DeviceAuditionBuild.h, src/PlugStudioView.h, src/PlugStudioModel.h, src/ToneEngine.cpp, src/ToneEngine.h, src/coordinators/RackPresetCoordinator.h, src/MainComponent.h, tests/PlugStudioTests.h, tests/PlugStudioViewTests.h
format-bump: none
blocked-by: none
next: local tests, then ready on green CI
notes: audition runs after the track's own effects and before its fader, never saved or exported.
