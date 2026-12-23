# Flaky StreamedSessionPlaybackTests ("a stream that fails while playing is one failure"). It slept 100 ms
# for the stream worker to reach the unreadable part, which a busy runner did not always allow.
roadmap-id: T1-04
roadmap: the streamed playback test waits for the stream worker's own state instead of a fixed time (test only, no app behaviour change)
