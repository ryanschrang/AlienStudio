checklist-id: WARP-04
checklist: Live Re-Pitch works on a clip that streams from disk, reversed and through a crossfade, and an edit while it plays keeps the audio it has loaded. An export loads a live-warped streamed clip itself; before, it could outrun the loading and leave gaps (TimelinePlaybackTests, StreamWindowTests, DeterministicStreamedExportTests; not listened to).
