# Flaky SongFlowTests window-recovery check. The test gave layout::Tracker a made-up
# screen list while the tracker's 2 Hz poll still read the real monitors.
checklist-id: UI-01
checklist: Window recovery test fixed: the tracker's display poll now reads the same screen list the test injects, so a tick can no longer undo the recovered bounds; no app behaviour change.
