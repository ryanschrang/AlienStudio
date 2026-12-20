checklist-id: LIVE-04
checklist: A 64-track, 128-scene candidate profile in CI. 64 tracks is the most the build allows (scene launches wait on a 64-bit mask of tracks); 128 scenes is twice today's. A new Windows CI job, "Capacity candidate 64x128", configures that profile (ALIEN_SESSION_TRACKS=64, ALIEN_SESSION_SCENES=128), builds and runs the whole Release suite in its three groups, and compares its capacity report with the 16x32 one on the same runner; it runs only from a manual run or a pull request labelled "capacity-64", so the usual 32x64 candidate job and the release profile are unchanged. Locally, SessionProjectTests pass in a Debug build of the 64x128 profile (a project past 64 tracks or 128 scenes is refused). The default stays 32 tracks and 64 scenes and nothing in a saved project changes; the per-slot memory and callback cost at 64x128 are not measured yet, and whether to make it the release profile waits on that job's results. Still open: the clip-note limit (2,048) and the supported profile itself. First run of the job found: the song-snapshot size check assumed 32x64 (now scales with capacity); the engine-heap allowance in MemoryPeakTests was a hair short at 64 tracks (raised); and MemoryPeakTests' full-grid phase runs past 30 minutes at 64x128, so the job leaves that one test out until it is profiled.

## Further findings from the Release test groups (64x128)

- `RackLaunchTests` overflowed the 1 MiB Windows stack with two `busCount x 2000` float buffers; they are now static.
- `PluginRuntimeTests` two idle-alignment byte checks used a fixed 4096; the limit now scales with the track count.
- `RackLaunchTests`: the rack voice pool is a fixed 64 (`RackPlayer::voiceCount`) but launch slots are tracks + 1 = 65 at 64 tracks, so not every slot can sound at once. The test now expects `min(launchSlots, voiceCount)`. If 64 tracks is promoted, decide whether the pool should grow with the track count.

## MemoryPeakTests profiled (64x128)

- The full-grid phase was quadratic per edit, so cubic overall: every `SetClipNotes` calls `ProjectDocument::setClip`, which calls `prune()`, and `Library::prune` ran a `std::find` over the live-clip list for each clip and a `usesOf` count over all clips for each pattern. The fill of 8,188 clips ran past 30 minutes (512-command chunks went from 0.3 s to 70 s each).
- `Library::prune` now uses hash sets and takes one pass; same clips and patterns removed, same count returned (`ClipLibraryTests` pass). The fill takes about 9 s and the whole of `MemoryPeakTests` about 76 s in a Release 64x128 build, so the CI job runs it again.
- The freeze-install memory check allowed the frozen audio plus a fixed 1 MiB for the undo step; at 64x128 it grew 7.8 MiB for 5.9 MiB of audio. The allowance now scales with the grid above the 32x64 profile (1 MiB up to it, 4 MiB at 64x128).
- Engine heap after construction at 64x128 is 33.7 MiB against a 33.9 MiB limit: very little headroom.
- The test prints lap times to stderr after each phase.

