# PARITY-32 part 3b: track versions (A/B arrangements per track).
roadmap-id: T1-10
roadmap: track versions (PARITY-32 part 3b): a Song track holds up to 16 named versions of its clips with one playing (project format 110); new (copy of the current one), play, rename and delete from the track header menu, each one Undo step, with a script form (EditTrackVersion); TimelineTests, CommandEngineTests, TimelineViewTests and SessionProjectTests cover it; automation is not versioned
checklist-id: FINISH-02
checklist: Track versions (PARITY-32 part 3b): right-click a Song track header, "New version of this track", edit it, then pick "Play Version 1" to hear the old arrangement; the header names the version that is playing; rename and delete act on the playing one. Frozen tracks and recording block version changes. Recording takes and automation lanes are shared by all versions. The menu and header label have not been seen or heard in the app.
