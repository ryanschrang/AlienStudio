status-state: part
status-evidence: PRs 1278, 1281 and 1283 removed the fixed 32-track ceiling; the limit raise sets 512 tracks and 128 scenes. PR 1314 times the audio callback stage by stage and requires reference projects to render the same bits twice. The engine is still single-core, so far fewer than 512 tracks play in real time. Not tried by hand or on an audio device.
